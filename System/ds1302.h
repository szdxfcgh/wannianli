#ifndef __DS1302_H
#define __DS1302_H

#include "stm32f10x.h"

// --- 引脚配置 (确保硬件接线与此一致) ---
#define DS1302_GPIO_PORT    GPIOB
#define DS1302_SCLK_PIN     GPIO_Pin_13   // CLK
#define DS1302_IO_PIN       GPIO_Pin_15   // DAT
#define DS1302_CE_PIN       GPIO_Pin_12   // RST (CE)
#define DS1302_RCC          RCC_APB2Periph_GPIOB

// --- 时间结构体 ---
typedef struct {
    uint8_t year;   // 00-99
    uint8_t month;  // 1-12
    uint8_t day;    // 1-31
    uint8_t hour;   // 0-23
    uint8_t minute; // 0-59
    uint8_t second; // 0-59
    uint8_t week;   // 1-7
} DS1302_Time;

// --- 函数声明 ---
void DS1302_Init(void);
void DS1302_SetTime(DS1302_Time* time);
void DS1302_GetTime(DS1302_Time* time);

#endif
