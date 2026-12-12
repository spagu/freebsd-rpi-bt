/*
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
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * rpibtpower: switch the power line of the on-board Bluetooth radio.
 *
 *   rpibtpower -f /dev/gpiocN -p pin [-H] [-I]
 *       [-R rtsDev -r rtsPin | -t rtsTty] [-L] on | off | cycle | status
 *
 * The line is active high (high = radio on), docs/hardware.md section 3.
 * Zero 2 W: -f /dev/gpioc0 -p 42.  Pi 4: the line is pin 0 of the firmware
 * expander (-f /dev/gpioc1 -p 0 -H): the expander drives a pin low
 * unless it is configured with a high preset, and its read-back is the
 * inverse of the level written.  status recognises that controller by its
 * description and inverts the read itself; -I forces the inversion.
 *
 * Off is always the power line as an output driven low.  On the Pi 4 the
 * radio powers up while that pin is an input, so no command leaves it one,
 * and status warns (exit 1) when it finds it one: the radio's state is
 * then undefined (docs/hardware.md section 3.2).
 *
 * -r names a SoC pin that is held as an output, low, while the radio is
 * powered.  It asserts the radio's CTS when the UART driver does not
 * drive RTS (docs/chip.md, power-up step 2).  The pin may live on another
 * controller than the power line (on the Pi 4 the power line is on the
 * expander, the RTS pin on the SoC): -R names that controller, default
 * /dev/gpioc0.
 *
 * -t drives RTS through the modem control lines of the radio's own tty
 * instead of a GPIO pin, for a board whose UART block owns the RTS pad
 * (the Pi 5, docs/pi5.md): asserted, cleared and held by the same rules
 * as the pin, the tty kept open until the command ends; with -L the
 * command also waits RTS_TTY_HOLD_MS after asserting, since closing the
 * tty drops RTS.  -r and -t are alternatives.
 *
 * -L asserts RTS late: the pin is driven high while the power line rises
 * and through the settle wait, then low.  The Pi 4's radio (CYW43455)
 * powered up with its CTS already asserted answers HCI_Reset and vendor
 * commands only; the Zero 2 W's radio needs CTS asserted from power-up
 * (docs/hardware.md section 3.2, docs/testing.md section 2m).
 */

#include <sys/types.h>

#include <err.h>
#include <fcntl.h>
#include <libgpio.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sysexits.h>
#include <unistd.h>

#include "btgpio.h"
#include "btwait.h"

/* Wait, from docs/chip.md "Power low, then high"; the settle wait is -w (btwait.h). */
#define	POWER_LOW_MS		100	/* radio held in reset at least this long */

#define	DEFAULT_RTS_DEVICE	"/dev/gpioc0"

/*
 * With -t the tty closes when this command ends, and the close drops RTS.
 * The Pi 5's radio (CYW43455) needs RTS asserted for a while after it
 * powers up before it tolerates losing it: 0 ms fails, 300 ms passes
 * (docs/pi5.md), so -L with -t holds the tty open this long.
 */
#define	RTS_TTY_HOLD_MS		500

/* What the command line asked for. */
struct options {
	const char	*device;	/* controller of the power line */
	const char	*rtsDevice;	/* controller of the RTS pin */
	long		pin;		/* power line pin on `device` */
	long		rtsPin;		/* -1 = no RTS pin */
	int		lateRts;	/* -L: RTS high through power-up, then low */
	int		preset;		/* -H: configure with a preset level */
	int		invertRead;	/* -I: invert the read-back always */
	unsigned	settleMs;	/* -w: wait after the line goes high */
	const char	*rtsTty;	/* -t: RTS through this tty, or NULL */
};

/* Print the usage line and exit. */
static void
usage(void)
{

	fprintf(stderr, "usage: rpibtpower -f /dev/gpiocN -p pin [-H] [-I] "
	    "[-R rtsDevice -r rtsPin | -t rtsTty] [-L] [-w ms] "
	    "on|off|cycle|status\n");
	exit(EX_USAGE);
}

/* Parse a pin number: a decimal 0..4095; exits with a usage error otherwise. */
static long
parsePin(const char *text, const char *what)
{
	char *end;
	long value;

	value = strtol(text, &end, 10);
	if (*text == '\0' || *end != '\0' || value < 0 || value > 4095)
		errx(EX_USAGE, "%s: not a pin number: %s", what, text);
	return (value);
}

/* Sleep for the given number of milliseconds. */
static void
sleepMs(unsigned ms)
{

	usleep(ms * 1000u);
}

/* Open a GPIO controller device or exit naming it. */
static gpio_handle_t
openController(const char *path)
{
	gpio_handle_t handle;

	handle = gpio_open_device(path);
	if (handle == GPIO_INVALID_HANDLE)
		err(EX_OSERR, "stage open: %s", path);
	return (handle);
}

/*
 * Make a pin an output at the given level.  With preset the level is
 * written together with the direction (needed on the Pi 4 expander, whose
 * output otherwise starts from a software copy that is low).
 */
static int
driveLevel(gpio_handle_t handle, gpio_pin_t pin, int high, int preset)
{
	gpio_config_t cfg;

	memset(&cfg, 0, sizeof(cfg));
	cfg.g_pin = pin;
	cfg.g_flags = GPIO_PIN_OUTPUT;
	if (preset)
		cfg.g_flags |= high ? GPIO_PIN_PRESET_HIGH : GPIO_PIN_PRESET_LOW;
	if (gpio_pin_set_flags(handle, &cfg) < 0)
		return (-1);
	return (gpio_pin_set(handle, pin, high ? GPIO_VALUE_HIGH :
	    GPIO_VALUE_LOW));
}

/* What setRts() does with the RTS pin. */
enum rtsState {
	rtsAsserted,	/* output, low: the radio may send */
	rtsHeld,	/* output, high: the radio holds its data */
	rtsReleased	/* input */
};

/*
 * Put the tty's RTS line in a state: asserted sets it, held clears it,
 * released leaves it.  The first call opens the tty without waiting for
 * carrier; it stays open until the command ends.
 */
static void
setRtsTty(const struct options *o, enum rtsState state)
{
	static int fd = -1;
	int bits = TIOCM_RTS;

	if (state == rtsReleased)
		return;
	if (fd < 0)
		fd = open(o->rtsTty, O_RDWR | O_NONBLOCK | O_NOCTTY);
	if (fd < 0)
		err(EX_IOERR, "stage rts line: open %s", o->rtsTty);
	if (ioctl(fd, state == rtsHeld ? TIOCMBIC : TIOCMBIS, &bits) < 0)
		err(EX_IOERR, "stage rts line on %s", o->rtsTty);
}

/* Put the RTS pin or line in a state; no-op without -r or -t. */
static void
setRts(const struct options *o, enum rtsState state)
{
	gpio_handle_t handle;
	int rc;

	if (o->rtsTty != NULL) {
		setRtsTty(o, state);
		return;
	}
	if (o->rtsPin < 0)
		return;
	handle = openController(o->rtsDevice);
	if (state == rtsReleased)
		rc = gpio_pin_input(handle, (gpio_pin_t)o->rtsPin);
	else
		rc = driveLevel(handle, (gpio_pin_t)o->rtsPin,
		    state == rtsHeld, 0);
	if (rc < 0)
		err(EX_IOERR, "stage rts pin %ld on %s", o->rtsPin,
		    o->rtsDevice);
	gpio_close(handle);
}

/* Drive the power line to a level or exit naming the stage. */
static void
setPower(const struct options *o, gpio_handle_t handle, int high)
{

	if (driveLevel(handle, (gpio_pin_t)o->pin, high, o->preset) < 0)
		err(EX_IOERR, "stage power %s: pin %ld on %s",
		    high ? "high" : "low", o->pin, o->device);
}

/*
 * Power the radio: RTS low first, then the line high, then wait.  With -L
 * RTS is high until after the wait.
 */
static void
powerOn(const struct options *o, gpio_handle_t handle)
{

	setRts(o, o->lateRts ? rtsHeld : rtsAsserted);
	setPower(o, handle, 1);
	sleepMs(o->settleMs);
	if (o->lateRts) {
		setRts(o, rtsAsserted);
		if (o->rtsTty != NULL)
			sleepMs(RTS_TTY_HOLD_MS);
	}
}

/* Power the radio off: line low, then release the RTS pin. */
static void
powerOff(const struct options *o, gpio_handle_t handle)
{

	setPower(o, handle, 0);
	setRts(o, rtsReleased);
}

/* Reset the radio: low for POWER_LOW_MS, high, wait the settle time. */
static void
powerCycle(const struct options *o, gpio_handle_t handle)
{

	setPower(o, handle, 0);
	sleepMs(POWER_LOW_MS);
	powerOn(o, handle);
}

/*
 * Print the level of the power line, 0 or 1.  The read-back is inverted
 * with -I, and without it when the controller is the firmware expander
 * (btGpioIsFirmware).  Returns 0 when
 * the pin is an output, 1 with a warning when it is not: the radio's state
 * is then undefined (an input lets the Pi 4 radio power up).
 */
static int
powerStatus(const struct options *o, gpio_handle_t handle)
{
	gpio_config_t cfg;
	gpio_value_t value;

	memset(&cfg, 0, sizeof(cfg));
	cfg.g_pin = (gpio_pin_t)o->pin;
	if (gpio_pin_config(handle, &cfg) < 0)
		err(EX_IOERR, "stage status: pin %ld on %s", o->pin,
		    o->device);
	value = gpio_pin_get(handle, (gpio_pin_t)o->pin);
	if (value == GPIO_VALUE_INVALID)
		err(EX_IOERR, "stage status: pin %ld on %s", o->pin,
		    o->device);
	if (btGpioInvertRead(o->invertRead, btGpioIsFirmware(o->device)))
		value = (value == GPIO_VALUE_HIGH) ? GPIO_VALUE_LOW :
		    GPIO_VALUE_HIGH;
	printf("%d\n", value == GPIO_VALUE_HIGH ? 1 : 0);
	if ((cfg.g_flags & GPIO_PIN_OUTPUT) != 0)
		return (0);
	fflush(stdout);
	warnx("pin %ld on %s is not an output: radio state undefined; "
	    "\"off\" drives it low", o->pin, o->device);
	return (1);
}

int
main(int argc, char **argv)
{
	struct options o = { NULL, DEFAULT_RTS_DEVICE, -1, -1, 0, 0, 0,
	    BT_WAIT_POWER_MS, NULL };
	gpio_handle_t handle;
	const char *cmd;
	int ch, rc;

	while ((ch = getopt(argc, argv, "f:p:HILR:r:t:w:")) != -1) {
		switch (ch) {
		case 'f':
			o.device = optarg;
			break;
		case 'p':
			o.pin = parsePin(optarg, "-p");
			break;
		case 'H':
			o.preset = 1;
			break;
		case 'I':
			o.invertRead = 1;
			break;
		case 'L':
			o.lateRts = 1;
			break;
		case 'R':
			o.rtsDevice = optarg;
			break;
		case 'r':
			o.rtsPin = parsePin(optarg, "-r");
			break;
		case 't':
			o.rtsTty = optarg;
			break;
		case 'w':
			if (btParseWaitMs(optarg, &o.settleMs) != 0)
				errx(EX_USAGE, "bad wait '%s': 0 to %u ms",
				    optarg, (unsigned)BT_WAIT_MAX_MS);
			break;
		default:
			usage();
		}
	}
	argc -= optind;
	argv += optind;
	if (o.device == NULL || o.pin < 0 || argc != 1 ||
	    (o.lateRts && o.rtsPin < 0 && o.rtsTty == NULL) ||
	    (o.rtsPin >= 0 && o.rtsTty != NULL))
		usage();
	cmd = argv[0];

	rc = 0;
	handle = openController(o.device);
	if (strcmp(cmd, "on") == 0)
		powerOn(&o, handle);
	else if (strcmp(cmd, "off") == 0)
		powerOff(&o, handle);
	else if (strcmp(cmd, "cycle") == 0)
		powerCycle(&o, handle);
	else if (strcmp(cmd, "status") == 0)
		rc = powerStatus(&o, handle);
	else {
		gpio_close(handle);
		usage();
	}
	gpio_close(handle);
	return (rc);
}
