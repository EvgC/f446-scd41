/**
  ******************************************************************************
  * @file    status_led.c
  * @brief   Green LED (LD2) shows the sensor result. Non-blocking, no timers.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "status_led.h"
#include "main.h"

/* A pattern is a list of times in ms: on, off, on, off, ... ending with 0.
 * The LED is off after the last entry. */
static const uint16_t pattern_low[]        = {50, 0};
static const uint16_t pattern_mid[]        = {50, 150, 50, 0};
static const uint16_t pattern_high[]       = {50, 150, 50, 150, 50, 0};
static const uint16_t pattern_error[]      = {600, 0};
static const uint16_t pattern_recovering[] = {80, 80, 80, 80, 80, 80, 80, 0};

static const uint16_t *current_pattern;
static uint32_t        pattern_index;
static uint32_t        next_change_tick;

static void led_write(int on)
{
    HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void start_pattern(const uint16_t *pattern)
{
    current_pattern = pattern;
    pattern_index = 0;
    led_write(1);
    next_change_tick = HAL_GetTick() + pattern[0];
}

void status_led_sample(uint16_t co2_ppm)
{
    if (co2_ppm >= STATUS_LED_CO2_HIGH_PPM)     start_pattern(pattern_high);
    else if (co2_ppm >= STATUS_LED_CO2_MID_PPM) start_pattern(pattern_mid);
    else                                        start_pattern(pattern_low);
}

void status_led_error(void)      { start_pattern(pattern_error); }
void status_led_recovering(void) { start_pattern(pattern_recovering); }

void status_led_service(void)
{
    if (current_pattern == 0) return;
    if ((int32_t)(HAL_GetTick() - next_change_tick) < 0) return;

    pattern_index++;
    uint16_t duration = current_pattern[pattern_index];
    if (duration == 0) {
        led_write(0);
        current_pattern = 0;
        return;
    }
    led_write((pattern_index % 2) == 0);      /* even entries are "on" */
    next_change_tick += duration;
}
