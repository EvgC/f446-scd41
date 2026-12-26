/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "dma.h"
#include "i2c.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include "scd41_async.h"
#include "log.h"
#include "status_led.h"
#include "radio.h"
#include "datalog.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define CO2_ENABLE             0       /* 0 = SCD41 is not started or polled */
#define RADIO_ENABLE           1       /* 0 = radio chip is held in shutdown */
#define RX_BLINK_OWN_MS        100U    /* LD2 after a packet of your own device, when the CO2 sensor is off */
#define RX_BLINK_OTHER_MS      25U     /* a decoded packet of another device; damaged: no blink */
#define RX_LOST_MS             60000U  /* LD2 stays on after this long without a packet */
#define WARMUP_MS              60000   /* the first samples after every sensor start are marked as warm-up */
#define WARMUP_SAMPLES         ((WARMUP_MS + MEASUREMENT_PERIOD_MS - 1U) / MEASUREMENT_PERIOD_MS)  /* rounded up, follows the measurement period */
#define NO_DATA_RESTART_LIMIT  3   /* sensor restarts without data before a system reset */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_USART2_UART_Init();
  MX_TIM6_Init();
  MX_SPI3_Init();
  /* USER CODE BEGIN 2 */
  log_version();
  log_reset_cause();
#if !LOG_ENABLE
  HAL_UART_DeInit(&huart2);          /* no log: the UART is not needed, saves power */
#endif
//  HAL_DBGMCU_EnableDBGSleepMode();   /* keep SWD alive while the core sleeps */
    datalog_init();
#if RADIO_ENABLE
  radio_start();
#else
  HAL_GPIO_WritePin(Radio_SDN_GPIO_Port, Radio_SDN_Pin, GPIO_PIN_SET);
  log_text("radio: disabled");
#endif


  uint32_t warmup_left = WARMUP_SAMPLES;
#if CO2_ENABLE
  scd41_async_start();
#else
  (void)warmup_left;
  log_text("co2: disabled");
#endif
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    scd41_result_t result;
#if CO2_ENABLE
    scd41_async_service(&result);
#else
    result.event = SCD41_EVENT_NONE;
#endif

    switch (result.event) {
    case SCD41_EVENT_READY:
        log_init_result(result.serial);
        warmup_left = WARMUP_SAMPLES;      /* the sensor (re)started */
        break;
    case SCD41_EVENT_SAMPLE:
        status_led_sample(result.sample.co2_ppm);
        if (warmup_left > 0) {
            warmup_left--;
            log_warmup(&result.sample, result.waited_polls, warmup_left);
        } else {
            log_sample(&result.sample, result.waited_polls);
        }
        break;
    case SCD41_EVENT_ERROR:
        status_led_error();
        log_error(&result);
        break;
    case SCD41_EVENT_RECOVERING:
        status_led_recovering();
        log_recovering(&result);
        if (result.status == SCD41_ERR_NO_DATA && result.error_count >= NO_DATA_RESTART_LIMIT) {
            log_text("no data after repeated restarts, system reset");
            log_flush();
            NVIC_SystemReset();
        }
        break;
    default:
        break;
    }

#if CO2_ENABLE
    status_led_service();
#endif
#if RADIO_ENABLE
    radio_service();
#endif
#if RADIO_ENABLE && !CO2_ENABLE
    {
        uint32_t silence = radio_silence_ms();
        radio_packet_t kind = radio_last_kind();
        uint32_t blink = (kind == RADIO_PACKET_OWN) ? RX_BLINK_OWN_MS
                       : (kind == RADIO_PACKET_OTHER) ? RX_BLINK_OTHER_MS : 0U;
        bool led_on = silence >= RX_LOST_MS || silence < blink;      /* BAD gives blink = 0 */

        HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin, led_on ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
#endif
    datalog_service();

    /* Nothing to do: sleep until the next interrupt (I2C, TIM6, radio or SysTick). */
    if (result.event == SCD41_EVENT_NONE) __WFI();
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE3);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV4;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
