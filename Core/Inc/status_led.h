/**
  ******************************************************************************
  * @file    status_led.h
  * @brief   Green LED (LD2) shows the sensor result. Non-blocking, no timers.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include <stdint.h>

/* The LED is off most of the time (about 1 % duty), so it costs almost no current.
 * Patterns (on/off times are in status_led.c):
 *   sample, CO2 below STATUS_LED_CO2_MID_PPM  : 1 short blink
 *   sample, CO2 from MID to below HIGH        : 2 short blinks
 *   sample, CO2 at or above STATUS_LED_CO2_HIGH_PPM : 3 short blinks
 *   sensor error                              : 1 long blink
 *   sensor recovering (re-initialised)        : 4 fast blinks */
#define STATUS_LED_CO2_MID_PPM   1000U
#define STATUS_LED_CO2_HIGH_PPM  2000U

void status_led_sample(uint16_t co2_ppm);
void status_led_error(void);
void status_led_recovering(void);

/* Call from the main loop on every pass. Never blocks. */
void status_led_service(void);

#endif /* STATUS_LED_H */
