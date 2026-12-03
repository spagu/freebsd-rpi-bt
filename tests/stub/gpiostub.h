/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Test-facing side of the libgpio stub: failure injection and the model of
 * the pins.  The state lives in shared memory so that it carries over from
 * one child run to the next (an "on" followed by a "status").
 */

#ifndef GPIOSTUB_H
#define GPIOSTUB_H

#define GPIOSTUB_PINS	8

/* One modelled pin; physical level = what is on the wire. */
struct gpioPinModel {
	char	dev[32];
	int	pin;
	int	output;		/* configured as output */
	int	sw;		/* software copy of the level (expander) */
	int	phys;		/* level on the wire */
};

/* Model state and failure injection (the Nth call of a kind fails). */
struct gpioStub {
	int	failOpen, failFlags, failSet, failInput;	/* 1-based, 0 = never */
	int	failGet;					/* 1 = invalid read */
	int	failConfig;					/* 1 = config read fails */
	int	nOpen, nFlags, nSet, nInput;
	struct gpioPinModel pins[GPIOSTUB_PINS];
};

extern struct gpioStub *gpioStub;

/* Allocate the shared state (after stubInit). */
void gpioStubInit(void);
/* Back to a fresh board: nothing configured, no failures. */
void gpioStubReset(void);
/* Keep the pins, drop failure injection and call counters. */
void gpioStubClearFail(void);
/* The model of (dev, pin), NULL if that pin was never used. */
struct gpioPinModel *gpioStubPin(const char *dev, int pin);

#endif /* GPIOSTUB_H */
