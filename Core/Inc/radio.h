/**
  ******************************************************************************
  * @file    radio.h
  * @brief   Si4463 radio on SPI3: fixed-length packet receiver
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

#include <stdint.h>

#define RADIO_PACKET_MAX  64U            /* size of the RX FIFO */

typedef struct {
    uint32_t sync_word;                  /* as sent on air, first bit is the MSB */
    uint8_t length;                      /* bytes after the sync word, up to RADIO_PACKET_MAX */
    void (*handler)(const uint8_t *payload);
} radio_format_t;

/* Weak, returns NULL: define it in a local file to switch the receiver on. */
const radio_format_t *radio_format(void);

/* Reset the radio, load the settings and start to listen. Blocking, call once at start. */
void radio_start(void);

/* Call from the main loop: reads and prints a received packet. */
void radio_service(void);

#endif /* RADIO_H */
