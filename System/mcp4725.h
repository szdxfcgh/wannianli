#ifndef __MCP4725_H
#define __MCP4725_H

#include "stm32f10x.h"

#define MCP_SCL_PIN    GPIO_Pin_14
#define MCP_SCL_PORT   GPIOB
#define MCP_SDA_PIN    GPIO_Pin_15
#define MCP_SDA_PORT   GPIOA

void MCP4725_Init(void);
// 初始化 I2C 引脚
void MCP4725_Write_Data(uint16_t value);
// 向 MCP4725 写入 12 位 DAC 数据

#endif
