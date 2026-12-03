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
 * Pure Bluetooth address handling. btAddrIsDefault and btAddrFromSerial
 * implement docs/chip.md section 6 "The radio's address".
 */

#include <stddef.h>
#include <string.h>

#include "btaddr.h"

#define ADDR_TEXT_LEN	17
#define SERIAL_DIGITS	16

/* Value of one hex digit, or -1. */
static int
hexVal(char c)
{
	if (c >= '0' && c <= '9')
		return (c - '0');
	if (c >= 'a' && c <= 'f')
		return (c - 'a' + 10);
	if (c >= 'A' && c <= 'F')
		return (c - 'A' + 10);
	return (-1);
}

/* Value of two hex digits starting at s, or -1. */
static int
hexByte(const char *s)
{
	int hi, lo;

	hi = hexVal(s[0]);
	lo = hexVal(s[1]);
	if (hi < 0 || lo < 0)
		return (-1);
	return (hi << 4 | lo);
}

int
btAddrParse(const char *text, struct btAddr *a)
{
	struct btAddr tmp;
	int i, v;

	if (text == NULL || a == NULL || strlen(text) != ADDR_TEXT_LEN)
		return (-1);
	for (i = 0; i < 6; i++) {
		if (i > 0 && text[i * 3 - 1] != ':')
			return (-1);
		v = hexByte(text + i * 3);
		if (v < 0)
			return (-1);
		tmp.b[5 - i] = (uint8_t)v;
	}
	*a = tmp;
	return (0);
}

void
btAddrFormat(const struct btAddr *a, char out[18])
{
	static const char digits[] = "0123456789abcdef";
	int i;

	for (i = 0; i < 6; i++) {
		uint8_t v = a->b[5 - i];

		out[i * 3] = digits[v >> 4];
		out[i * 3 + 1] = digits[v & 0xf];
		out[i * 3 + 2] = (i < 5) ? ':' : '\0';
	}
}

int
btAddrIsDefault(const struct btAddr *a)
{
	static const uint8_t zero[6];
	static const uint8_t filler[6] = { 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa };

	if (memcmp(a->b, zero, 6) == 0 || memcmp(a->b, filler, 6) == 0)
		return (1);
	/* Printed 43:43:.. or 43:45:..: b[5] is the first printed byte. */
	return (a->b[5] == 0x43 && (a->b[4] == 0x43 || a->b[4] == 0x45));
}

int
btAddrFromSerial(const char *serial, struct btAddr *a)
{
	struct btAddr tmp;
	size_t i, n;
	int v[3];

	if (serial == NULL || a == NULL)
		return (-1);
	for (n = 0; n < SERIAL_DIGITS; n++)
		if (hexVal(serial[n]) < 0)
			return (-1);
	/* Only whitespace may follow (ofwdump prints a newline). */
	for (i = n; serial[i] != '\0'; i++)
		if (serial[i] != ' ' && serial[i] != '\t' &&
		    serial[i] != '\n' && serial[i] != '\r')
			return (-1);
	/* Drop 8 digits; of the last 8 keep digits 3 to 8 (three bytes). */
	for (i = 0; i < 3; i++)
		v[i] = hexByte(serial + 8 + 2 + i * 2);
	tmp.b[5] = 0xb8;
	tmp.b[4] = 0x27;
	tmp.b[3] = 0xeb;
	tmp.b[2] = (uint8_t)(v[0] ^ 0xaa);
	tmp.b[1] = (uint8_t)(v[1] ^ 0xaa);
	tmp.b[0] = (uint8_t)(v[2] ^ 0xaa);
	*a = tmp;
	return (0);
}
