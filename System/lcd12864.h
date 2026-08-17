#ifndef __LCD12864_H
#define __LCD12864_H

#include "stm32f10x.h"

// --- 引脚定义 (可修改) ---
#define LCD_GPIO_PORT   GPIOA
#define LCD_RCC_PORT    RCC_APB2Periph_GPIOA

#define LCD_CS_PIN      GPIO_Pin_5   // 对应屏幕 RS(CS)
#define LCD_SID_PIN     GPIO_Pin_6   // 对应屏幕 RW(SID)
#define LCD_CLK_PIN     GPIO_Pin_7   // 对应屏幕 E(CLK)

// --- 电平控制宏 ---
#define LCD_CS_1        GPIO_SetBits(LCD_GPIO_PORT, LCD_CS_PIN)
#define LCD_CS_0        GPIO_ResetBits(LCD_GPIO_PORT, LCD_CS_PIN)

#define LCD_SID_1       GPIO_SetBits(LCD_GPIO_PORT, LCD_SID_PIN)
#define LCD_SID_0       GPIO_ResetBits(LCD_GPIO_PORT, LCD_SID_PIN)

#define LCD_CLK_1       GPIO_SetBits(LCD_GPIO_PORT, LCD_CLK_PIN)
#define LCD_CLK_0       GPIO_ResetBits(LCD_GPIO_PORT, LCD_CLK_PIN)
#define LCD_BL_PORT      GPIOA
#define LCD_BL_PIN       GPIO_Pin_11  // 你连接的 A11 引脚
#define LCD_BL_RCC       RCC_APB2Periph_GPIOA

// 控制宏：高电平开启（假设使用 NPN 三极管），低电平彻底关闭
#define LCD_BL_ON()      GPIO_SetBits(LCD_BL_PORT, LCD_BL_PIN)
#define LCD_BL_OFF()     GPIO_ResetBits(LCD_BL_PORT, LCD_BL_PIN)
extern const unsigned char StartUp_Logo[];
// --- 函数声明 ---
void LCD12864_Init(void);
void LCD12864_Clear(void);
void LCD12864_ShowString(u8 x, u8 y, char *str);
void LCD12864_WriteCmd(u8 cmd);  // 写指令函数
void LCD12864_WriteData(u8 data); // 写数据函数
void LCD12864_Draw_16x16(u8 x, u8 y, const u8 *font);
void LCD12864_Clear_GDRAM(void);
void LCD12864_SetSleep(uint8_t sleep);
void LCD12864_Draw_Bitmap(const u8 *bmp);
#endif
