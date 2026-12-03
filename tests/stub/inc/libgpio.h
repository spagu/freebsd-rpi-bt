/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 The freebsd-rpi-bt authors
 *
 * Host stand-in for FreeBSD's <libgpio.h>: the types, constants and
 * prototypes rpibtpower.c uses, with the values of FreeBSD 15.1
 * (lib/libgpio/libgpio.h, sys/sys/gpio.h).  Implementation: gpiostub.c.
 */

#ifndef _LIBGPIO_H_
#define _LIBGPIO_H_

#include <stdint.h>

#define GPIOMAXNAME		64
#define GPIO_PIN_LOW		0x00
#define GPIO_PIN_HIGH		0x01
#define GPIO_PIN_INPUT		0x00000001
#define GPIO_PIN_OUTPUT		0x00000002
#define GPIO_PIN_PRESET_LOW	0x00000400
#define GPIO_PIN_PRESET_HIGH	0x00000800

#define	GPIO_INVALID_HANDLE -1
typedef int gpio_handle_t;
typedef uint32_t gpio_pin_t;

typedef struct {
	gpio_pin_t	g_pin;
	char 		g_name[GPIOMAXNAME];
	uint32_t	g_caps;
	uint32_t	g_flags;
} gpio_config_t;

typedef enum {
	GPIO_VALUE_INVALID 	= -1,
	GPIO_VALUE_LOW 		= GPIO_PIN_LOW,
	GPIO_VALUE_HIGH 	= GPIO_PIN_HIGH
} gpio_value_t;

gpio_handle_t	gpio_open_device(const char *);
void		gpio_close(gpio_handle_t);
int		gpio_pin_config(gpio_handle_t, gpio_config_t *);
int		gpio_pin_set_flags(gpio_handle_t, gpio_config_t *);
gpio_value_t	gpio_pin_get(gpio_handle_t, gpio_pin_t);
int		gpio_pin_set(gpio_handle_t, gpio_pin_t, gpio_value_t);
int		gpio_pin_input(gpio_handle_t, gpio_pin_t);

#endif /* _LIBGPIO_H_ */
