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
 * Whether the read-back of a GPIO controller is inverted.  The firmware
 * expander of the Raspberry Pi (raspberrypi_gpio(4) in FreeBSD) returns the
 * inverse of the level of a line, and gpio(4) gives user space no flag for
 * it.  The controller is recognised by its newbus description, which
 * sysctl(8) shows as dev.gpio.N.%desc for /dev/gpiocN.  The parsers are
 * pure; the reader runs sysctl found on PATH.
 */

#ifndef BTGPIO_H
#define BTGPIO_H

/* What the firmware expander's driver calls the controller. */
#define BT_GPIO_FW_DESC	"Raspberry Pi Firmware GPIO controller"

/*
 * The unit of a gpioc device: 1 for /dev/gpioc1 ("gpioc1" alone too), up to
 * 999; -1 for anything else.
 */
int btGpioUnit(const char *path);

/* 1 if desc is exactly BT_GPIO_FW_DESC, else 0. */
int btGpioDescIsFirmware(const char *desc);

/*
 * 1 if the controller behind a gpioc device is the firmware expander, 0 if
 * it is another controller, -1 if the question has no answer (not a gpioc
 * device, no sysctl, no such controller).
 */
int btGpioIsFirmware(const char *path);

/*
 * Whether a read-back is to be inverted: 1 when the caller forced it (the
 * -I flag), or when detected is 1; else 0.  detected is the answer of
 * btGpioIsFirmware(), and -1 (unknown) does not invert.
 */
int btGpioInvertRead(int forced, int detected);

#endif /* BTGPIO_H */
