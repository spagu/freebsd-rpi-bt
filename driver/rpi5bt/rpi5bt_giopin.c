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
 * rpi5bt, GIO part: the gpio(4) methods.  Pin 29 (BT_ON) is the only
 * pin with a capability; every store is the checked read-modify-write
 * described in rpi5bt_gio.c.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/gpio.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/rman.h>

#include <machine/bus.h>
#include <machine/resource.h>

#include "rpi5btrule.h"
#include "rpi5bt_gio.h"

CTASSERT(RPI5BT_GPIO_OUTPUT == GPIO_PIN_OUTPUT);

device_t
rpi5btGioGetBus(device_t dev)
{
	struct rpi5btGioSoftc *sc = device_get_softc(dev);

	return (sc->busdev);
}

int
rpi5btGioPinMax(device_t dev, int *maxpin)
{

	*maxpin = RPI5BT_GIO_NPINS - 1;
	return (0);
}

int
rpi5btGioPinGetName(device_t dev, uint32_t pin, char *name)
{

	if (pin >= RPI5BT_GIO_NPINS)
		return (EINVAL);
	if (pin == RPI5BT_PIN_BT_ON)
		snprintf(name, GPIOMAXNAME, "BT_ON");
	else
		snprintf(name, GPIOMAXNAME, "gio%u", pin);
	return (0);
}

int
rpi5btGioPinGetCaps(device_t dev, uint32_t pin, uint32_t *caps)
{

	if (pin >= RPI5BT_GIO_NPINS)
		return (EINVAL);
	*caps = rpi5btGioPinCaps(pin);
	return (0);
}

/* The direction as read at attach; it is never written. */
int
rpi5btGioPinGetFlags(device_t dev, uint32_t pin, uint32_t *flags)
{
	struct rpi5btGioSoftc *sc = device_get_softc(dev);

	if (pin >= RPI5BT_GIO_NPINS)
		return (EINVAL);
	*flags = (sc->dir & (1u << pin)) != 0 ? GPIO_PIN_INPUT :
	    GPIO_PIN_OUTPUT;
	return (0);
}

int
rpi5btGioPinSetFlags(device_t dev, uint32_t pin, uint32_t flags)
{

	return (rpi5btGioSetFlags(pin, flags));
}

int
rpi5btGioPinGet(device_t dev, uint32_t pin, uint32_t *value)
{
	struct rpi5btGioSoftc *sc = device_get_softc(dev);
	uint32_t data;

	if (pin >= RPI5BT_GIO_NPINS)
		return (EINVAL);
	data = bus_read_4(sc->res, RPI5BT_GIO_DATA);
	*value = (data >> pin) & 1;
	return (0);
}

/* The checked store of pin 29; after one failure, none at all. */
static int
rpi5btGioDrive(struct rpi5btGioSoftc *sc, bool toggle, bool high)
{
	uint32_t before = 0, after = 0;
	bool ok = false, failed;

	mtx_lock_spin(&sc->mtx);
	failed = sc->failed;
	if (!failed) {
		before = bus_read_4(sc->res, RPI5BT_GIO_DATA);
		if (toggle)
			high = (before & (1u << RPI5BT_PIN_BT_ON)) == 0;
		bus_write_4(sc->res, RPI5BT_GIO_DATA,
		    rpi5btGioWord(before, RPI5BT_PIN_BT_ON, high));
		after = bus_read_4(sc->res, RPI5BT_GIO_DATA);
		ok = rpi5btGioWriteOk(before, after, sc->dir,
		    RPI5BT_PIN_BT_ON, high);
		sc->failed = !ok;
	}
	mtx_unlock_spin(&sc->mtx);
	if (failed)
		return (EIO);
	if (!ok) {
		device_printf(sc->dev, "bank 0 changed outside pin 29: before "
		    "0x%08x after 0x%08x; no more writes until reload\n",
		    before, after);
		rpi5btGioSetState(RPI5BT_STATE_FAILED, RPI5BT_GUARD_OK, before,
		    after);
		return (EIO);
	}
	return (0);
}

int
rpi5btGioPinSet(device_t dev, uint32_t pin, uint32_t value)
{

	if (pin != RPI5BT_PIN_BT_ON)
		return (EINVAL);
	return (rpi5btGioDrive(device_get_softc(dev), false, value != 0));
}

int
rpi5btGioPinToggle(device_t dev, uint32_t pin)
{

	if (pin != RPI5BT_PIN_BT_ON)
		return (EINVAL);
	return (rpi5btGioDrive(device_get_softc(dev), true, false));
}
