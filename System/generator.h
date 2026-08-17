#ifndef __GENERATOR_H
#define __GENERATOR_H

#include "stm32f10x.h"

typedef enum {
    WAVE_OFF = 0,
    WAVE_SINE,      // 10Hz 1-5V 正弦波 (MCP4725)
    WAVE_SQUARE     // 10Hz 0-5V 方波 (PWM+S9013)
} WaveMode_t;

extern WaveMode_t current_wave_mode;

void Generator_Init(void);           // 初始化 ADC, TIM1 PWM, TIM2 (1ms中断)
void Generator_SetMode(WaveMode_t mode);
void Generator_1ms_Callback(void);   // 1ms核心采样与分发任务
float Generator_GetRealVolt(void);   // 获取当前物理端点的还原电压
void Update_Sine_Wave_Logic(void);
#endif
