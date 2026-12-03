/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Kernel shim: time, malloc, mutex, mbuf.  See kshim.h (what this proves).
 */

#include <stdio.h>

#include "kshimapi.h"

struct shimState shim;
struct malloc_type M_NETGRAPH[1];
const struct ng_parse_type ng_parse_struct_type, ng_parse_uint32_type;

/* Forget counters and injection; the clock restarts at one second. */
void
shimReset(void)
{

	memset(&shim, 0, sizeof(shim));
	shim.nowMs = 1000;
}

/* Report leaks and violations; 0 when clean. */
int
shimLeaks(const char *what)
{
	int bad = shim.liveAlloc || shim.liveMbufs || shim.liveItems ||
	    shim.liveMsgs || shim.lockDepth || shim.violations;

	if (bad)
		printf("FAIL %s: alloc=%d mbufs=%d items=%d msgs=%d locks=%d "
		    "violations=%d\n", what, shim.liveAlloc, shim.liveMbufs,
		    shim.liveItems, shim.liveMsgs, shim.lockDepth,
		    shim.violations);
	return (bad);
}

sbintime_t
getsbinuptime(void)
{

	return ((sbintime_t)shim.nowMs * SBT_1MS);
}

/* Kernel malloc: counted; without M_ZERO the memory is poisoned. */
void *
shimMalloc(size_t size, struct malloc_type *type, int flags)
{
	void *p = (malloc)(size);

	(void)type;
	if (p == NULL)
		return (NULL);
	memset(p, (flags & M_ZERO) ? 0 : 0xab, size);
	shim.liveAlloc++;
	return (p);
}

void
shimFree(void *p, struct malloc_type *type)
{

	(void)type;
	if (p == NULL)
		return;
	shim.liveAlloc--;
	(free)(p);
}

void
mtx_init(struct mtx *m, const char *name, const char *type, int opts)
{

	(void)name;
	(void)type;
	(void)opts;
	m->locked = 0;
}

/* A default mutex is not recursive: locking it twice is a violation. */
void
mtx_lock(struct mtx *m)
{

	if (m->locked)
		shim.violations++;
	m->locked = 1;
	shim.lockDepth++;
}

void
mtx_unlock(struct mtx *m)
{

	if (!m->locked)
		shim.violations++;
	else
		shim.lockDepth--;
	m->locked = 0;
}

/* Destroying a held mutex is a violation. */
void
mtx_destroy(struct mtx *m)
{

	if (m->locked)
		shim.violations++;
}

/* A fresh counted mbuf. */
static struct mbuf *
mbufNew(void)
{
	struct mbuf *m = (calloc)(1, sizeof(*m));

	m->m_data = m->m_buf;
	shim.liveMbufs++;
	return (m);
}

/* Copy len bytes into a chain of mbufs; the first carries the length. */
struct mbuf *
shimMbufChain(const uint8_t *data, size_t len, size_t chunk)
{
	struct mbuf *head = NULL, *tail = NULL, *m;
	size_t take, total = len;

	if (chunk == 0 || chunk > SHIM_MBUF_DATA)
		chunk = SHIM_MBUF_DATA;
	do {
		m = mbufNew();
		take = len < chunk ? len : chunk;
		memcpy(m->m_data, data, take);
		m->m_len = (int)take;
		data += take;
		len -= take;
		if (head == NULL)
			head = m;
		else
			tail->m_next = m;
		tail = m;
	} while (len > 0);
	head->m_pkthdr.len = (int)total;
	return (head);
}

/* Like the kernel's: a chain of len bytes with a packet header. */
struct mbuf *
m_devget(char *buf, int len, int offset, void *ifp, void *copy)
{
	struct mbuf *m;

	(void)offset;
	(void)ifp;
	(void)copy;
	if (++shim.nDevget == shim.failDevget || len <= 0)
		return (NULL);
	m = shimMbufChain((const uint8_t *)buf, (size_t)len, SHIM_MBUF_DATA);
	m->m_pkthdr.len = len;
	return (m);
}

/* Copy len bytes from offset; reading past the chain is a violation. */
void
m_copydata(const struct mbuf *m, int off, int len, void *buf)
{
	uint8_t *out = buf;
	int n;

	while (off > 0 && m != NULL && off >= m->m_len) {
		off -= m->m_len;
		m = m->m_next;
	}
	while (len > 0) {
		if (m == NULL) {
			shim.violations++;
			return;
		}
		n = m->m_len - off;
		if (n > len)
			n = len;
		memcpy(out, m->m_data + off, (size_t)n);
		out += n;
		len -= n;
		off = 0;
		m = m->m_next;
	}
}

/* Free a chain (not m_nextpkt, as the kernel). */
void
m_freem(struct mbuf *m)
{
	struct mbuf *next;

	for (; m != NULL; m = next) {
		next = m->m_next;
		shim.liveMbufs--;
		(free)(m);
	}
}

/* Flatten a chain. */
size_t
shimMbufBytes(const struct mbuf *m, uint8_t *out, size_t size)
{
	size_t n = 0;

	for (; m != NULL; m = m->m_next) {
		if (n + (size_t)m->m_len > size)
			return (n);
		memcpy(out + n, m->m_data, (size_t)m->m_len);
		n += (size_t)m->m_len;
	}
	return (n);
}
