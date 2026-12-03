/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Stub libgpio.  The device whose path ends in "gpioc1" is modelled as the
 * Pi 4 firmware expander (docs/hardware.md): pin_get returns the inverse of
 * the wire level, and configuring an output without a preset drives the
 * pin from a software copy that starts at 0 (low).  Every other device is
 * a plain SoC controller: configuring an output leaves the level alone.
 * Every call is logged (stubLog).
 */

#include <errno.h>
#include <stddef.h>
#include <string.h>

#include "gpiostub.h"
#include "inc/libgpio.h"
#include "stubrun.h"

#define MAX_HANDLES	8

struct gpioStub *gpioStub;
static char devices[MAX_HANDLES][32];

/* Allocate the shared state. */
void
gpioStubInit(void)
{

	gpioStub = stubShared(sizeof(*gpioStub));
}

/* Fresh board. */
void
gpioStubReset(void)
{

	memset(gpioStub, 0, sizeof(*gpioStub));
	memset(devices, 0, sizeof(devices));
}

/* Keep the pins, drop failure injection and call counters. */
void
gpioStubClearFail(void)
{

	memset(gpioStub, 0, offsetof(struct gpioStub, pins));
}

/* The model of (dev, pin), NULL if that pin was never used. */
struct gpioPinModel *
gpioStubPin(const char *dev, int pin)
{
	struct gpioPinModel *p;
	int i;

	for (i = 0; i < GPIOSTUB_PINS; i++) {
		p = &gpioStub->pins[i];
		if (strcmp(p->dev, dev) == 0 && p->pin == pin)
			return (p);
	}
	return (NULL);
}

/* True if dev is modelled as the expander. */
static int
isExpander(const char *dev)
{
	size_t n = strlen(dev);

	return (n >= 6 && strcmp(dev + n - 6, "gpioc1") == 0);
}

/* The model of (device of handle, pin), created on first use. */
static struct gpioPinModel *
pinOf(gpio_handle_t h, gpio_pin_t pin)
{
	struct gpioPinModel *p;
	int i;

	for (i = 0; i < GPIOSTUB_PINS; i++) {
		p = &gpioStub->pins[i];
		if (p->dev[0] == '\0') {
			strncpy(p->dev, devices[h], sizeof(p->dev) - 1);
			p->pin = (int)pin;
			return (p);
		}
		if (strcmp(p->dev, devices[h]) == 0 && p->pin == (int)pin)
			return (p);
	}
	return (NULL);
}

/* Log the wire level of an output pin. */
static void
logPhys(const struct gpioPinModel *p)
{

	stubLog("phys %s %d %d", p->dev, p->pin, p->phys);
}

gpio_handle_t
gpio_open_device(const char *path)
{
	int h;

	stubLog("open %s", path);
	if (++gpioStub->nOpen == gpioStub->failOpen) {
		errno = ENOENT;
		return (GPIO_INVALID_HANDLE);
	}
	for (h = 0; h < MAX_HANDLES; h++)
		if (devices[h][0] == '\0') {
			strncpy(devices[h], path, sizeof(devices[h]) - 1);
			return (h);
		}
	errno = EMFILE;
	return (GPIO_INVALID_HANDLE);
}

void
gpio_close(gpio_handle_t h)
{

	stubLog("close %s", devices[h]);
	devices[h][0] = '\0';
}

int
gpio_pin_config(gpio_handle_t h, gpio_config_t *cfg)
{
	struct gpioPinModel *p = pinOf(h, cfg->g_pin);

	stubLog("config %s %u", devices[h], cfg->g_pin);
	if (gpioStub->failConfig) {
		errno = EIO;
		return (-1);
	}
	cfg->g_flags = p->output ? GPIO_PIN_OUTPUT : GPIO_PIN_INPUT;
	return (0);
}

int
gpio_pin_set_flags(gpio_handle_t h, gpio_config_t *cfg)
{
	struct gpioPinModel *p = pinOf(h, cfg->g_pin);

	stubLog("flags %s %u 0x%x", devices[h], cfg->g_pin, cfg->g_flags);
	if (++gpioStub->nFlags == gpioStub->failFlags) {
		errno = EIO;
		return (-1);
	}
	if (cfg->g_flags & GPIO_PIN_INPUT) {
		p->output = 0;
		return (0);
	}
	if ((cfg->g_flags & GPIO_PIN_OUTPUT) == 0)
		return (0);
	p->output = 1;
	if (cfg->g_flags & GPIO_PIN_PRESET_HIGH)
		p->sw = p->phys = 1;
	else if (cfg->g_flags & GPIO_PIN_PRESET_LOW)
		p->sw = p->phys = 0;
	else if (isExpander(devices[h]))
		p->phys = p->sw;
	logPhys(p);
	return (0);
}

int
gpio_pin_set(gpio_handle_t h, gpio_pin_t pin, gpio_value_t v)
{
	struct gpioPinModel *p = pinOf(h, pin);

	stubLog("set %s %u %d", devices[h], pin, (int)v);
	if (++gpioStub->nSet == gpioStub->failSet) {
		errno = EIO;
		return (-1);
	}
	p->sw = (int)v;
	if (p->output) {
		p->phys = (int)v;
		logPhys(p);
	}
	return (0);
}

gpio_value_t
gpio_pin_get(gpio_handle_t h, gpio_pin_t pin)
{
	struct gpioPinModel *p = pinOf(h, pin);
	int level;

	stubLog("get %s %u", devices[h], pin);
	if (gpioStub->failGet) {
		errno = EIO;
		return (GPIO_VALUE_INVALID);
	}
	level = isExpander(devices[h]) ? !p->phys : p->phys;
	return (level ? GPIO_VALUE_HIGH : GPIO_VALUE_LOW);
}

int
gpio_pin_input(gpio_handle_t h, gpio_pin_t pin)
{
	struct gpioPinModel *p = pinOf(h, pin);

	stubLog("input %s %u", devices[h], pin);
	if (++gpioStub->nInput == gpioStub->failInput) {
		errno = EIO;
		return (-1);
	}
	p->output = 0;
	return (0);
}
