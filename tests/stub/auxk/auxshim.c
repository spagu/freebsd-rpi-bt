/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * rpibtaux shim: fake tree, environment and AUX registers.  See
 * auxshimapi.h for what it proves and what it does not.
 */

#include <stdarg.h>

#include "auxshim.h"

#undef printf

struct auxShimState auxShim;
int cold;
extern moduledata_t *shimModule;

static const char zero2w[] = "raspberrypi,model-zero-2-w\0brcm,bcm2837";

void
auxShimReset(void)
{

	memset(&auxShim, 0, sizeof(auxShim));
	auxShim.rootCompat = zero2w;
	auxShim.rootCompatLen = sizeof(zero2w);
	auxShim.hasAux = auxShim.hasMu = auxShim.muOkay = 1;
	auxShim.hasChosen = 1;
	auxShim.serial0 = shimNodePl011;
	auxShim.cold = 1;
	auxShim.aux[1] = 0x1;			/* AUX_ENABLES: mini UART on */
	auxShim.mu[8] = 0x3;			/* CNTL: RX and TX on */
	auxShim.mu[9] = 0x00080301;		/* STAT: 8 in RX FIFO */
	auxShim.mu[10] = 0;			/* BAUD: reset value */
}

int
auxShimEvent(int what)
{

	cold = auxShim.cold;
	return (shimModule->evhand(NULL, what, NULL));
}

int
testenv(const char *name)
{

	if (strcmp(name, "hw.uart.console") == 0)
		return (auxShim.envUartConsole);
	if (strcmp(name, "hw.fdt.console") == 0)
		return (auxShim.envFdtConsole);
	return (0);
}

int
shimGetenvInt(const char *name, int *data)
{

	if (strcmp(name, "hw.rpibtaux.mode") != 0 || !auxShim.modeSet)
		return (0);
	*data = auxShim.mode;
	return (1);
}

int
shimPrintf(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(auxShim.log, sizeof(auxShim.log), fmt, ap);
	va_end(ap);
	auxShim.lines++;
	return (n);
}

phandle_t
OF_finddevice(const char *path)
{

	if (strcmp(path, "/") == 0)
		return (shimNodeRoot);
	if (strcmp(path, "/chosen") == 0)
		return (auxShim.hasChosen ? shimNodeChosen : (phandle_t)-1);
	if (strcmp(path, "/soc/serial@7e215040") == 0 && auxShim.hasMu)
		return (shimNodeMu);
	if (strcmp(path, "/soc/serial@7e201000") == 0)
		return (shimNodePl011);
	if (strcmp(path, "serial0") == 0)
		return ((phandle_t)auxShim.serial0);
	return ((phandle_t)-1);
}

ssize_t
OF_getprop(phandle_t node, const char *name, void *buf, size_t len)
{
	const char *v;
	size_t n;

	if (node == shimNodeRoot && strcmp(name, "compatible") == 0 &&
	    auxShim.rootCompat != NULL) {
		v = auxShim.rootCompat;
		n = (size_t)auxShim.rootCompatLen;
	} else if (node == shimNodeChosen && auxShim.chosenProp != NULL &&
	    strcmp(name, auxShim.chosenProp) == 0) {
		v = auxShim.chosenValue;
		n = strlen(v) + 1;
	} else
		return (-1);
	memcpy(buf, v, n < len ? n : len);
	return ((ssize_t)n);
}

phandle_t
ofw_bus_find_compatible(phandle_t node, const char *compat)
{

	if (node != shimNodeRoot)
		return (0);
	if (strcmp(compat, "brcm,bcm2835-aux-uart") == 0)
		return (auxShim.hasMu ? shimNodeMu : 0);
	if (strcmp(compat, "brcm,bcm2835-aux") == 0)
		return (auxShim.hasAux ? shimNodeAux : 0);
	return (0);
}

int
ofw_bus_node_status_okay(phandle_t node)
{

	return (node == shimNodeMu && auxShim.muOkay);
}

int
OF_decode_addr(phandle_t dev, int regno, bus_space_tag_t *tag,
    bus_space_handle_t *handle, bus_size_t *size)
{

	if (regno != 0 || (dev == shimNodeAux && auxShim.failMapAux) ||
	    (dev == shimNodeMu && auxShim.failMapMu))
		return (ENXIO);
	*tag = &auxShim;
	*handle = dev;
	*size = dev == shimNodeAux ? 8 : 0x40;
	auxShim.maps++;
	return (0);
}

void
bus_space_unmap(bus_space_tag_t t, bus_space_handle_t h, bus_size_t s)
{

	(void)t;
	(void)h;
	(void)s;
	auxShim.unmaps++;
}

/* Word w of the node behind h, or NULL past its registers. */
static uint32_t *
shimReg(bus_space_handle_t h, bus_size_t o)
{

	if (h == shimNodeAux && o / 4 < nitems(auxShim.aux))
		return (&auxShim.aux[o / 4]);
	if (h == shimNodeMu && o / 4 < nitems(auxShim.mu))
		return (&auxShim.mu[o / 4]);
	return (NULL);
}

/* Mini UART registers answer only while AUX_ENABLES bit 0 is set. */
static int
shimMuOff(bus_space_handle_t h)
{

	return (h == shimNodeMu && (auxShim.aux[1] & 1) == 0);
}

uint32_t
bus_space_read_4(bus_space_tag_t t, bus_space_handle_t h, bus_size_t o)
{
	uint32_t *r = shimReg(h, o);

	(void)t;
	return (r == NULL || shimMuOff(h) ? 0 : *r);
}

void
bus_space_write_4(bus_space_tag_t t, bus_space_handle_t h, bus_size_t o,
    uint32_t v)
{
	uint32_t *r = shimReg(h, o);

	(void)t;
	auxShim.writes++;
	if (r == NULL || shimMuOff(h))
		return;
	if (h == shimNodeMu && o == 0x08) {
		if (v & 0x2)		/* IIR write: clear the RX FIFO */
			auxShim.mu[9] &= ~0x000f0001u;
		return;
	}
	*r = v;
}
