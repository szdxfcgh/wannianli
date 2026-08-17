#ifndef __KEYPAD_H
#define __KEYPAD_H

#include "stm32f10x.h"
#include "Delay.h"

void Keypad_Init(void);
uint8_t Keypad_Scan(void);
void Keypad_GPIO_ReConfig(uint8_t mode);
#endif
