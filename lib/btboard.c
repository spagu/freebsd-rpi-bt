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

/* Board questions: serial number, UART baud clock and kind, see btboard.h. */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "auxmu.h"
#include "btboard.h"

#define ANSWER_MAX	4096

/* Run a shell command, read up to len - 1 bytes of its output; 0 or -1. */
static int
readCommand(const char *cmd, char *buf, size_t len)
{
	FILE *fp;
	size_t n;

	fp = popen(cmd, "r");
	if (fp == NULL)
		return (-1);
	n = fread(buf, 1, len - 1, fp);
	buf[n] = '\0';
	(void)pclose(fp);
	return (0);
}

/*
 * Number of hex digits of a line that holds only a quoted hex string
 * between blanks (0 if it is anything else); *start is the first digit.
 */
static size_t
quotedHex(const char *line, size_t *start)
{
	const char *p = line;
	size_t n = 0;

	while (*p == ' ' || *p == '\t')
		p++;
	if (*p++ != '\'')
		return (0);
	*start = (size_t)(p - line);
	while (isxdigit((unsigned char)*p)) {
		p++;
		n++;
	}
	if (n == 0 || *p++ != '\'')
		return (0);
	while (*p == ' ' || *p == '\t' || *p == '\r')
		p++;
	return (*p == '\n' || *p == '\0' ? n : 0);
}

int
btOfwSerialParse(const char *text, char *out, size_t outLen)
{
	const char *line = text;
	size_t n, start = 0;

	while (*line != '\0') {
		n = quotedHex(line, &start);
		if (n != 0 && n < outLen) {
			memcpy(out, line + start, n);
			out[n] = '\0';
			return (0);
		}
		line = strchr(line, '\n');
		if (line == NULL)
			break;
		line++;
	}
	return (-1);
}

int
btOfwSerial(char *out, size_t outLen)
{
	char buf[ANSWER_MAX];

	if (readCommand("ofwdump -P serial-number / 2>/dev/null", buf,
	    sizeof(buf)) != 0)
		return (-1);
	return (btOfwSerialParse(buf, out, outLen));
}

int
btTtyUnit(const char *path)
{
	const char *base = strrchr(path, '/');
	const char *p;
	long unit = 0;

	base = base != NULL ? base + 1 : path;
	if (strncmp(base, "cuau", 4) != 0 && strncmp(base, "ttyu", 4) != 0)
		return (-1);
	p = base + 4;
	if (!isdigit((unsigned char)*p))
		return (-1);
	for (; isdigit((unsigned char)*p); p++) {
		unit = unit * 10 + (*p - '0');
		if (unit > 999)
			return (-1);
	}
	return (*p == '\0' ? (int)unit : -1);
}

/* The sysctl leaf of the uart(4) unit of a tty, "dev.uart.0.rclk"; 0 or -1. */
static int
uartSysctlName(const char *path, const char *leaf, char *name, size_t nameLen)
{
	int unit = btTtyUnit(path);

	if (unit < 0)
		return (-1);
	snprintf(name, nameLen, "dev.uart.%d.%s", unit, leaf);
	return (0);
}

/* Value of that sysctl, first line only; 0 or -1. */
static int
uartSysctl(const char *path, const char *leaf, char *buf, size_t len)
{
	char name[40], cmd[80];

	if (uartSysctlName(path, leaf, name, sizeof(name)) != 0)
		return (-1);
	snprintf(cmd, sizeof(cmd), "sysctl -n %s 2>/dev/null", name);
	if (readCommand(cmd, buf, len) != 0)
		return (-1);
	buf[strcspn(buf, "\n")] = '\0';
	return (0);
}

int
btRclkName(const char *path, char *name, size_t nameLen)
{

	return (uartSysctlName(path, "rclk", name, nameLen));
}

int
btUartRclk(const char *path, unsigned long *rclk)
{
	char buf[64], *end;
	unsigned long v;

	if (uartSysctl(path, "rclk", buf, sizeof(buf)) != 0)
		return (-1);
	v = strtoul(buf, &end, 10);
	if (end == buf || *end != '\0')
		return (-1);
	*rclk = v;
	return (0);
}

int
btUartIsMiniUart(const char *path)
{
	char buf[64];

	return (uartSysctl(path, "%desc", buf, sizeof(buf)) == 0 &&
	    strcmp(buf, BT_MINI_UART_DESC) == 0);
}

uint32_t
btMiniUartError(uint32_t speed)
{

	return (auxMuErrorPermille(AUXMU_CLOCK, speed));
}

int
btMiniUartSpeedOk(uint32_t speed)
{

	return (btMiniUartError(speed) <= AUXMU_ERROR_MAX);
}

int
btSpeedNeedsClock(uint32_t speed, unsigned long rclk)
{

	return (speed > BT_START_SPEED && rclk == 0);
}
