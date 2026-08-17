#ifndef __DHT11_H
#define __DHT11_H

#include "stm32f10x.h"

// 硬件引脚定义
#define DHT11_GPIO_PORT    GPIOA
#define DHT11_GPIO_PIN     GPIO_Pin_1
#define DHT11_RCC_PORT     RCC_APB2Periph_GPIOA

// 数据结构
typedef struct {
    uint8_t temp;      // 温度整数值 (0-50)
    uint8_t humi;      // 湿度整数值 (20-90)
    uint8_t check_sum; // 校验和
} DHT11_Data_t;

// 函数声明
void DHT11_Init(void);
uint8_t DHT11_Read_Data(DHT11_Data_t *DHT11_Data);

#endif
