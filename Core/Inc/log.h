/**
  ******************************************************************************
  * @file    log.h
  * @brief   Optional UART log. One switch turns all output on or off.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef LOG_H
#define LOG_H

#include <stdint.h>
#include "scd41_async.h"

/* 1 = print to the ST-LINK virtual COM port (USART2, 115200 8N1)
 * 0 = no output, log.c is not compiled, USART2 is de-initialised at start (real use, low power) */
#define LOG_ENABLE  1

/* While the sensor is stuck, print one summary line per this many restart attempts */
#define LOG_STUCK_EVERY  10

#if LOG_ENABLE
void log_version(void);                          /* firmware version and build time */
void log_reset_cause(void);                      /* why did the MCU (re)start */
void log_init_result(const uint16_t serial[3]);
void log_sample(const scd41_sample_t *sample, uint32_t waited_polls);
void log_warmup(const scd41_sample_t *sample, uint32_t waited_polls, uint32_t left); /* like log_sample, ends with "warmup <samples left>" */
void log_error(const scd41_result_t *result);     /* only the first error of a streak */
void log_recovering(const scd41_result_t *result); /* one summary line per LOG_STUCK_EVERY attempts */
void log_text(const char *text);                 /* one line, "\r\n" added */
void log_flush(void);                            /* wait until the buffer is sent (before a reset) */
int log_busy(void);                              /* 1 = still sending */
#else
#define log_version()                ((void)0)
#define log_reset_cause()            ((void)0)
#define log_init_result(serial)      ((void)(serial))
#define log_sample(sample, waited)   ((void)(sample), (void)(waited))
#define log_warmup(sample, waited, left) ((void)(sample), (void)(waited), (void)(left))
#define log_error(result)            ((void)(result))
#define log_recovering(result)       ((void)(result))
#define log_text(text)               ((void)(text))
#define log_flush()                  ((void)0)
#define log_busy()                   0
#endif

#endif /* LOG_H */
