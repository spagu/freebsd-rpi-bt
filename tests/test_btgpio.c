/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host tests of lib/btgpio.c: the unit of a gpioc device, the description
 * of the firmware expander, the read through a stand-in sysctl program on
 * PATH, and the decision to invert the read-back.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "btgpio.h"
#include "testlib.h"
#include "wraps.h"

static void
testUnit(void)
{

	CHECK_EQ(btGpioUnit("/dev/gpioc0"), 0);
	CHECK_EQ(btGpioUnit("/dev/gpioc1"), 1);
	CHECK_EQ(btGpioUnit("gpioc12"), 12);
	CHECK_EQ(btGpioUnit("/dev/gpioc999"), 999);
	CHECK_EQ(btGpioUnit("/dev/gpioc1000"), -1);
	CHECK_EQ(btGpioUnit("/dev/gpioc"), -1);
	CHECK_EQ(btGpioUnit("/dev/gpioc1x"), -1);
	CHECK_EQ(btGpioUnit("/dev/cuau1"), -1);
	CHECK_EQ(btGpioUnit("/dev/gpiobus1"), -1);
	CHECK_EQ(btGpioUnit(""), -1);
}

static void
testDesc(void)
{

	CHECK_EQ(btGpioDescIsFirmware(BT_GPIO_FW_DESC), 1);
	CHECK_EQ(btGpioDescIsFirmware("Raspberry Pi Firmware GPIO controller"),
	    1);
	CHECK_EQ(btGpioDescIsFirmware("BCM2835 GPIO controller"), 0);
	CHECK_EQ(btGpioDescIsFirmware("Raspberry Pi Firmware GPIO controllerx"),
	    0);
	CHECK_EQ(btGpioDescIsFirmware(""), 0);
}

static void
testDecide(void)
{

	/* -I always inverts, whatever the detection says. */
	CHECK_EQ(btGpioInvertRead(1, 1), 1);
	CHECK_EQ(btGpioInvertRead(1, 0), 1);
	CHECK_EQ(btGpioInvertRead(1, -1), 1);
	/* Without -I only a recognised firmware expander inverts. */
	CHECK_EQ(btGpioInvertRead(0, 1), 1);
	CHECK_EQ(btGpioInvertRead(0, 0), 0);
	CHECK_EQ(btGpioInvertRead(0, -1), 0);
}

static void
testReader(void)
{
	char dir[64], oldPath[1024], path[160];
	FILE *fp;
	const char *p = getenv("PATH");

	snprintf(oldPath, sizeof(oldPath), "%s", p != NULL ? p : "");
	strcpy(dir, "/tmp/btg.XXXXXX");
	CHECK(mkdtemp(dir) != NULL);
	setenv("PATH", dir, 1);

	/* No sysctl on PATH, and a device that is no gpioc: no answer. */
	CHECK_EQ(btGpioIsFirmware("/dev/gpioc1"), -1);
	CHECK_EQ(btGpioIsFirmware("/dev/cuau1"), -1);

	snprintf(path, sizeof(path), "%s/sysctl", dir);
	fp = fopen(path, "w");
	CHECK(fp != NULL);
	if (fp != NULL) {
		fprintf(fp, "#!/bin/sh\n[ \"$2\" = 'dev.gpio.1.%%desc' ] && "
		    "echo 'Raspberry Pi Firmware GPIO controller'\n"
		    "[ \"$2\" = 'dev.gpio.0.%%desc' ] && "
		    "echo 'BCM2835 GPIO controller'\nexit 0\n");
		fclose(fp);
		chmod(path, 0755);
	}
	CHECK_EQ(btGpioIsFirmware("/dev/gpioc1"), 1);
	CHECK_EQ(btGpioIsFirmware("/dev/gpioc0"), 0);
	/* The sysctl exists but names nothing: an empty answer is no answer. */
	CHECK_EQ(btGpioIsFirmware("/dev/gpioc2"), -1);

	fault.popenFail = 1;
	CHECK_EQ(btGpioIsFirmware("/dev/gpioc1"), -1);
	faultReset();

	unlink(path);
	rmdir(dir);
	setenv("PATH", oldPath, 1);
}

int
main(void)
{

	testUnit();
	testDesc();
	testDecide();
	testReader();
	return (testDone("test_btgpio"));
}
