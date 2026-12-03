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
 * Mini UART arithmetic and the rpibtaux decisions; see auxmu.h.
 */

#ifdef _KERNEL
#include <sys/param.h>
#include <sys/systm.h>
#include <sys/errno.h>
#else
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

#include "auxmu.h"

#ifndef nitems
#define nitems(x)	(sizeof((x)) / sizeof((x)[0]))
#endif

/* Root compatible strings of the SoCs whose AUX block auxmu.h describes. */
static const char *const auxMuSocs[] = {
	"brcm,bcm2837",		/* Zero 2 W (BCM2710A1), Pi 3 */
	"brcm,bcm2711",		/* Pi 4 */
};

static const char *const auxMuTexts[] = {
	[auxMuLate] = "late",
	[auxMuNoBoard] = "board",
	[auxMuNoNode] = "nonode",
	[auxMuNoAux] = "noaux",
	[auxMuReport] = "report",
	[auxMuBadMode] = "badmode",
	[auxMuNodeOff] = "disabled",
	[auxMuConsole] = "console",
	[auxMuQuiet] = "quiet",
	[auxMuEnableQuiet] = "enable+quiet",
};

int
auxMuBoardMatch(const char *compat, size_t len)
{
	size_t i, n, off = 0;

	while (off < len) {
		n = strnlen(compat + off, len - off);
		for (i = 0; i < nitems(auxMuSocs); i++)
			if (strlen(auxMuSocs[i]) == n &&
			    memcmp(compat + off, auxMuSocs[i], n) == 0)
				return (1);
		off += n + 1;
	}
	return (0);
}

enum auxMuVerdict
auxMuDecide(const struct auxMuFacts *f)
{

	if (!f->cold)
		return (auxMuLate);
	if (!f->boardOk)
		return (auxMuNoBoard);
	if (!f->nodeFound)
		return (auxMuNoNode);
	if (!f->auxFound)
		return (auxMuNoAux);
	if (f->mode == auxMuModeReport)
		return (auxMuReport);
	if (f->mode != auxMuModeQuiet && f->mode != auxMuModeEnable)
		return (auxMuBadMode);
	if (!f->nodeOkay)
		return (auxMuNodeOff);
	if (f->isConsole)
		return (auxMuConsole);
	return (f->mode == auxMuModeQuiet ? auxMuQuiet : auxMuEnableQuiet);
}

int
auxMuVerdictReads(enum auxMuVerdict v)
{

	return (v >= auxMuReport);
}

int
auxMuVerdictWrites(enum auxMuVerdict v)
{

	return (v == auxMuQuiet || v == auxMuEnableQuiet);
}

const char *
auxMuVerdictText(enum auxMuVerdict v)
{

	if ((size_t)v >= nitems(auxMuTexts))
		return ("?");
	return (auxMuTexts[v]);
}

enum auxMuQuietVerdict
auxMuQuietDecide(const struct auxMuQuietFacts *f)
{

	if (f->value == 0)
		return (auxMuQuietNone);
	if (f->value != 1)
		return (auxMuQuietBadValue);
	if (!f->unitFound)
		return (auxMuQuietNoUnit);
	if (f->sysdev)
		return (auxMuQuietSysdev);
	if (f->ttyBusy)
		return (auxMuQuietBusy);
	return (auxMuQuietGo);
}

int
auxMuQuietErrno(enum auxMuQuietVerdict v)
{

	switch (v) {
	case auxMuQuietNone:
	case auxMuQuietGo:
		return (0);
	case auxMuQuietNoUnit:
		return (ENXIO);
	case auxMuQuietSysdev:
	case auxMuQuietBusy:
		return (EBUSY);
	default:
		return (EINVAL);
	}
}

uint32_t
auxMuEnablesWith(uint32_t enables)
{

	return ((enables & AUXMU_ENABLES_MASK) | AUXMU_ENABLE_MU);
}

uint32_t
auxMuCntlQuiet(uint32_t cntl)
{

	return (cntl & AUXMU_CNTL_MASK & ~AUXMU_CNTL_RX);
}

uint32_t
auxMuRate(uint32_t clock, uint32_t reg)
{

	return (clock / (8 * ((reg & AUXMU_BAUD_MASK) + 1)));
}

uint32_t
auxMuDivisor(uint32_t clock, uint32_t speed)
{

	if (speed == 0)
		return (0);
	return ((uint32_t)(clock / (8 * (uint64_t)speed)) & AUXMU_BAUD_MASK);
}

uint32_t
auxMuErrorPermille(uint32_t clock, uint32_t speed)
{
	uint64_t real, diff;

	if (speed == 0)
		return (1000);
	real = auxMuRate(clock, auxMuDivisor(clock, speed));
	diff = real > speed ? real - speed : speed - real;
	return ((uint32_t)((diff * 1000 + speed - 1) / speed));
}
