/**
  ******************************************************************************
  * @file    radio.h
  * @brief   Si4463 radio on SPI3: first bring-up step, read the part number
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#ifndef RADIO_H
#define RADIO_H

/* Reset the radio, power it up and print the result of PART_INFO.
 * Blocking, about 20 ms, call once at start. */
void radio_probe(void);

#endif /* RADIO_H */
