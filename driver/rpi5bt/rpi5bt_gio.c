/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHORS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHORS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * rpi5bt, GIO part: BT_ON (GIO bank 0, line 29) as pin 29 of a gpio(4)
 * controller, so that rpibtpower drives it as on the other boards.
 *
 * Bank 0 also holds WL_ON (28), which the Wi-Fi driver cywfm may drive
 * on its own, and the data word has no set or clear companion: every
 * change of a line is a read-modify-write of the whole word.  So the
 * bank gets one owner at a time (docs/pi5.md section 3):
 *
 *  - The device is named "gpio" and holds bank 0 in nexus's memory
 *    manager for as long as it is attached.  cywfm refuses to touch
 *    WL_ON while any gpio device is attached or while it cannot reserve
 *    the bank; this module refuses to start while a gpio device is
 *    attached or the bank is reserved by anyone else.
 *  - Only pin 29 has a capability (output); the other pins can be read
 *    but neither set nor reconfigured, and the direction word is never
 *    written: BT_ON must already be an output.
 *  - Each store is read, store, read back under a spin mutex.  If an
 *    output other than pin 29 differs, or the store did not take, the
 *    words are logged and every later pin_set fails with EIO.
 *
 * The offsets of the data and direction words are a hypothesis
 * (rpi5btrule.h): attach checks the direction word against the DTB's
 * lines first and stops if it does not fit.  Detach leaves the line as
 * it is.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/gpio.h>
#include <sys/kernel.h>
#include <sys/lock.h>
#include <sys/module.h>
#include <sys/mutex.h>
#include <sys/rman.h>

#include <machine/bus.h>
#include <machine/resource.h>

#include <dev/gpio/gpiobusvar.h>

#include "gpio_if.h"

#include "rpi5btrule.h"
#include "rpi5bt_var.h"
#include "rpi5bt_gio.h"

#define	RPI5BT_GIO_NAME	"gpio"

static device_t	rpi5btGioChild;		/* of nexus0, ours */

void
rpi5btGioSetState(enum rpi5btState state, enum rpi5btGuard guard,
    uint32_t word1, uint32_t word2)
{

	rpi5btGioText(rpi5btGioState, sizeof(rpi5btGioState), state, guard,
	    word1, word2);
}

static void
rpi5btGioNotUsed(enum rpi5btGuard guard, uint32_t data, uint32_t dir)
{

	printf("rpi5bt: gio: not used: %s (data 0x%08x dir 0x%08x)\n",
	    rpi5btGuardText(guard), data, dir);
	rpi5btGioSetState(RPI5BT_STATE_NOT_USED, guard, 0, 0);
}

/*
 * Mode 1: the data and direction words of bank 0, then the words of
 * the pin controller, each range reserved only for its reads.
 */
static void
rpi5btGioCheck(device_t child)
{
	uint32_t bankOffs[2] = { RPI5BT_GIO_DATA, RPI5BT_GIO_IODIR };
	uint32_t muxOffs[RPI5BT_PINCTRL_WORDS], mux[RPI5BT_PINCTRL_WORDS];
	uint32_t w[2];
	int i;

	if (rpi5btReadWords(child, rpi5btAcpiAddr(RPI5BT_GIO_DTB),
	    RPI5BT_GIO_BANK_SIZE, bankOffs, w, 2) != 0) {
		rpi5btGioNotUsed(RPI5BT_GUARD_RESERVE, 0, 0);
		return;
	}
	printf("rpi5bt: gio: bank 0 data 0x%08x dir 0x%08x, layout %s; "
	    "nothing written\n", w[0], w[1],
	    rpi5btGioLayoutOk(w[1]) ? "as expected" : "NOT as expected");
	rpi5btGioSetState(RPI5BT_STATE_CHECKED, RPI5BT_GUARD_OK, w[0], w[1]);
	for (i = 0; i < RPI5BT_PINCTRL_WORDS; i++)
		muxOffs[i] = (uint32_t)i * 4;
	if (rpi5btReadWords(child, rpi5btAcpiAddr(RPI5BT_PINCTRL_DTB),
	    RPI5BT_PINCTRL_SIZE, muxOffs, mux, RPI5BT_PINCTRL_WORDS) != 0) {
		printf("rpi5bt: gio: pin controller not free to reserve\n");
		return;
	}
	for (i = 0; i < RPI5BT_PINCTRL_WORDS; i += 4)
		printf("rpi5bt: gio: pinctrl +0x%02x: %08x %08x %08x %08x\n",
		    i * 4, mux[i], mux[i + 1], mux[i + 2], mux[i + 3]);
}

static void
rpi5btGioIdentify(driver_t *driver, device_t parent)
{
	enum rpi5btMode mode;
	enum rpi5btGuard guard;

	if (rpi5btGioChild != NULL || device_get_unit(parent) != 0)
		return;
	mode = rpi5btModeGet("gio", &rpi5btGioMode);
	if (mode == RPI5BT_MODE_OFF)
		return;
	guard = rpi5btGuardsHold("gio", true);
	if (guard != RPI5BT_GUARD_OK) {
		rpi5btGioSetState(RPI5BT_STATE_NOT_USED, guard, 0, 0);
		return;
	}
	rpi5btGioChild = rpi5btAddChild(parent, RPI5BT_GIO_NAME);
	if (rpi5btGioChild == NULL) {
		rpi5btGioNotUsed(RPI5BT_GUARD_CHILD, 0, 0);
		return;
	}
	if (mode == RPI5BT_MODE_CHECK) {
		rpi5btGioCheck(rpi5btGioChild);
		rpi5btDeleteChild(rpi5btGioChild);
		rpi5btGioChild = NULL;
	}
}

static int
rpi5btGioProbe(device_t dev)
{

	if (dev != rpi5btGioChild)
		return (ENXIO);
	device_set_desc(dev, "Raspberry Pi 5 GIO bank 0 (BT_ON only)");
	return (BUS_PROBE_NOWILDCARD);
}

static int
rpi5btGioDetach(device_t dev)
{
	struct rpi5btGioSoftc *sc = device_get_softc(dev);

	if (sc->busdev != NULL)
		gpiobus_detach_bus(dev);
	sc->busdev = NULL;
	if (mtx_initialized(&sc->mtx))
		mtx_destroy(&sc->mtx);
	if (sc->res != NULL)
		(void)bus_release_resource(dev, SYS_RES_MEMORY, 0, sc->res);
	sc->res = NULL;
	return (0);
}

static int
rpi5btGioAttach(device_t dev)
{
	struct rpi5btGioSoftc *sc = device_get_softc(dev);
	uint64_t base = rpi5btAcpiAddr(RPI5BT_GIO_DTB);
	uint32_t data;
	int rid = 0;

	sc->dev = dev;
	sc->res = bus_alloc_resource(dev, SYS_RES_MEMORY, &rid, base,
	    base + RPI5BT_GIO_BANK_SIZE - 1, RPI5BT_GIO_BANK_SIZE, RF_ACTIVE);
	if (sc->res == NULL) {
		rpi5btGioNotUsed(RPI5BT_GUARD_RESERVE, 0, 0);
		return (ENXIO);
	}
	data = bus_read_4(sc->res, RPI5BT_GIO_DATA);
	sc->dir = bus_read_4(sc->res, RPI5BT_GIO_IODIR);
	if (!rpi5btGioLayoutOk(sc->dir)) {
		rpi5btGioNotUsed(RPI5BT_GUARD_LAYOUT, data, sc->dir);
		rpi5btGioDetach(dev);
		return (ENXIO);
	}
	mtx_init(&sc->mtx, device_get_nameunit(dev), "rpi5bt gio", MTX_SPIN);
	sc->busdev = gpiobus_add_bus(dev);
	if (sc->busdev == NULL) {
		rpi5btGioNotUsed(RPI5BT_GUARD_CHILD, data, sc->dir);
		rpi5btGioDetach(dev);
		return (ENXIO);
	}
	bus_attach_children(dev);
	device_printf(dev, "BT_ON is pin 29; data 0x%08x dir 0x%08x\n", data,
	    sc->dir);
	rpi5btGioSetState(RPI5BT_STATE_ATTACHED, RPI5BT_GUARD_OK, data,
	    sc->dir);
	return (0);
}

static int
rpi5btGioEvent(module_t mod, int what, void *arg)
{

	if (what == MOD_UNLOAD) {
		rpi5btDeleteChild(rpi5btGioChild);
		rpi5btGioChild = NULL;
	}
	return (0);
}

static device_method_t rpi5btGioMethods[] = {
	DEVMETHOD(device_identify,	rpi5btGioIdentify),
	DEVMETHOD(device_probe,		rpi5btGioProbe),
	DEVMETHOD(device_attach,	rpi5btGioAttach),
	DEVMETHOD(device_detach,	rpi5btGioDetach),

	DEVMETHOD(gpio_get_bus,		rpi5btGioGetBus),
	DEVMETHOD(gpio_pin_max,		rpi5btGioPinMax),
	DEVMETHOD(gpio_pin_getname,	rpi5btGioPinGetName),
	DEVMETHOD(gpio_pin_getcaps,	rpi5btGioPinGetCaps),
	DEVMETHOD(gpio_pin_getflags,	rpi5btGioPinGetFlags),
	DEVMETHOD(gpio_pin_setflags,	rpi5btGioPinSetFlags),
	DEVMETHOD(gpio_pin_get,		rpi5btGioPinGet),
	DEVMETHOD(gpio_pin_set,		rpi5btGioPinSet),
	DEVMETHOD(gpio_pin_toggle,	rpi5btGioPinToggle),
	DEVMETHOD_END
};

static driver_t rpi5btGioDriver = {
	RPI5BT_GIO_NAME,
	rpi5btGioMethods,
	sizeof(struct rpi5btGioSoftc),
};

DRIVER_MODULE(rpi5bt_gio, nexus, rpi5btGioDriver, rpi5btGioEvent, NULL);
