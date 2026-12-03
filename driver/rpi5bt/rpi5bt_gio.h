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
 * rpi5bt, GIO part: the softc and the gpio(4) methods (rpi5bt_giopin.c)
 * that the driver table in rpi5bt_gio.c names.
 */

#ifndef _RPI5BT_GIO_H_
#define	_RPI5BT_GIO_H_

struct rpi5btGioSoftc {
	device_t	dev;
	device_t	busdev;		/* gpiobus child */
	struct resource	*res;		/* bank 0, held while attached */
	struct mtx	mtx;		/* spin: one store at a time */
	uint32_t	dir;		/* direction word read at attach */
	bool		failed;		/* a read-back went wrong */
};

void	rpi5btGioSetState(enum rpi5btState state, enum rpi5btGuard guard,
	    uint32_t word1, uint32_t word2);

device_t rpi5btGioGetBus(device_t dev);
int	rpi5btGioPinMax(device_t dev, int *maxpin);
int	rpi5btGioPinGetName(device_t dev, uint32_t pin, char *name);
int	rpi5btGioPinGetCaps(device_t dev, uint32_t pin, uint32_t *caps);
int	rpi5btGioPinGetFlags(device_t dev, uint32_t pin, uint32_t *flags);
int	rpi5btGioPinSetFlags(device_t dev, uint32_t pin, uint32_t flags);
int	rpi5btGioPinGet(device_t dev, uint32_t pin, uint32_t *value);
int	rpi5btGioPinSet(device_t dev, uint32_t pin, uint32_t value);
int	rpi5btGioPinToggle(device_t dev, uint32_t pin);

#endif /* _RPI5BT_GIO_H_ */
