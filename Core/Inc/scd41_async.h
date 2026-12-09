/**
  ******************************************************************************
  * @file    scd41_async.h
  * @brief   Non-blocking SCD41 driver: I2C interrupts + TIM6 one-shot delays
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef SCD41_ASYNC_H
#define SCD41_ASYNC_H

#include "scd41.h"

/* Time between two measurements as seen by the driver (periodic mode: 5 s).
 * Other code (for example the warm-up length in main.c) is derived from it. */
#define MEASUREMENT_PERIOD_MS   5000

typedef enum {
    SCD41_EVENT_NONE = 0,    /* nothing to report, the driver is working or idle */
    SCD41_EVENT_READY,       /* init sequence finished, serial[] is valid */
    SCD41_EVENT_SAMPLE,      /* new measurement in sample, waited_polls is valid */
    SCD41_EVENT_ERROR,       /* a transaction failed, status, i2c_error, error_count */
    SCD41_EVENT_RECOVERING   /* too many errors in a row, the sensor is re-initialised */
} scd41_event_t;

typedef struct {
    scd41_event_t  event;
    scd41_status_t status;
    scd41_sample_t sample;
    uint16_t       serial[3];
    uint32_t       waited_polls;
    uint32_t       error_count;
    uint32_t       i2c_error;      /* HAL_I2C_GetError() taken before the bus reset */
} scd41_result_t;

/* Restart the whole sequence: stop, read serial, start periodic mode. */
void scd41_async_start(void);

/* Call from the main loop. Never blocks: it issues the next I2C transaction,
 * checks the result of the finished one and reports at most one event. */
void scd41_async_service(scd41_result_t *result);

#endif /* SCD41_ASYNC_H */
