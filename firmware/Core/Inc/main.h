/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define LED_DEBUG_Pin GPIO_PIN_4
#define LED_DEBUG_GPIO_Port GPIOE
#define FSMC_RES_Pin GPIO_PIN_13
#define FSMC_RES_GPIO_Port GPIOC
#define BUZZER_Pin GPIO_PIN_8
#define BUZZER_GPIO_Port GPIOF
#define ESP_PWR_Pin GPIO_PIN_10
#define ESP_PWR_GPIO_Port GPIOF
#define RC_MISO_Pin GPIO_PIN_3
#define RC_MISO_GPIO_Port GPIOC
#define RC_MOSI_Pin GPIO_PIN_2
#define RC_MOSI_GPIO_Port GPIOB
#define RELAY_L1_Pin GPIO_PIN_11
#define RELAY_L1_GPIO_Port GPIOF
#define KP_C2_Pin GPIO_PIN_10
#define KP_C2_GPIO_Port GPIOB
#define KP_C3_Pin GPIO_PIN_11
#define KP_C3_GPIO_Port GPIOB
#define T_CS_Pin GPIO_PIN_7
#define T_CS_GPIO_Port GPIOG
#define T_CLK_Pin GPIO_PIN_8
#define T_CLK_GPIO_Port GPIOG
#define KP_R3_Pin GPIO_PIN_6
#define KP_R3_GPIO_Port GPIOC
#define KP_R4_Pin GPIO_PIN_7
#define KP_R4_GPIO_Port GPIOC
#define T_PEN_Pin GPIO_PIN_8
#define T_PEN_GPIO_Port GPIOC
#define T_MOSI_Pin GPIO_PIN_9
#define T_MOSI_GPIO_Port GPIOC
#define FSMC_BLK_Pin GPIO_PIN_8
#define FSMC_BLK_GPIO_Port GPIOA
#define RS485_EN_Pin GPIO_PIN_15
#define RS485_EN_GPIO_Port GPIOA
#define T_MISO_Pin GPIO_PIN_12
#define T_MISO_GPIO_Port GPIOC
#define RELAY_LOCK_Pin GPIO_PIN_2
#define RELAY_LOCK_GPIO_Port GPIOD
#define KEY_LOAD_Pin GPIO_PIN_3
#define KEY_LOAD_GPIO_Port GPIOD
#define RELAY_L2_Pin GPIO_PIN_6
#define RELAY_L2_GPIO_Port GPIOD
#define RC_SCK_Pin GPIO_PIN_9
#define RC_SCK_GPIO_Port GPIOG
#define RC_CS_Pin GPIO_PIN_11
#define RC_CS_GPIO_Port GPIOG
#define KP_R1_Pin GPIO_PIN_12
#define KP_R1_GPIO_Port GPIOG
#define KP_R2_Pin GPIO_PIN_13
#define KP_R2_GPIO_Port GPIOG
#define KP_C1_Pin GPIO_PIN_14
#define KP_C1_GPIO_Port GPIOG
#define KEY_CLK_Pin GPIO_PIN_3
#define KEY_CLK_GPIO_Port GPIOB
#define KEY_DATA_Pin GPIO_PIN_4
#define KEY_DATA_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
