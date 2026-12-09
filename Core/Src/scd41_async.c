/**
  ******************************************************************************
  * @file    scd41_async.c
  * @brief   Non-blocking SCD41 driver (I2C interrupts, TIM6 one-shot delays)
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 Evgeny Chasovnikov.
  * SPDX-License-Identifier: MIT
  *
  ******************************************************************************
  */
#include "scd41_async.h"
#include "i2c.h"
#include "tim.h"

#define IO_TIMEOUT_MS           50
#define POLL_PERIOD_MS          200
#define INIT_RETRY_MS           500      /* pause before an init step is repeated after an error */
#define MEASUREMENT_PERIOD_MS   5000
#define MAX_CONSECUTIVE_ERRORS  5
#define NO_DATA_POLL_LIMIT      50       /* 50 x 200 ms = 10 s without data */
#define TIMER_TICK_HZ           10000U   /* TIM6 counts in 0.1 ms steps */

#define CMD_STOP            0x3F86
#define CMD_START           0x21B1
#define CMD_REINIT          0x3646
#define CMD_READ_SERIAL     0x3682
#define CMD_DATA_READY      0xE4B8
#define CMD_READ_MEASURE    0xEC05

#define EXEC_STOP_MS        600
#define EXEC_REINIT_MS      40       /* datasheet: 30 ms */
#define EXEC_SHORT_MS       2        /* datasheet: 1 ms, one tick of margin */

/* ---- Transaction layer: one write, optional delay, optional read -------- */

typedef enum {
    TXN_IDLE,
    TXN_TX,       /* HAL_I2C_Master_Transmit_IT in flight */
    TXN_WAIT,     /* sensor executes the command, TIM6 runs */
    TXN_RX,       /* HAL_I2C_Master_Receive_IT in flight */
    TXN_DONE,
    TXN_FAILED
} txn_state_t;

static volatile txn_state_t txn_state = TXN_IDLE;
static volatile uint32_t    txn_deadline;   /* safety net, TIM6 is the main timeout */
static uint8_t              txn_tx[2];
static uint8_t              txn_rx[9];
static uint8_t              txn_rx_bytes;
static uint16_t             txn_exec_ms;
static uint32_t             txn_i2c_error;

/* TIM6 as a one-shot timer. The tick is derived from the real APB1 timer clock,
 * so the CubeMX prescaler and period of TIM6 do not matter. */
static void timer_start_ms(uint16_t duration_ms)
{
    uint32_t timer_clock = HAL_RCC_GetPCLK1Freq();
    if ((RCC->CFGR & RCC_CFGR_PPRE1) != RCC_CFGR_PPRE1_DIV1) timer_clock *= 2U;

    __HAL_TIM_DISABLE(&htim6);
    htim6.Instance->CR1 |= TIM_CR1_OPM;
    __HAL_TIM_SET_PRESCALER(&htim6, timer_clock / TIMER_TICK_HZ - 1U);
    __HAL_TIM_SET_AUTORELOAD(&htim6, (uint32_t)duration_ms * (TIMER_TICK_HZ / 1000U) - 1U);
    htim6.Instance->EGR = TIM_EGR_UG;            /* load PSC and ARR right now */
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
    __HAL_TIM_ENABLE_IT(&htim6, TIM_IT_UPDATE);
    __HAL_TIM_ENABLE(&htim6);
}

static void timer_stop(void)
{
    __HAL_TIM_DISABLE_IT(&htim6, TIM_IT_UPDATE);
    __HAL_TIM_DISABLE(&htim6);
    __HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);
}

/* TIM6 guards every phase: 50 ms while the bus is busy (TX, RX) and the command
 * time while the sensor executes (WAIT). It is re-armed at each phase change
 * and stopped when the transaction ends. */
static void txn_begin_receive(void)
{
    txn_state = TXN_RX;
    timer_start_ms(IO_TIMEOUT_MS);
    if (HAL_I2C_Master_Receive_IT(&hi2c1, SCD41_ADDR, txn_rx, txn_rx_bytes) != HAL_OK) {
        timer_stop();
        txn_state = TXN_FAILED;
    }
}

static void txn_start(uint16_t command, uint8_t rx_words, uint16_t exec_ms)
{
    txn_tx[0] = (uint8_t)(command >> 8);
    txn_tx[1] = (uint8_t)(command & 0xFF);
    txn_rx_bytes = (uint8_t)(rx_words * 3U);
    txn_exec_ms = exec_ms;
    /* Safety net in case TIM6 never fires (its NVIC is not enabled). */
    txn_deadline = HAL_GetTick() + exec_ms + 3U * IO_TIMEOUT_MS;
    txn_state = TXN_TX;
    timer_start_ms(IO_TIMEOUT_MS);
    if (HAL_I2C_Master_Transmit_IT(&hi2c1, SCD41_ADDR, txn_tx, 2) != HAL_OK) {
        timer_stop();
        txn_state = TXN_FAILED;
    }
}

/* ---- Interrupt context: state changes only, no waiting, no printf ------- */
/* Give I2C1 and TIM6 the same NVIC priority so they never preempt each other. */

void HAL_I2C_MasterTxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c != &hi2c1 || txn_state != TXN_TX) return;

    if (txn_exec_ms > 0U) {
        txn_state = TXN_WAIT;
        timer_start_ms(txn_exec_ms);
    } else if (txn_rx_bytes > 0U) {
        txn_begin_receive();
    } else {
        timer_stop();
        txn_state = TXN_DONE;
    }
}

void HAL_I2C_MasterRxCpltCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c != &hi2c1 || txn_state != TXN_RX) return;
    timer_stop();
    txn_state = TXN_DONE;
}

void HAL_I2C_ErrorCallback(I2C_HandleTypeDef *hi2c)
{
    if (hi2c != &hi2c1 || txn_state == TXN_IDLE || txn_state == TXN_DONE) return;
    timer_stop();
    txn_state = TXN_FAILED;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance != TIM6) return;
    __HAL_TIM_DISABLE_IT(htim, TIM_IT_UPDATE);

    switch (txn_state) {
    case TXN_WAIT:                       /* command time is over */
        if (txn_rx_bytes > 0U) txn_begin_receive();
        else                   txn_state = TXN_DONE;
        break;
    case TXN_TX:                         /* the bus did not finish in time */
    case TXN_RX:
        txn_state = TXN_FAILED;
        break;
    default:
        break;
    }
}

/* ---- Main context: timeout, bus reset, CRC ------------------------------ */

static bool txn_finished(scd41_status_t *status, uint16_t words[3])
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if ((txn_state == TXN_TX || txn_state == TXN_WAIT || txn_state == TXN_RX) &&
        (int32_t)(HAL_GetTick() - txn_deadline) > 0) {
        txn_state = TXN_FAILED;
    }
    txn_state_t state = txn_state;
    __set_PRIMASK(primask);

    if (state == TXN_FAILED) {
        /* The HAL handle may be stuck in BUSY: reset the peripheral. */
        timer_stop();
        txn_i2c_error = HAL_I2C_GetError(&hi2c1);
        HAL_I2C_DeInit(&hi2c1);
        MX_I2C1_Init();
        *status = SCD41_ERR_BUS;
        txn_state = TXN_IDLE;
        return true;
    }
    if (state != TXN_DONE) return false;

    *status = SCD41_OK;
    uint8_t word_count = (uint8_t)(txn_rx_bytes / 3U);
    for (uint8_t index = 0; index < word_count; index++) {
        const uint8_t *frame = &txn_rx[index * 3U];
        if (scd41_crc(frame, 2) != frame[2]) {
            *status = SCD41_ERR_CRC;
            break;
        }
        words[index] = (uint16_t)((frame[0] << 8) | frame[1]);
    }
    txn_state = TXN_IDLE;
    return true;
}

/* ---- Sequencer: init sequence, then periodic polling -------------------- */

typedef enum {
    STEP_STOP,
    STEP_REINIT,
    STEP_SERIAL,
    STEP_START,
    STEP_IDLE,         /* waiting for next_poll_tick */
    STEP_RETRY_WAIT,   /* pause after an init error, then back to STEP_STOP */
    STEP_DATA_READY,
    STEP_READ
} step_t;

static step_t   step = STEP_STOP;
static bool     step_busy;
static uint32_t next_poll_tick;
static uint32_t not_ready_polls;
static uint32_t no_data_restarts;
static uint32_t consecutive_errors;
static uint16_t serial_words[3];

void scd41_async_start(void)
{
    step = STEP_STOP;
    step_busy = false;
    consecutive_errors = 0;
    not_ready_polls = 0;
    timer_stop();
    txn_state = TXN_IDLE;
}

static void issue_step(void)
{
    switch (step) {
    case STEP_STOP:       txn_start(CMD_STOP,         0, EXEC_STOP_MS);  break;
    case STEP_REINIT:     txn_start(CMD_REINIT,       0, EXEC_REINIT_MS); break;
    case STEP_SERIAL:     txn_start(CMD_READ_SERIAL,  3, EXEC_SHORT_MS); break;
    case STEP_START:      txn_start(CMD_START,        0, 0);             break;
    case STEP_DATA_READY: txn_start(CMD_DATA_READY,   1, EXEC_SHORT_MS); break;
    case STEP_READ:       txn_start(CMD_READ_MEASURE, 3, EXEC_SHORT_MS); break;
    default: break;
    }
}

static void report_error(scd41_result_t *result, scd41_status_t status)
{
    consecutive_errors++;
    result->event       = SCD41_EVENT_ERROR;
    result->status      = status;
    result->error_count = consecutive_errors;
    result->i2c_error   = txn_i2c_error;

    bool init_step = (step == STEP_STOP || step == STEP_REINIT ||
                      step == STEP_SERIAL || step == STEP_START);

    if (consecutive_errors >= MAX_CONSECUTIVE_ERRORS) {
        result->event = SCD41_EVENT_RECOVERING;
        consecutive_errors = 0;
        step = STEP_RETRY_WAIT;
        next_poll_tick = HAL_GetTick() + INIT_RETRY_MS;
    } else if (init_step) {
        step = STEP_RETRY_WAIT;
        next_poll_tick = HAL_GetTick() + INIT_RETRY_MS;
    } else {
        step = STEP_IDLE;
        next_poll_tick = HAL_GetTick() + POLL_PERIOD_MS;
    }
    txn_i2c_error = 0;
}

void scd41_async_service(scd41_result_t *result)
{
    result->event = SCD41_EVENT_NONE;

    if (step == STEP_IDLE) {
        if ((int32_t)(HAL_GetTick() - next_poll_tick) < 0) return;
        step = STEP_DATA_READY;
        step_busy = false;
    }

    if (step == STEP_RETRY_WAIT) {
        if ((int32_t)(HAL_GetTick() - next_poll_tick) < 0) return;
        step = STEP_STOP;
        step_busy = false;
    }

    if (!step_busy) {
        issue_step();
        step_busy = true;
        return;
    }

    uint16_t words[3] = {0};
    scd41_status_t status = SCD41_OK;
    if (!txn_finished(&status, words)) return;
    step_busy = false;

    if (status != SCD41_OK) {
        report_error(result, status);
        return;
    }

    switch (step) {
    case STEP_STOP:
        step = STEP_REINIT;
        break;

    case STEP_REINIT:
        step = STEP_SERIAL;
        break;

    case STEP_SERIAL:
        for (int index = 0; index < 3; index++) serial_words[index] = words[index];
        step = STEP_START;
        break;

    case STEP_START:
        for (int index = 0; index < 3; index++) result->serial[index] = serial_words[index];
        result->event = SCD41_EVENT_READY;
        consecutive_errors = 0;
        not_ready_polls = 0;
        step = STEP_IDLE;
        next_poll_tick = HAL_GetTick() + MEASUREMENT_PERIOD_MS;
        break;

    case STEP_DATA_READY:
        if ((words[0] & 0x07FF) != 0) {
            step = STEP_READ;
        } else {
            not_ready_polls++;
            if (not_ready_polls >= NO_DATA_POLL_LIMIT) {
                /* 10 s without a sample: hard restart of the sensor sequence
                   (stop, reinit, serial, start) and of the I2C peripheral. */
                not_ready_polls = 0;
                no_data_restarts++;
                HAL_I2C_DeInit(&hi2c1);
                MX_I2C1_Init();
                result->event       = SCD41_EVENT_RECOVERING;
                result->status      = SCD41_ERR_NO_DATA;
                result->error_count = no_data_restarts;
                result->i2c_error   = 0;
                step = STEP_STOP;
            } else {
                step = STEP_IDLE;
                next_poll_tick = HAL_GetTick() + POLL_PERIOD_MS;
            }
        }
        break;

    case STEP_READ:
        scd41_convert(words, &result->sample);
        if (result->sample.co2_ppm == 0) {
            report_error(result, SCD41_ERR_INVALID);
            break;
        }
        result->event = SCD41_EVENT_SAMPLE;
        result->waited_polls = not_ready_polls;
        not_ready_polls = 0;
        no_data_restarts = 0;
        consecutive_errors = 0;
        step = STEP_IDLE;
        next_poll_tick = HAL_GetTick() + MEASUREMENT_PERIOD_MS;
        break;

    default:
        break;
    }
}
