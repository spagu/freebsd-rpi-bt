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
 * rpi5bt: what the UART part (rpi5bt_uart.c) and the GIO part
 * (rpi5bt_gio.c) share, implemented in rpi5bt.c.
 */

#ifndef _RPI5BT_VAR_H_
#define	_RPI5BT_VAR_H_

/* hw.rpi5bt.uart and hw.rpi5bt.gio, read once per load. */
extern int	rpi5btUartMode;
extern int	rpi5btGioMode;
extern char	rpi5btUartState[RPI5BT_TEXT_LEN];
extern char	rpi5btGioState[RPI5BT_TEXT_LEN];

/*
 * The mode of a part from its tunable; a bad value is logged and is
 * off.  part is "uart" or "gio".
 */
enum rpi5btMode	rpi5btModeGet(const char *part, int *mode);

/*
 * The guards that need no hardware (rpi5btGuardCheck) with the facts
 * of this boot; a failure is logged once with the SMBIOS strings.
 */
enum rpi5btGuard rpi5btGuardsHold(const char *part, bool forGio);

/* A child of nexus0 named name, or NULL; quiet, not yet probed. */
device_t	rpi5btAddChild(device_t nexus, const char *name);

/* Remove a child added by rpi5btAddChild; NULL is a no-op. */
void		rpi5btDeleteChild(device_t child);

/*
 * Reserve [base, base + size) for child, read the 32-bit words at the
 * n offsets into out, release.  0, or EBUSY when the range is taken.
 */
int		rpi5btReadWords(device_t child, uint64_t base, uint32_t size,
		    const uint32_t *offs, uint32_t *out, int n);

/*
 * The uart(4) class of the UART part, by hw.rpi5bt.afe: the plain
 * ns8250 class, or the same with auto flow control (rpi5bt_afe.c).
 */
struct uart_class;
struct uart_class *rpi5btAfeClassGet(void);

/* Free the flow control class's method cache; after the child is gone. */
void		rpi5btAfeUnload(void);

#endif /* _RPI5BT_VAR_H_ */
