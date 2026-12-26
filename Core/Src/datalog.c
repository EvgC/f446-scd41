/**
  ******************************************************************************
  * @file    datalog.c
  * @brief   value log in the internal flash, read out over the log UART
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "datalog.h"

#include "log.h"
#include "main.h"
#include "usart.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Flash sectors 6 and 7 are used in turn, the linker script must not use them.
 * When one sector is full the other (older) one is erased: 8192..16384 records are kept. */
#ifndef DATALOG_BASE
#define DATALOG_BASE           0x08040000UL
#endif
#define DATALOG_SECTOR_SIZE    0x20000UL
#define DATALOG_SECTORS        2U
#define DATALOG_FIRST_SECTOR   FLASH_SECTOR_6

typedef struct {
    uint32_t seq;
    uint32_t time;
    uint32_t value;
    uint32_t check;   /* a record torn by a power loss fails this */
} datalog_record_t;

#define RECORDS_PER_SECTOR     (DATALOG_SECTOR_SIZE / sizeof(datalog_record_t))
#define COMMAND_LENGTH         32U

static uint32_t active_sector;   /* 0 or 1 */
static uint32_t next_slot;       /* first free slot of the active sector */
static uint32_t next_seq;

static uint32_t seconds;
static uint32_t last_second_tick;
static uint32_t unix_offset;     /* 0 = clock not set */

static uint8_t rx_byte;
static char command[COMMAND_LENGTH];
static uint32_t command_length;
static volatile bool command_ready;

static bool dumping;
static uint32_t dump_index;      /* 0 .. DATALOG_SECTORS * RECORDS_PER_SECTOR */

static const datalog_record_t *record_at(uint32_t sector, uint32_t slot)
{
    return (const datalog_record_t *)(uintptr_t)(DATALOG_BASE + sector * DATALOG_SECTOR_SIZE) + slot;
}

static uint32_t record_check(const datalog_record_t *record)
{
    return ~(record->seq ^ record->time ^ record->value);
}

static bool record_empty(const datalog_record_t *record)
{
    return (record->seq & record->time & record->value & record->check) == 0xFFFFFFFFUL;
}

static bool erase_sector(uint32_t sector)
{
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t failed_sector = 0;

    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = DATALOG_FIRST_SECTOR + sector;
    erase.NbSectors = 1;
    erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;

    HAL_FLASH_Unlock();
    HAL_StatusTypeDef status = HAL_FLASHEx_Erase(&erase, &failed_sector);
    HAL_FLASH_Lock();
    return status == HAL_OK;
}

void datalog_init(void)
{
    uint32_t newest_seq = 0;

    active_sector = 0;
    next_slot = 0;
    for (uint32_t sector = 0; sector < DATALOG_SECTORS; sector++) {
        uint32_t used = 0;
        bool newest_here = false;

        for (uint32_t slot = 0; slot < RECORDS_PER_SECTOR; slot++) {
            const datalog_record_t *record = record_at(sector, slot);

            if (record_empty(record)) {
                continue;
            }
            used = slot + 1U;
            if (record->check == record_check(record) && record->seq >= newest_seq) {
                newest_seq = record->seq + 1U;
                newest_here = true;
            }
        }
        if (newest_here) {
            active_sector = sector;
            next_slot = used;
        } else if (sector == active_sector) {
            next_slot = used;
        }
    }
    next_seq = newest_seq;
    last_second_tick = HAL_GetTick();
}

uint32_t datalog_seconds(void)
{
    return seconds;
}

bool datalog_store(uint32_t value)
{
    if (next_slot >= RECORDS_PER_SECTOR) {
        uint32_t other = active_sector ^ 1U;

        if (!erase_sector(other)) {      /* takes 1..2 s, the core stalls */
            return false;
        }
        active_sector = other;
        next_slot = 0;
        if (dumping) {                   /* the order of the sectors changed */
            dumping = false;
            log_text("dump: aborted, repeat");
        }
    }

    datalog_record_t record;
    record.seq = next_seq;
    record.time = (unix_offset != 0U) ? unix_offset + seconds : 0U;
    record.value = value;
    record.check = record_check(&record);

    uint32_t address = (uint32_t)(uintptr_t)record_at(active_sector, next_slot);
    const uint32_t words[4] = {record.seq, record.time, record.value, record.check};
    bool ok = true;

    HAL_FLASH_Unlock();
    for (uint32_t i = 0; i < 4U && ok; i++) {
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address + 4U * i, words[i]) == HAL_OK;
    }
    HAL_FLASH_Lock();

    next_slot++;                         /* a failed slot is not reused */
    if (ok) {
        next_seq++;
    }
    return ok;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART2) {
        return;
    }
    if (!command_ready) {
        if (rx_byte == '\r' || rx_byte == '\n') {
            if (command_length > 0U) {
                command[command_length] = '\0';
                command_ready = true;
            }
        } else if (command_length < COMMAND_LENGTH - 1U) {
            command[command_length++] = (char)rx_byte;
        }
    }
    HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
}

__weak bool datalog_user_command(const char *text)
{
    (void)text;
    return false;
}

static void run_command(void)
{
    if (strcmp(command, "dump") == 0) {
        dumping = true;
        dump_index = 0;
        log_text("dump: begin");
    } else if (strncmp(command, "time ", 5) == 0) {
        uint32_t unix_time = strtoul(command + 5, NULL, 10);

        if (unix_time > seconds) {
            unix_offset = unix_time - seconds;
            log_text("time: set");
        }
    } else if (strcmp(command, "erase") == 0) {
        if (erase_sector(0) && erase_sector(1)) {
            active_sector = 0;
            next_slot = 0;
            next_seq = 0;
            dumping = false;
            log_text("erase: done");
        } else {
            log_text("erase: flash error");
        }
    } else if (!datalog_user_command(command)) {
        log_text("commands: dump, time <unix>, erase");
    }
}

/* one record per call, and only when the UART is free: nothing blocks and no line is lost */
static void dump_step(void)
{
    char line[48];

    if (log_busy()) {
        return;
    }
    while (dump_index < DATALOG_SECTORS * RECORDS_PER_SECTOR) {
        uint32_t sector = (active_sector + 1U + dump_index / RECORDS_PER_SECTOR) % DATALOG_SECTORS; /* older first */
        const datalog_record_t *record = record_at(sector, dump_index % RECORDS_PER_SECTOR);

        dump_index++;
        if (!record_empty(record) && record->check == record_check(record)) {
            snprintf(line, sizeof(line), "data,%lu,%lu,%lu",
                     (unsigned long)record->seq, (unsigned long)record->time, (unsigned long)record->value);
            log_text(line);
            return;
        }
    }
    dumping = false;
    log_text("dump: end");
}

void datalog_service(void)
{
    while (HAL_GetTick() - last_second_tick >= 1000U) {
        last_second_tick += 1000U;
        seconds++;
    }

    /* (re)start the reception, also after an UART error stopped it; no-op while running */
    if (LOG_ENABLE) {
        HAL_UART_Receive_IT(&huart2, &rx_byte, 1);
    }

    if (command_ready) {
        run_command();
        command_length = 0;
        command_ready = false;
    }
    if (dumping) {
        dump_step();
    }
}
