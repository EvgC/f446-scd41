/**
  ******************************************************************************
  * @file    scd41.c
  * @brief   Sensirion SCD41 CO2 sensor driver (I2C, periodic measurement)
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "scd41.h"
#include "i2c.h"

static void scd41_delay_ms(uint32_t delay_ms)
{
#if WAIT_SLEEP
    /* Light sleep: the core halts until the next SysTick (1 ms) interrupt. */
    uint32_t start_tick = HAL_GetTick();
    while ((HAL_GetTick() - start_tick) < delay_ms) {
        __WFI();
    }
#else
    HAL_Delay(delay_ms);
#endif
}

const char *scd41_status_name(scd41_status_t status)
{
    switch (status) {
    case SCD41_OK:          return "OK";
    case SCD41_ERR_BUS:     return "BUS";
    case SCD41_ERR_CRC:     return "CRC";
    case SCD41_ERR_INVALID: return "INVALID";
    case SCD41_ERR_NO_DATA: return "NODATA";
    default:                return "PARAM";
    }
}

uint8_t scd41_crc(const uint8_t *data, int length)
{
    uint8_t crc = 0xFF;
    for (int i = 0; i < length; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
    }
    return crc;
}

static scd41_status_t scd41_write_command(uint16_t command)
{
    uint8_t frame[2] = { (uint8_t)(command >> 8), (uint8_t)(command & 0xFF) };
    return (HAL_I2C_Master_Transmit(&hi2c1, SCD41_ADDR, frame, 2, 50) == HAL_OK)
           ? SCD41_OK : SCD41_ERR_BUS;
}

static scd41_status_t scd41_read_words(uint16_t *words, int n_words)
{
    uint8_t raw[9];
    if (words == NULL || n_words < 1 || n_words > 3) return SCD41_ERR_PARAM;
    if (HAL_I2C_Master_Receive(&hi2c1, SCD41_ADDR, raw, n_words * 3, 50) != HAL_OK)
        return SCD41_ERR_BUS;
    for (int i = 0; i < n_words; i++) {
        if (scd41_crc(&raw[i * 3], 2) != raw[i * 3 + 2]) return SCD41_ERR_CRC;
        words[i] = (uint16_t)((raw[i * 3] << 8) | raw[i * 3 + 1]);
    }
    return SCD41_OK;
}

scd41_status_t scd41_stop(void)
{
    scd41_status_t status = scd41_write_command(0x3F86);
    if (status == SCD41_OK) scd41_delay_ms(600);
    return status;
}

scd41_status_t scd41_start(void)
{
    return scd41_write_command(0x21B1);
}

scd41_status_t scd41_read_serial(uint16_t serial[3])
{
    scd41_status_t status = scd41_write_command(0x3682);
    if (status != SCD41_OK) return status;
    scd41_delay_ms(1);
    return scd41_read_words(serial, 3);
}

scd41_status_t scd41_data_ready(bool *ready)
{
    uint16_t status_word = 0;
    scd41_status_t status = scd41_write_command(0xE4B8);
    if (status != SCD41_OK) return status;
    scd41_delay_ms(1);
    status = scd41_read_words(&status_word, 1);
    if (status != SCD41_OK) return status;
    *ready = ((status_word & 0x07FF) != 0);
    return SCD41_OK;
}

void scd41_convert(const uint16_t words[3], scd41_sample_t *sample)
{
    sample->co2_ppm             = words[0];
    sample->temperature_centi_c = -4500L + (17500L * words[1]) / 65535L;
    sample->humidity_centi_pct  = (10000L * words[2]) / 65535L;
}

scd41_status_t scd41_read_measurement(scd41_sample_t *sample)
{
    uint16_t words[3];
    scd41_status_t status = scd41_write_command(0xEC05);
    if (status != SCD41_OK) return status;
    scd41_delay_ms(1);
    status = scd41_read_words(words, 3);
    if (status != SCD41_OK) return status;
    scd41_convert(words, sample);
    return (sample->co2_ppm == 0) ? SCD41_ERR_INVALID : SCD41_OK;
}

scd41_status_t scd41_poll(scd41_sample_t *sample, bool *has_sample)
{
    bool ready = false;
    *has_sample = false;

    scd41_status_t status = scd41_data_ready(&ready);
    if (status != SCD41_OK || !ready) return status;

    status = scd41_read_measurement(sample);
    if (status == SCD41_OK) *has_sample = true;
    return status;
}

scd41_status_t scd41_init(uint16_t serial[3])
{
    scd41_status_t status = scd41_stop();
    if (status != SCD41_OK) return status;

    status = scd41_read_serial(serial);
    if (status != SCD41_OK) return status;

    return scd41_start();
}
