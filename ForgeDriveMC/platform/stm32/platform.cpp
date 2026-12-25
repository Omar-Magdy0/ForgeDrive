#include "platform.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdint.h>
#include <stdio.h>
#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t* file, uint32_t line) {}
#endif
void platform_init(void) {}
void platform_run(void) {
  vTaskStartScheduler();
  Error_Handler();
}
extern "C" {
void Error_Handler(void) {
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  while (1) {}
  /* USER CODE END Error_Handler_Debug */
}
}