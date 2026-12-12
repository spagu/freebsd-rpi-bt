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
 * What the tools ask the board: the serial number of the node tree
 * (ofwdump), the baud clock of the UART (sysctl dev.uart.N.rclk) and
 * whether the UART is the mini UART (sysctl dev.uart.N.%desc).  The parsers
 * are pure; the readers run the two programs found on PATH.
 */

#ifndef BTBOARD_H
#define BTBOARD_H

#include <stddef.h>
#include <stdint.h>

/* Speed the radio starts at; a higher one needs a UART baud clock. */
#define BT_START_SPEED	115200

/* Run a shell command, read up to len - 1 bytes of its output; 0 or -1. */
int btReadCommand(const char *cmd, char *buf, size_t len);

/* Longest serial text btOfwSerial and btOfwSerialParse can return. */
#define BT_SERIAL_MAX	64

/*
 * The board serial from the text "ofwdump -P serial-number /" prints: the
 * first line holding only a quoted hex string.  0 and the digits in out,
 * or -1 when no line has one (or it does not fit).
 */
int btOfwSerialParse(const char *text, char *out, size_t outLen);

/* Run ofwdump and parse its answer; 0 or -1 (no ofwdump, no serial). */
int btOfwSerial(char *out, size_t outLen);

/*
 * The unit of a UART tty: 0 for /dev/cuau0 and /dev/ttyu0 (any directory,
 * "cuau0" alone too), 3 for cuau3; -1 for anything else.
 */
int btTtyUnit(const char *path);

/* The sysctl of the baud clock of a tty, "dev.uart.0.rclk"; 0 or -1. */
int btRclkName(const char *path, char *name, size_t nameLen);

/* Read that sysctl; 0 and the value, or -1 when the tty or value is unknown. */
int btUartRclk(const char *path, unsigned long *rclk);

/* 1 if speed cannot be set because the UART has no baud clock (rclk 0). */
int btSpeedNeedsClock(uint32_t speed, unsigned long rclk);

/* What uart(4) calls the mini UART (sys/dev/uart/uart_dev_mu.c:421). */
#define BT_MINI_UART_DESC	"BCM2835 Mini-UART"

/*
 * 1 if the tty is a mini UART unit (dev.uart.N.%desc); 0 if it is another
 * UART or the question has no answer.
 */
int btUartIsMiniUart(const char *path);

/*
 * The mini UART ignores rclk: uart_mu divides a fixed 250 MHz.  Its error
 * at speed, in thousandths, and 1 if that is within AUXMU_ERROR_MAX.
 */
uint32_t btMiniUartError(uint32_t speed);
int btMiniUartSpeedOk(uint32_t speed);

#endif /* BTBOARD_H */
