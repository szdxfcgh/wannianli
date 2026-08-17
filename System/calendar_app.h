#ifndef __CALENDAR_APP_H
#define __CALENDAR_APP_H

#include "stm32f10x.h"

typedef enum
{
    MODE_CLOCK = 0,
    // 主时钟界面模式（显示日期/时间，倒计时运行显示也在此界面叠加）
    MODE_SET_TIME,
    // 调整日期时间模式（字段选择 + 加减 + 保存）
    MODE_COUNTDOWN,
    // 倒计时设置模式（设置倒计时秒数，开始后回到主界面运行）
    MODE_SET_ALARM,
    // 闹钟设置模式（选择路数/字段，设置小时/分钟/开关）
    MODE_SLEEP,
    // 省电/睡眠模式（清屏/关闭显示逻辑，K16 唤醒）
    MODE_ENV_TRACE,
    // 温湿度曲线显示模式（显示温度/湿度曲线，可切换）
		MODE_GEN_SINE,     
	// 正弦波波发生模式
		MODE_GEN_SQUARE     
	// 方波发生模式
} AppMode_t;

// 声明全局变量和函数
extern AppMode_t current_mode;
void Calendar_App_Init(void);
void Calendar_App_Task(void);

#endif
