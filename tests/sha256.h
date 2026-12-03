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

/* Minimal SHA-256 for the tests (checks the patch files against firmware.list). */

#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SHA_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

/* Hash len bytes and write 64 lower-case hex digits plus NUL to out. */
static inline void
sha256Hex(const uint8_t *data, size_t len, char out[65])
{
	static const uint32_t k[64] = {
		0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b,
		0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
		0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7,
		0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
		0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152,
		0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
		0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
		0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
		0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819,
		0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
		0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
		0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
		0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
	};
	uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
	    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
	uint32_t w[64], a[8], t1, t2;
	uint8_t blk[128];
	size_t done, rem, nblk, b, i;
	uint64_t bits = (uint64_t)len * 8;

	for (done = 0; done <= len; ) {
		rem = len - done;
		if (rem >= 64) {
			memcpy(blk, data + done, 64);
			nblk = 1;
			done += 64;
		} else {
			memset(blk, 0, sizeof(blk));
			memcpy(blk, data + done, rem);
			blk[rem] = 0x80;
			nblk = rem < 56 ? 1 : 2;
			for (i = 0; i < 8; i++)
				blk[nblk * 64 - 1 - i] = (uint8_t)(bits >> (8 * i));
			done = len + 1;
		}
		for (b = 0; b < nblk; b++) {
			for (i = 0; i < 16; i++)
				w[i] = (uint32_t)blk[b * 64 + i * 4] << 24 |
				    (uint32_t)blk[b * 64 + i * 4 + 1] << 16 |
				    (uint32_t)blk[b * 64 + i * 4 + 2] << 8 |
				    blk[b * 64 + i * 4 + 3];
			for (i = 16; i < 64; i++)
				w[i] = (SHA_ROR(w[i - 2], 17) ^ SHA_ROR(w[i - 2], 19) ^
				    (w[i - 2] >> 10)) + w[i - 7] +
				    (SHA_ROR(w[i - 15], 7) ^ SHA_ROR(w[i - 15], 18) ^
				    (w[i - 15] >> 3)) + w[i - 16];
			memcpy(a, h, sizeof(a));
			for (i = 0; i < 64; i++) {
				t1 = a[7] + (SHA_ROR(a[4], 6) ^ SHA_ROR(a[4], 11) ^
				    SHA_ROR(a[4], 25)) + ((a[4] & a[5]) ^
				    (~a[4] & a[6])) + k[i] + w[i];
				t2 = (SHA_ROR(a[0], 2) ^ SHA_ROR(a[0], 13) ^
				    SHA_ROR(a[0], 22)) + ((a[0] & a[1]) ^
				    (a[0] & a[2]) ^ (a[1] & a[2]));
				memmove(a + 1, a, 7 * sizeof(a[0]));
				a[4] += t1;
				a[0] = t1 + t2;
			}
			for (i = 0; i < 8; i++)
				h[i] += a[i];
		}
		if (rem < 64)
			break;
	}
	for (i = 0; i < 8; i++)
		snprintf(out + i * 8, 9, "%08x", h[i]);
}

#endif /* SHA256_H */
