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
 * rpibtaux: a boot-time quirk for the mini UART of a Zero 2 W or Pi 4 that
 * carries the radio (dts/rpibt-miniuart.dtso).  Loaded by loader(8), its
 * module event runs at SI_SUB_DRIVERS, before SI_SUB_CONFIGURE attaches
 * uart(4) and enables interrupts.  It prints the AUX and mini UART
 * registers on one line and, with hw.rpibtaux.mode 1 or 2, turns the mini
 * UART's receiver off and clears its receive FIFO, so that uart_mu, which
 * enables the receive interrupt at attach, sees no data until the first
 * open (uart_mu_param() turns the receiver back on).  Mode 2 first sets the
 * mini UART bit of AUX_ENABLES if the firmware left it clear.
 *
 * Nothing is held after the event: the registers are mapped, read,
 * written and unmapped in one go, so unload has nothing to release and
 * changes nothing.  Loaded after boot (kldload) it does nothing at all.
 */

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/sysctl.h>

#include <machine/bus.h>

#include <dev/ofw/openfirm.h>
#include <dev/ofw/ofw_bus_subr.h>

#include "auxmu.h"

#define RPIBTAUX_PATH_MAX	128

static int rpibtAuxMode = auxMuModeReport;

SYSCTL_NODE(_hw, OID_AUTO, rpibtaux, CTLFLAG_RD | CTLFLAG_MPSAFE, 0,
    "Mini UART boot quirk for the radio");
SYSCTL_INT(_hw_rpibtaux, OID_AUTO, mode, CTLFLAG_RDTUN, &rpibtAuxMode, 0,
    "0 report, 1 receiver off until open, 2 also set the enable bit");

/* One mapped node: the AUX block or the mini UART. */
struct rpibtAuxMap {
	bus_space_tag_t tag;
	bus_space_handle_t handle;
	bus_size_t size;
};

/* Register values printed on the log line. */
struct rpibtAuxRegs {
	uint32_t irq, enables, ier, cntl, stat, baud;
};

/*
 * Accesses to one peripheral stay in order (BCM2835 ARM Peripherals,
 * section 1.3); only the AUX block is touched here, so no barrier.
 */
static uint32_t
rpibtAuxRead(const struct rpibtAuxMap *m, bus_size_t off)
{

	return (bus_space_read_4(m->tag, m->handle, off));
}

static void
rpibtAuxWrite(const struct rpibtAuxMap *m, bus_size_t off, uint32_t val)
{

	bus_space_write_4(m->tag, m->handle, off, val);
}

static void
rpibtAuxSnap(const struct rpibtAuxMap *aux, const struct rpibtAuxMap *mu,
    struct rpibtAuxRegs *r)
{

	r->irq = rpibtAuxRead(aux, AUXMU_IRQ);
	r->enables = rpibtAuxRead(aux, AUXMU_ENABLES);
	r->ier = rpibtAuxRead(mu, AUXMU_IER);
	r->cntl = rpibtAuxRead(mu, AUXMU_CNTL);
	r->stat = rpibtAuxRead(mu, AUXMU_STAT);
	r->baud = rpibtAuxRead(mu, AUXMU_BAUD);
}

/*
 * Is mu the console?  The same order as uart_cpu_fdt_probe()
 * (sys/dev/uart/uart_bus_fdt.c:174-214): an environment override, the
 * /chosen properties, the alias serial0.  An override or a property that
 * does not name a node counts as yes: then the module writes nothing.
 */
static int
rpibtAuxIsConsole(phandle_t mu)
{
	static const char *const props[] = { "stdout-path",
	    "linux,stdout-path", "stdout", "stdin-path", "stdin" };
	char path[RPIBTAUX_PATH_MAX], *cut;
	phandle_t chosen, node;
	size_t i;

	if (testenv("hw.uart.console") || testenv("hw.fdt.console"))
		return (1);
	chosen = OF_finddevice("/chosen");
	for (i = 0; chosen != -1 && i < nitems(props); i++) {
		if (OF_getprop(chosen, props[i], path, sizeof(path)) <= 0)
			continue;
		path[sizeof(path) - 1] = '\0';
		cut = strchr(path, ':');
		if (cut != NULL)
			*cut = '\0';
		node = OF_finddevice(path);
		return (node == -1 || node == mu);
	}
	return (OF_finddevice("serial0") == mu);
}

/* Gather the facts of auxmu.h; *aux and *mu are the nodes found. */
static void
rpibtAuxFacts(struct auxMuFacts *f, phandle_t *aux, phandle_t *mu)
{
	char compat[RPIBTAUX_PATH_MAX];
	phandle_t root;
	ssize_t len;

	memset(f, 0, sizeof(*f));
	f->mode = rpibtAuxMode;
	f->cold = cold;
	if (!f->cold)
		return;
	root = OF_finddevice("/");
	len = OF_getprop(root, "compatible", compat, sizeof(compat));
	f->boardOk = len > 0 && auxMuBoardMatch(compat, (size_t)len);
	*mu = ofw_bus_find_compatible(root, "brcm,bcm2835-aux-uart");
	*aux = ofw_bus_find_compatible(root, "brcm,bcm2835-aux");
	f->nodeFound = *mu != 0;
	f->auxFound = *aux != 0;
	if (!f->boardOk || !f->nodeFound)
		return;
	f->nodeOkay = ofw_bus_node_status_okay(*mu);
	f->isConsole = rpibtAuxIsConsole(*mu);
}

/* Mode 1 and 2: enable if asked, then receiver off and RX FIFO cleared. */
static void
rpibtAuxQuiet(const struct rpibtAuxMap *aux, const struct rpibtAuxMap *mu,
    enum auxMuVerdict v)
{
	uint32_t enables;

	enables = rpibtAuxRead(aux, AUXMU_ENABLES);
	if (v == auxMuEnableQuiet && (enables & AUXMU_ENABLE_MU) == 0) {
		rpibtAuxWrite(aux, AUXMU_ENABLES, auxMuEnablesWith(enables));
		enables = rpibtAuxRead(aux, AUXMU_ENABLES);
	}
	/* With the enable bit clear the registers ignore writes (2.1.1). */
	if ((enables & AUXMU_ENABLE_MU) == 0)
		return;
	rpibtAuxWrite(mu, AUXMU_CNTL,
	    auxMuCntlQuiet(rpibtAuxRead(mu, AUXMU_CNTL)));
	rpibtAuxWrite(mu, AUXMU_IIR, AUXMU_IIR_CLEAR_RX);
}

/* Map the first reg range of node, as uart(4) does for its console. */
static int
rpibtAuxMapNode(phandle_t node, struct rpibtAuxMap *m)
{

	return (OF_decode_addr(node, 0, &m->tag, &m->handle, &m->size));
}

static void
rpibtAuxUnmap(struct rpibtAuxMap *m)
{

	bus_space_unmap(m->tag, m->handle, m->size);
}

/* Read the registers, write them if the verdict says so, print a line. */
static void
rpibtAuxTouch(phandle_t auxNode, phandle_t muNode, const struct auxMuFacts *f,
    enum auxMuVerdict v)
{
	struct rpibtAuxMap aux, mu;
	struct rpibtAuxRegs before, after;

	if (rpibtAuxMapNode(auxNode, &aux) != 0) {
		printf("rpibtaux: verdict=nomap mode=%d\n", f->mode);
		return;
	}
	if (rpibtAuxMapNode(muNode, &mu) != 0) {
		rpibtAuxUnmap(&aux);
		printf("rpibtaux: verdict=nomap mode=%d\n", f->mode);
		return;
	}
	rpibtAuxSnap(&aux, &mu, &before);
	if (auxMuVerdictWrites(v))
		rpibtAuxQuiet(&aux, &mu, v);
	rpibtAuxSnap(&aux, &mu, &after);
	rpibtAuxUnmap(&mu);
	rpibtAuxUnmap(&aux);
	printf("rpibtaux: verdict=%s mode=%d irq=0x%x/0x%x "
	    "enables=0x%x/0x%x ier=0x%x cntl=0x%x/0x%x stat=0x%x/0x%x "
	    "baud=%u rate=%u\n", auxMuVerdictText(v), f->mode, before.irq,
	    after.irq, before.enables, after.enables, before.ier, before.cntl,
	    after.cntl, before.stat, after.stat, before.baud,
	    auxMuRate(AUXMU_CLOCK, before.baud));
}

static void
rpibtAuxRun(void)
{
	struct auxMuFacts f;
	enum auxMuVerdict v;
	phandle_t auxNode = 0, muNode = 0;

	TUNABLE_INT_FETCH("hw.rpibtaux.mode", &rpibtAuxMode);
	rpibtAuxFacts(&f, &auxNode, &muNode);
	v = auxMuDecide(&f);
	if (!auxMuVerdictReads(v)) {
		printf("rpibtaux: verdict=%s mode=%d\n", auxMuVerdictText(v),
		    f.mode);
		return;
	}
	rpibtAuxTouch(auxNode, muNode, &f, v);
}

static int
rpibtAuxEvent(module_t mod __unused, int what, void *arg __unused)
{

	switch (what) {
	case MOD_LOAD:
		rpibtAuxRun();
		return (0);
	case MOD_UNLOAD:
		return (0);
	default:
		return (EOPNOTSUPP);
	}
}

static moduledata_t rpibtAuxModule = {
	"rpibtaux",
	rpibtAuxEvent,
	NULL
};

DECLARE_MODULE(rpibtaux, rpibtAuxModule, SI_SUB_DRIVERS, SI_ORDER_FIRST);
MODULE_VERSION(rpibtaux, 1);
