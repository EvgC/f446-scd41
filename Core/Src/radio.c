/**
  ******************************************************************************
  * @file    radio.c
  * @brief   Si4463 radio on SPI3: first bring-up step, read the part number
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "radio.h"

#include "main.h"
#include "spi.h"
#include "log.h"
#include <stdbool.h>
#include <stdio.h>

#define RADIO_CMD_PART_INFO      0x01U
#define RADIO_CMD_POWER_UP       0x02U
#define RADIO_CMD_READ_BUFFER    0x44U
#define RADIO_CTS_READY          0xFFU
#define RADIO_SPI_TIMEOUT_MS     10U
#define RADIO_CTS_TIMEOUT_MS     50U
#define RADIO_PART_INFO_LENGTH   8U
#define RADIO_EXPECTED_PART      0x4463U

static void radio_select(bool selected)
{
    HAL_GPIO_WritePin(Radio_CS_GPIO_Port, Radio_CS_Pin, selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

static bool radio_send(const uint8_t *command, uint16_t length)
{
    radio_select(true);
    HAL_StatusTypeDef status = HAL_SPI_Transmit(&hspi3, (uint8_t *)command, length, RADIO_SPI_TIMEOUT_MS);
    radio_select(false);
    return status == HAL_OK;
}

/* Wait until the chip is "clear to send", then read the answer in the same SPI frame */
static bool radio_read_response(uint8_t *response, uint16_t length)
{
    const uint8_t read_command = RADIO_CMD_READ_BUFFER;
    uint32_t start = HAL_GetTick();

    do {
        uint8_t clear_to_send = 0;

        radio_select(true);
        HAL_SPI_Transmit(&hspi3, (uint8_t *)&read_command, 1, RADIO_SPI_TIMEOUT_MS);
        HAL_SPI_Receive(&hspi3, &clear_to_send, 1, RADIO_SPI_TIMEOUT_MS);
        if (clear_to_send == RADIO_CTS_READY) {
            if (length > 0) {
                HAL_SPI_Receive(&hspi3, response, length, RADIO_SPI_TIMEOUT_MS);
            }
            radio_select(false);
            return true;
        }
        radio_select(false);
    } while ((HAL_GetTick() - start) < RADIO_CTS_TIMEOUT_MS);

    return false;
}

void radio_probe(void)
{
    /* boot the main application, crystal oscillator, 30 000 000 Hz = 0x01C9C380 */
    static const uint8_t power_up[] = {RADIO_CMD_POWER_UP, 0x01, 0x00, 0x01, 0xC9, 0xC3, 0x80};
    static const uint8_t part_info_command = RADIO_CMD_PART_INFO;
    uint8_t info[RADIO_PART_INFO_LENGTH] = {0};
    char line[64];

    radio_select(false);
    HAL_GPIO_WritePin(Radio_SDN_GPIO_Port, Radio_SDN_Pin, GPIO_PIN_SET);    /* off */
    HAL_Delay(2);
    HAL_GPIO_WritePin(Radio_SDN_GPIO_Port, Radio_SDN_Pin, GPIO_PIN_RESET);  /* on */
    HAL_Delay(10);                                                          /* power-on reset */

    if (!radio_send(power_up, sizeof(power_up)) || !radio_read_response(NULL, 0)) {
        log_text("radio: no answer to POWER_UP");
        return;
    }
    if (!radio_send(&part_info_command, 1) || !radio_read_response(info, sizeof(info))) {
        log_text("radio: no answer to PART_INFO");
        return;
    }

    unsigned part = ((unsigned)info[1] << 8) | info[2];

    snprintf(line, sizeof(line), "radio: part=%04X rev=%02X %s", part, info[0],
             (part == RADIO_EXPECTED_PART) ? "OK" : "unexpected");
    log_text(line);
}
