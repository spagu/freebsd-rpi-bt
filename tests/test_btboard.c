/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of lib/btboard.c: serial number text, tty unit, baud clock and
 * mini UART through stand-in ofwdump and sysctl programs found on PATH.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "btboard.h"
#include "testlib.h"
#include "wraps.h"

static const char layout[] =
    "Node 0x48: \n  serial-number:\n    30 30 30 30 30 30 61 62 00 \n"
    "    '0000000012AB34cd'\n";

/* Write an executable /bin/sh script name in dir that runs body. */
static void
stub(const char *dir, const char *name, const char *body)
{
	char path[160];
	FILE *fp;

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	fp = fopen(path, "w");
	CHECK(fp != NULL);
	if (fp == NULL)
		return;
	fprintf(fp, "#!/bin/sh\n%s\n", body);
	fclose(fp);
	chmod(path, 0755);
}

static void
removeStub(const char *dir, const char *name)
{
	char path[160];

	snprintf(path, sizeof(path), "%s/%s", dir, name);
	unlink(path);
}

static void
testParse(void)
{
	char out[BT_SERIAL_MAX];
	char tiny[4];

	CHECK_EQ(btOfwSerialParse(layout, out, sizeof(out)), 0);
	CHECK_STR(out, "0000000012AB34cd");
	/* The hex dump line and the property name are not the value. */
	CHECK_EQ(btOfwSerialParse("  serial-number:\n    30 31 00 \n", out,
	    sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("", out, sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("no newline, no value", out, sizeof(out)),
	    -1);
	CHECK_EQ(btOfwSerialParse("    '12ab'", out, sizeof(out)), 0);
	CHECK_STR(out, "12ab");
	CHECK_EQ(btOfwSerialParse("\t'ab' \r\n", out, sizeof(out)), 0);
	CHECK_STR(out, "ab");
	/* Not a lone hex string. */
	CHECK_EQ(btOfwSerialParse("x '12'\n", out, sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("'12\n", out, sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("''\n", out, sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("'zz'\n", out, sizeof(out)), -1);
	CHECK_EQ(btOfwSerialParse("'12' x\n", out, sizeof(out)), -1);
	/* A bad line is skipped, the next good one wins. */
	CHECK_EQ(btOfwSerialParse("'zz'\n'12'\n'34'\n", out, sizeof(out)), 0);
	CHECK_STR(out, "12");
	/* Too long for the buffer. */
	CHECK_EQ(btOfwSerialParse("'123456'\n", tiny, sizeof(tiny)), -1);
	CHECK_EQ(btOfwSerialParse("'1234'\n", tiny, sizeof(tiny)), -1);
	CHECK_EQ(btOfwSerialParse("'12'\n", tiny, sizeof(tiny)), 0);
}

static void
testUnit(void)
{
	char name[40];

	CHECK_EQ(btTtyUnit("/dev/cuau0"), 0);
	CHECK_EQ(btTtyUnit("/dev/ttyu12"), 12);
	CHECK_EQ(btTtyUnit("cuau3"), 3);
	CHECK_EQ(btTtyUnit("/dev/cuau"), -1);
	CHECK_EQ(btTtyUnit("/dev/cuau1x"), -1);
	CHECK_EQ(btTtyUnit("/dev/cuau1000"), -1);
	CHECK_EQ(btTtyUnit("/dev/pts/3"), -1);
	CHECK_EQ(btTtyUnit("/dev/ttyv0"), -1);
	CHECK_EQ(btRclkName("/dev/cuau2", name, sizeof(name)), 0);
	CHECK_STR(name, "dev.uart.2.rclk");
	CHECK_EQ(btRclkName("/dev/null", name, sizeof(name)), -1);
	CHECK_EQ(btSpeedNeedsClock(115200, 0), 0);
	CHECK_EQ(btSpeedNeedsClock(921600, 0), 1);
	CHECK_EQ(btSpeedNeedsClock(921600, 48000000UL), 0);
	CHECK_EQ(btSpeedNeedsClock(9600, 0), 0);
	/* Mini UART: uart_mu's divisor of 250 MHz, at most 2% off. */
	CHECK_EQ(btMiniUartError(460800), 3);
	CHECK_EQ(btMiniUartSpeedOk(115200), 1);
	CHECK_EQ(btMiniUartSpeedOk(921600), 1);
	CHECK_EQ(btMiniUartSpeedOk(1500000), 1);
	CHECK_EQ(btMiniUartSpeedOk(1000000), 0);
	CHECK_EQ(btMiniUartSpeedOk(3000000), 0);
}

static void
testReaders(void)
{
	char dir[64], out[BT_SERIAL_MAX], oldPath[1024];
	unsigned long rclk = 7;
	const char *p = getenv("PATH");

	snprintf(oldPath, sizeof(oldPath), "%s", p != NULL ? p : "");
	strcpy(dir, "/tmp/btb.XXXXXX");
	CHECK(mkdtemp(dir) != NULL);
	setenv("PATH", dir, 1);

	/* No ofwdump and no sysctl on PATH: both questions are unanswered. */
	CHECK_EQ(btOfwSerial(out, sizeof(out)), -1);
	CHECK_EQ(btUartRclk("/dev/cuau0", &rclk), -1);
	CHECK_EQ(rclk, 7);

	stub(dir, "ofwdump",
	    "printf \"Node 0x48:\\n    30 30 \\n    '%s'\\n\" ab12");
	CHECK_EQ(btOfwSerial(out, sizeof(out)), 0);
	CHECK_STR(out, "ab12");
	stub(dir, "ofwdump", "exit 1");
	CHECK_EQ(btOfwSerial(out, sizeof(out)), -1);

	stub(dir, "sysctl", "echo 0");
	CHECK_EQ(btUartRclk("/dev/cuau0", &rclk), 0);
	CHECK_EQ(rclk, 0);
	stub(dir, "sysctl", "[ \"$2\" = dev.uart.1.rclk ] && echo 48000000");
	CHECK_EQ(btUartRclk("/dev/cuau1", &rclk), 0);
	CHECK_EQ(rclk, 48000000UL);
	stub(dir, "sysctl", "echo unknown");
	CHECK_EQ(btUartRclk("/dev/cuau0", &rclk), -1);
	stub(dir, "sysctl", "exit 1");
	CHECK_EQ(btUartRclk("/dev/cuau0", &rclk), -1);
	CHECK_EQ(btUartRclk("/dev/pts/1", &rclk), -1);
	CHECK_EQ(btUartIsMiniUart("/dev/cuau1"), 0);

	/* The kind of UART: only the mini UART's exact description counts. */
	stub(dir, "sysctl", "[ \"$2\" = dev.uart.1.%desc ] && "
	    "echo 'BCM2835 Mini-UART'");
	CHECK_EQ(btUartIsMiniUart("/dev/cuau1"), 1);
	CHECK_EQ(btUartIsMiniUart("/dev/ttyu1"), 1);
	CHECK_EQ(btUartIsMiniUart("/dev/cuau0"), 0);
	CHECK_EQ(btUartIsMiniUart("/dev/pts/1"), 0);
	stub(dir, "sysctl", "echo 'ARM PL011 UART'");
	CHECK_EQ(btUartIsMiniUart("/dev/cuau0"), 0);
	stub(dir, "sysctl", "echo 'BCM2835 Mini-UART x'");
	CHECK_EQ(btUartIsMiniUart("/dev/cuau0"), 0);

	fault.popenFail = 1;
	CHECK_EQ(btOfwSerial(out, sizeof(out)), -1);
	CHECK_EQ(btUartRclk("/dev/cuau0", &rclk), -1);
	faultReset();

	removeStub(dir, "ofwdump");
	removeStub(dir, "sysctl");
	rmdir(dir);
	setenv("PATH", oldPath, 1);
}

int
main(void)
{

	testParse();
	testUnit();
	testReaders();
	return (testDone("test_btboard"));
}
