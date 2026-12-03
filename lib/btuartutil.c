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
 * Small helpers of the tty layer that need no state: the clock, the speed
 * constant mapping, the hex trace, error and sleep text.  Split from
 * btuart.c to keep that file to the line discipline and the command cycle.
 */

#include <errno.h>
#include <stdio.h>
#include <time.h>
#include <termios.h>

#include "btuart.h"
#include "btuartint.h"

/* Monotonic clock in milliseconds. */
uint64_t
btNowMs(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ((uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000);
}

/* Map a numeric speed to a termios constant; 0 if unsupported here. */
speed_t
btSpeedConst(uint32_t speed)
{
#ifdef __FreeBSD__
	return ((speed_t)speed);	/* any rate the driver accepts */
#else
	switch (speed) {
	case 9600: return (B9600);
	case 19200: return (B19200);
	case 38400: return (B38400);
	case 57600: return (B57600);
	case 115200: return (B115200);
	case 230400: return (B230400);
	case 460800: return (B460800);
	case 921600: return (B921600);
	case 1000000: return (B1000000);
	case 2000000: return (B2000000);
	case 3000000: return (B3000000);
	default: return (0);
	}
#endif
}

/* Print one packet in hex to stderr; dir is '>' (sent) or '<' (received). */
void
btTraceHex(const struct btUart *u, char dir, const uint8_t *p, size_t len)
{
	size_t i;

	if (!u->trace)
		return;
	fprintf(stderr, "%c", dir);
	for (i = 0; i < len; i++)
		fprintf(stderr, " %02x", p[i]);
	fprintf(stderr, "\n");
}

const char *
btErrText(int err)
{
	switch (err) {
	case BT_OK: return ("ok");
	case BT_ERR_IO: return ("I/O error on the tty");
	case BT_ERR_TIMEOUT: return ("no answer before the timeout");
	case BT_ERR_STATUS: return ("controller reported an error status");
	case BT_ERR_PROTO: return ("malformed answer");
	case BT_ERR_ARG: return ("invalid argument");
	default: return ("unknown error");
	}
}

void
btSleepMs(unsigned ms)
{
	struct timespec end;

	/*
	 * Sleep to an absolute deadline: restarting nanosleep() with the
	 * remaining time loses up to a tick per signal on FreeBSD (measured:
	 * 7 ms short on 150 ms with a 20 ms timer).
	 */
	clock_gettime(CLOCK_MONOTONIC, &end);
	end.tv_sec += ms / 1000;
	end.tv_nsec += (long)(ms % 1000) * 1000000L;
	if (end.tv_nsec >= 1000000000L) {
		end.tv_sec++;
		end.tv_nsec -= 1000000000L;
	}
	while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &end, NULL) == EINTR)
		;
}
