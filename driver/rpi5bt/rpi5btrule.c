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
 * rpi5bt decisions without kernel dependencies: modes, guards and the
 * state texts of the UART part.  See rpi5btrule.h and docs/pi5.md; the register rules
 * are in rpi5btregs.c.
 */

#ifndef _KERNEL
#include <stdio.h>
#include <string.h>
#endif

#include "rpi5btrule.h"

#define	REV_NEW_STYLE	(1u << 23)	/* revision code: new style */
#define	REV_TYPE(code)	(((code) >> 4) & 0xffu)
#define	REV_TYPE_PI5	0x17u		/* Raspberry Pi 5 Model B */
#define	SKU_MAX_DIGITS	16		/* the firmware writes 16 */
#define	RPI5BT_PRODUCT	"Raspberry Pi 5 Model B"

/*
 * The boot firmware releases whose tables were read on the board
 * (docs/pi5.md, section 6).  A new release needs a new read first.
 */
static const struct {
	const char	*vendor;
	const char	*version;
} rpi5btFirmware[] = {
	{ "worproject", "v0.3" },
};

static const char *const rpi5btGuardTexts[RPI5BT_GUARD_NUM] = {
	[RPI5BT_GUARD_OK] = "all guards hold",
	[RPI5BT_GUARD_PRODUCT] =
	    "SMBIOS product is not a Raspberry Pi 5 Model B",
	[RPI5BT_GUARD_FIRMWARE] = "boot firmware not on the list",
	[RPI5BT_GUARD_REVISION] = "SMBIOS SKU is not a Pi 5 revision code",
	[RPI5BT_GUARD_ACPI] = "not booted with ACPI",
	[RPI5BT_GUARD_CHILD] = "no child of nexus0",
	[RPI5BT_GUARD_RESERVE] = "the register range is not free",
	[RPI5BT_GUARD_INTR] = "the interrupt could not be mapped",
};

/* A reported string a (may be absent) equals the expected b. */
static bool
rpi5btStrEq(const char *a, const char *b)
{

	return (a != NULL && strcmp(a, b) == 0);
}

/* 0, 1 and 2 are the modes; anything else is off and gets logged. */
enum rpi5btMode
rpi5btModeParse(int value)
{

	switch (value) {
	case RPI5BT_MODE_OFF:
	case RPI5BT_MODE_CHECK:
	case RPI5BT_MODE_USE:
		return ((enum rpi5btMode)value);
	default:
		return (RPI5BT_MODE_BAD);
	}
}

/* 0 and 1 are off and on; anything else is off and gets logged. */
enum rpi5btAfe
rpi5btAfeParse(int value)
{

	if (value == RPI5BT_AFE_OFF || value == RPI5BT_AFE_ON)
		return ((enum rpi5btAfe)value);
	return (RPI5BT_AFE_BAD);
}

/* 0 and 1 are off and on; anything else is off and gets logged. */
enum rpi5btPullOpt
rpi5btPullParse(int value)
{

	if (value == RPI5BT_PULLOPT_OFF || value == RPI5BT_PULLOPT_ON)
		return ((enum rpi5btPullOpt)value);
	return (RPI5BT_PULLOPT_BAD);
}

/*
 * The SMBIOS SKU, which the firmware writes as the board revision code
 * in up to 16 hex digits: a 32-bit new-style code of type Pi 5 Model B.
 */
bool
rpi5btRevisionOk(const char *sku)
{
	uint64_t code = 0;
	size_t i;
	char c;

	if (sku == NULL || sku[0] == '\0')
		return (false);
	for (i = 0; sku[i] != '\0'; i++) {
		if (i == SKU_MAX_DIGITS)
			return (false);
		c = sku[i];
		if (c >= '0' && c <= '9')
			code = code * 16 + (uint64_t)(c - '0');
		else if (c >= 'a' && c <= 'f')
			code = code * 16 + (uint64_t)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			code = code * 16 + (uint64_t)(c - 'A' + 10);
		else
			return (false);
	}
	return (code <= 0xffffffffu && (code & REV_NEW_STYLE) != 0 &&
	    REV_TYPE(code) == REV_TYPE_PI5);
}

/*
 * The guards that need no hardware, in order; the first that fails is
 * returned.  The child, the reservation and the interrupt
 * are checked by the kernel side afterwards.
 */
enum rpi5btGuard
rpi5btGuardCheck(const struct rpi5btFacts *f)
{
	size_t i, n;

	if (!rpi5btStrEq(f->product, RPI5BT_PRODUCT))
		return (RPI5BT_GUARD_PRODUCT);
	n = sizeof(rpi5btFirmware) / sizeof(rpi5btFirmware[0]);
	for (i = 0; i < n; i++)
		if (rpi5btStrEq(f->biosVendor, rpi5btFirmware[i].vendor) &&
		    rpi5btStrEq(f->biosVersion, rpi5btFirmware[i].version))
			break;
	if (i == n)
		return (RPI5BT_GUARD_FIRMWARE);
	if (!rpi5btRevisionOk(f->sku))
		return (RPI5BT_GUARD_REVISION);
	if (!f->acpiAttached)
		return (RPI5BT_GUARD_ACPI);
	return (RPI5BT_GUARD_OK);
}

const char *
rpi5btGuardText(enum rpi5btGuard guard)
{

	if ((unsigned)guard >= RPI5BT_GUARD_NUM)
		return ("unknown guard");
	return (rpi5btGuardTexts[guard]);
}

/* The text of a state every outcome shares; false for the others. */
static bool
rpi5btCommonText(char *buf, size_t len, enum rpi5btState state,
    enum rpi5btGuard guard)
{

	switch (state) {
	case RPI5BT_STATE_OFF:
		snprintf(buf, len, "off");
		return (true);
	case RPI5BT_STATE_NOT_USED:
		snprintf(buf, len, "not used: %s", rpi5btGuardText(guard));
		return (true);
	default:
		return (false);
	}
}

void
rpi5btUartText(char *buf, size_t len, enum rpi5btState state,
    enum rpi5btGuard guard, uint32_t mcr, uint32_t lcr, uint32_t ier)
{

	if (rpi5btCommonText(buf, len, state, guard))
		return;
	if (state == RPI5BT_STATE_CHECKED)
		snprintf(buf, len, "checked: mcr 0x%02x lcr 0x%02x ier 0x%02x",
		    (unsigned)mcr, (unsigned)lcr, (unsigned)ier);
	else
		snprintf(buf, len, "attached");
}

void
rpi5btAfeText(char *buf, size_t len, enum rpi5btAfe afe, uint32_t wrote,
    uint32_t readBack)
{

	switch (afe) {
	case RPI5BT_AFE_ON:
		snprintf(buf, len, "on: mcr 0x%02x", (unsigned)readBack);
		break;
	case RPI5BT_AFE_NOT_TAKEN:
		snprintf(buf, len, "not taken: wrote 0x%02x read 0x%02x",
		    (unsigned)wrote, (unsigned)readBack);
		break;
	case RPI5BT_AFE_BAD:
		snprintf(buf, len, "off: bad value");
		break;
	default:
		snprintf(buf, len, "off");
		break;
	}
}

void
rpi5btPullText(char *buf, size_t len, enum rpi5btPullState state,
    uint32_t old)
{

	switch (state) {
	case RPI5BT_PULLSTATE_BAD:
		snprintf(buf, len, "off: bad value");
		break;
	case RPI5BT_PULLSTATE_NEEDS_PINS:
		snprintf(buf, len, "off: needs hw.rpi5bt.pins=2");
		break;
	case RPI5BT_PULLSTATE_BUSY:
		snprintf(buf, len, "not set: the register range is not free");
		break;
	case RPI5BT_PULLSTATE_SET:
		snprintf(buf, len, "pull-up set on pins 25 and 27 "
		    "(was 0x%03x)", (unsigned)(old & RPI5BT_PULL_MASK));
		break;
	case RPI5BT_PULLSTATE_DIFFERS:
		snprintf(buf, len, "pull-up written, read back differs "
		    "(was 0x%03x)", (unsigned)(old & RPI5BT_PULL_MASK));
		break;
	case RPI5BT_PULLSTATE_RESTORED:
		snprintf(buf, len, "restored");
		break;
	default:
		snprintf(buf, len, "off");
		break;
	}
}

/*
 * One log line of the pin controller dump: the byte offset of the first
 * word, then the words as 8 hex digits.  The kernel's snprintf and the
 * host's print the same text.
 */
size_t
rpi5btPinsRow(char *buf, size_t len, unsigned first, const uint32_t *words,
    unsigned n)
{
	size_t used;
	unsigned i;
	int r;

	if (n == 0 || n > RPI5BT_PINS_ROW_WORDS || len == 0)
		return (0);
	r = snprintf(buf, len, "pinctrl +0x%02x:", first * 4);
	if (r < 0 || (size_t)r >= len)
		return (0);
	used = (size_t)r;
	for (i = 0; i < n; i++) {
		r = snprintf(buf + used, len - used, " %08x", words[i]);
		if (r < 0 || (size_t)r >= len - used)
			return (0);
		used += (size_t)r;
	}
	return (used);
}
