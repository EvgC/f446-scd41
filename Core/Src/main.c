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
#include "adc.h"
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
#include "scd41.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define POLL_PERIOD_MS          200
#define MEASUREMENT_PERIOD_MS   5000
#define MAX_CONSECUTIVE_ERRORS  5
#define HEARTBEAT_LOOPS         5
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
int _write(int fd, char *ptr, int len)
{
    (void)fd;
    HAL_UART_Transmit(&huart2, (uint8_t *)ptr, (uint16_t)len, 100);
    return len;
}

static void sleep_ms(uint32_t period_ms)
{
#if WAIT_SLEEP
    /* Light sleep: the core halts until the next SysTick (1 ms) interrupt. */
    uint32_t start_tick = HAL_GetTick();
    while ((HAL_GetTick() - start_tick) < period_ms) {
        __WFI();
    }
#else
    HAL_Delay(period_ms);
#endif
}

static void print_init_result(scd41_status_t status, const uint16_t serial[3])
{
    printf("init: %s  serial=%04X%04X%04X\r\n", scd41_status_name(status),
           serial[0], serial[1], serial[2]);
}

static void print_sample(const scd41_sample_t *sample, uint32_t waited_polls)
{
    const char *sign = (sample->temperature_centi_c < 0) ? "-" : "";
    long temperature_abs = labs(sample->temperature_centi_c);
    printf("CO2=%u ppm  T=%s%ld.%02ld C  RH=%ld.%02ld %%  waited=%lu\r\n",
           sample->co2_ppm, sign, temperature_abs / 100, temperature_abs % 100,
           sample->humidity_centi_pct / 100, sample->humidity_centi_pct % 100,
           (unsigned long)waited_polls);
}

static void print_error(scd41_status_t status, uint32_t error_count)
{
    printf("error %s  i2c_err=0x%lX  count=%lu\r\n", scd41_status_name(status),
           (unsigned long)HAL_I2C_GetError(&hi2c1), (unsigned long)error_count);
}

static scd41_status_t sensor_recover(uint16_t serial[3])
{
    HAL_I2C_DeInit(&hi2c1);
    MX_I2C1_Init();
    return scd41_init(serial);
}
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
  MX_I2C1_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_SPI2_Init();
  MX_TIM2_Init();
  MX_TIM6_Init();
  MX_USART6_UART_Init();
  /* USER CODE BEGIN 2 */
  HAL_DBGMCU_EnableDBGSleepMode();   /* keep SWD alive while the core sleeps */

  uint16_t serial[3] = {0};
  scd41_status_t init_status = scd41_init(serial);
  print_init_result(init_status, serial);

  uint32_t consecutive_errors = 0;
  uint32_t loop_count = 0;
  uint32_t not_ready_polls = 0;
  uint32_t poll_not_before = HAL_GetTick() + MEASUREMENT_PERIOD_MS;
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    scd41_sample_t sample;
    bool has_sample = false;
    scd41_status_t status = SCD41_OK;

    if ((int32_t)(HAL_GetTick() - poll_not_before) >= 0) {
        status = scd41_poll(&sample, &has_sample);
        if (has_sample) {
            print_sample(&sample, not_ready_polls);
            not_ready_polls = 0;
            poll_not_before = HAL_GetTick() + MEASUREMENT_PERIOD_MS;
        } else if (status == SCD41_OK) {
            not_ready_polls++;
        }
    }

    if (status != SCD41_OK || init_status != SCD41_OK) {
        consecutive_errors++;
        print_error(status, consecutive_errors);
        if (consecutive_errors >= MAX_CONSECUTIVE_ERRORS) {
            printf("recovering...\r\n");
            init_status = sensor_recover(serial);
            print_init_result(init_status, serial);
            poll_not_before = HAL_GetTick() + MEASUREMENT_PERIOD_MS;
            consecutive_errors = 0;
        }
    } else {
        consecutive_errors = 0;
    }

    if ((++loop_count % HEARTBEAT_LOOPS) == 0) HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
    sleep_ms(POLL_PERIOD_MS);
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
