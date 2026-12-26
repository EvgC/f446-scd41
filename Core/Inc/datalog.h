/**
  ******************************************************************************
  * @file    datalog.h
  * @brief   value log in the internal flash, read out over the log UART
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef DATALOG_H
#define DATALOG_H

#include <stdbool.h>
#include <stdint.h>

/* UART commands (115200 8N1), each ends with Enter:
 *   dump          print all records as "data,<seq>,<unix time>,<value>"
 *   time <unix>   set the clock (lost on reset, records then get time 0)
 *   erase         delete all records
 * other commands go to datalog_user_command()
 */
void datalog_init(void);
void datalog_service(void);              /* call from the main loop */
bool datalog_store(uint32_t value);      /* append one record, false = flash error */
uint32_t datalog_seconds(void);          /* seconds since reset */
bool datalog_user_command(const char *command);  /* weak, false = unknown command */

#endif /* DATALOG_H */
