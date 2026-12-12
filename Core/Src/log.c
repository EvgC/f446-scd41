/**
  ******************************************************************************
  * @file    log.c
  * @brief   UART log output (compiled only when LOG_ENABLE is 1)
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "log.h"

#if LOG_ENABLE

#include "main.h"
#include "usart.h"
#include "version.h"
#include <stdio.h>
#include <stdlib.h>

/* Error streak state: keeps the log short while the sensor is stuck */
static uint32_t error_streak_count;   /* errors since the last good event */
static uint32_t recover_attempts;     /* restart attempts since the last good event */

static void log_streak_end(void)
{
    if (recover_attempts > 0) {
        printf("recovered after %lu restart attempts\r\n", (unsigned long)recover_attempts);
    }
    error_streak_count = 0;
    recover_attempts = 0;
}

/* printf() goes to USART2 */
int _write(int fd, char *ptr, int len)
{
    (void)fd;
    HAL_UART_Transmit(&huart2, (uint8_t *)ptr, (uint16_t)len, 100);
    return len;
}

void log_version(void)
{
    printf("fw %s  built %s %s\r\n", FW_VERSION, __DATE__, __TIME__);
}

void log_reset_cause(void)
{
    uint32_t reset_flags = RCC->CSR;

    __HAL_RCC_CLEAR_RESET_FLAGS();
    printf("reset: %s%s%s%s%s%s\r\n",
           (reset_flags & RCC_CSR_PORRSTF)  ? "POR "  : "",
           (reset_flags & RCC_CSR_BORRSTF)  ? "BOR "  : "",
           (reset_flags & RCC_CSR_PINRSTF)  ? "PIN "  : "",
           (reset_flags & RCC_CSR_SFTRSTF)  ? "SOFT " : "",
           (reset_flags & RCC_CSR_IWDGRSTF) ? "IWDG " : "",
           (reset_flags & RCC_CSR_WWDGRSTF) ? "WWDG " : "");
}

void log_init_result(const uint16_t serial[3])
{
    log_streak_end();
    printf("init: OK  serial=%04X%04X%04X  fw=%s\r\n", serial[0], serial[1], serial[2], FW_VERSION);
}

static void print_sample_line(const scd41_sample_t *sample)
{
    const char *sign = (sample->temperature_centi_c < 0) ? "-" : "";
    long temperature_abs = labs(sample->temperature_centi_c);

    printf("CO2=%u ppm  T=%s%ld.%02ld C  RH=%ld.%02ld %%",
           sample->co2_ppm, sign, temperature_abs / 100, temperature_abs % 100,
           sample->humidity_centi_pct / 100, sample->humidity_centi_pct % 100);
}

void log_sample(const scd41_sample_t *sample, uint32_t waited_polls)
{
    log_streak_end();
    print_sample_line(sample);
    printf("  waited=%lu\r\n", (unsigned long)waited_polls);
}

void log_warmup(const scd41_sample_t *sample, uint32_t waited_polls, uint32_t left)
{
    log_streak_end();
    print_sample_line(sample);
    printf("  waited=%lu  warmup %lu\r\n", (unsigned long)waited_polls, (unsigned long)left);
}

void log_error(const scd41_result_t *result)
{
    /* Only the first error of a streak: the rest is counted, not printed */
    if (error_streak_count++ == 0) {
        printf("error %s  i2c_err=0x%lX\r\n", scd41_status_name(result->status),
               (unsigned long)result->i2c_error);
    }
}

void log_recovering(const scd41_result_t *result)
{
    recover_attempts++;
    if ((recover_attempts % LOG_STUCK_EVERY) == 0) {
        printf("stuck: %lu restart attempts  (%s, i2c_err=0x%lX)\r\n",
               (unsigned long)recover_attempts, scd41_status_name(result->status),
               (unsigned long)result->i2c_error);
    }
}

void log_text(const char *text)
{
    printf("%s\r\n", text);
}

#endif /* LOG_ENABLE */
