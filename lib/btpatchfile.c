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
 * Reading a patch file into memory: the only stdio use of the bring-up,
 * kept apart from the sequence in btbringup.c.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "btbringup.h"
#include "btuart.h"

#define PATCH_MAX_BYTES		(1024 * 1024)

/* Read a whole patch file, see btbringup.h. */
int
btPatchRead(const char *path, uint8_t **data, size_t *size)
{
	uint8_t *buf, *grown;
	size_t have = 0, cap = 65536;
	FILE *fp;
	int err = 0;

	*data = NULL;
	*size = 0;
	if ((fp = fopen(path, "rb")) == NULL)
		return (BT_ERR_IO);
	if ((buf = malloc(cap)) == NULL)
		err = ENOMEM;
	while (err == 0) {
		have += fread(buf + have, 1, cap - have, fp);
		if (have < cap) {
			err = ferror(fp) ? EIO : -1;	/* -1: end of file */
		} else if (cap >= PATCH_MAX_BYTES) {
			err = EFBIG;
		} else if ((grown = realloc(buf, cap * 2)) == NULL) {
			err = ENOMEM;
		} else {
			buf = grown;
			cap *= 2;
		}
	}
	(void)fclose(fp);
	if (err > 0) {
		free(buf);
		errno = err;
		return (BT_ERR_IO);
	}
	*data = buf;
	*size = have;
	return (BT_OK);
}
