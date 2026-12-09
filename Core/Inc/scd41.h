/**
  ******************************************************************************
  * @file    scd41.h
  * @brief   Sensirion SCD41 CO2 sensor driver, public interface
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef SCD41_H
#define SCD41_H

#include <stdint.h>
#include <stdbool.h>

#define SCD41_ADDR  (0x62 << 1)

/* Waiting mode, used by the driver and by main.c.
 * 1 = light sleep (__WFI until the next SysTick), 0 = polling (HAL_Delay). */
#define WAIT_SLEEP  1  // 0

typedef enum {
    SCD41_OK          =  0,
    SCD41_ERR_BUS     = -1,
    SCD41_ERR_CRC     = -2,
    SCD41_ERR_PARAM   = -3,
    SCD41_ERR_INVALID = -4,
    SCD41_ERR_NO_DATA = -5    /* periodic mode never became ready */
} scd41_status_t;

typedef struct {
    uint16_t co2_ppm;
    long     temperature_centi_c;
    long     humidity_centi_pct;
} scd41_sample_t;

const char    *scd41_status_name(scd41_status_t status);
uint8_t        scd41_crc(const uint8_t *data, int length);
scd41_status_t scd41_stop(void);
scd41_status_t scd41_start(void);
scd41_status_t scd41_read_serial(uint16_t serial[3]);
scd41_status_t scd41_data_ready(bool *ready);
void           scd41_convert(const uint16_t words[3], scd41_sample_t *sample);
scd41_status_t scd41_read_measurement(scd41_sample_t *sample);
scd41_status_t scd41_poll(scd41_sample_t *sample, bool *has_sample);
scd41_status_t scd41_init(uint16_t serial[3]);

#endif /* SCD41_H */
