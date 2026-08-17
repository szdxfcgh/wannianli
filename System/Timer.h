#ifndef __TIMER_H
#define __TIMER_H

#include "stm32f10x.h"

/**
 * @brief  初始化定时器2 (TIM2)
 * @note   配置为每 3ms 触发一次更新中断，用于高精度信号发生
 */
void Timer2_Init(void);

#endif
