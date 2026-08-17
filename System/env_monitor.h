#ifndef __ENV_MONITOR_H
#define __ENV_MONITOR_H

#include "stm32f10x.h"

// 曲线显示区域定义
#define GRAPH_WIDTH  128  // 全屏宽度
#define GRAPH_HEIGHT 32   // 使用下半屏显示曲线
#define GRAPH_Y_BASE 63   // 曲线底部Y坐标

#define SHOW_TEMP    0
#define SHOW_HUMI    1
#define SHOW_VOLT    2
// 全局变量声明，供其他文件(如main)调用获取当前值
extern uint8_t Current_Temp;
extern uint8_t Current_Humi;

// 功能函数
void Env_Init(void);
void Env_Update_Data(void);   // 读取传感器并更新历史数组
void Env_Draw_Interface(uint8_t show_type);// 刷新屏幕显示(数字+连线)
// 在 env_monitor.h 中添加
void Env_Update_Voltage(float v);
void Env_Clear_Graph(void);
#endif
