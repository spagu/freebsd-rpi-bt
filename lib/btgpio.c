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

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "btboard.h"
#include "btgpio.h"

int
btGpioUnit(const char *path)
{
	const char *base = strrchr(path, '/');
	const char *p;
	long unit = 0;

	base = base != NULL ? base + 1 : path;
	if (strncmp(base, "gpioc", 5) != 0)
		return (-1);
	p = base + 5;
	if (!isdigit((unsigned char)*p))
		return (-1);
	for (; isdigit((unsigned char)*p); p++) {
		unit = unit * 10 + (*p - '0');
		if (unit > 999)
			return (-1);
	}
	return (*p == '\0' ? (int)unit : -1);
}

int
btGpioDescIsFirmware(const char *desc)
{

	return (strcmp(desc, BT_GPIO_FW_DESC) == 0);
}

int
btGpioIsFirmware(const char *path)
{
	char cmd[80], buf[96];
	int unit = btGpioUnit(path);

	if (unit < 0)
		return (-1);
	snprintf(cmd, sizeof(cmd), "sysctl -n dev.gpio.%d.%%desc 2>/dev/null",
	    unit);
	if (btReadCommand(cmd, buf, sizeof(buf)) != 0)
		return (-1);
	buf[strcspn(buf, "\n")] = '\0';
	if (buf[0] == '\0')
		return (-1);
	return (btGpioDescIsFirmware(buf));
}

int
btGpioInvertRead(int forced, int detected)
{

	return (forced != 0 || detected == 1);
}
