#ifndef __ALARM_H
#define __ALARM_H

#include "stm32f10x.h"
#include "ds1302.h"


#define ALARM_COUNT 4             // 闹钟总路数


typedef enum { 
    ST_NONE = 0, // 无状态：闹钟未触发，处于静默监听阶段
    ST_A,        // Active (正在响铃)：当前时间匹配，蜂鸣器/语音正在工作
    ST_S,        // Snoozing (贪睡中)：用户按下了贪睡键，响铃暂时停止，等待下次提醒
    ST_W         // Waiting (等待退出)：闹钟已响完或被手动停止，进入保护期，防止在同 1 分钟内再次触发
} AlarmStatus_t;
typedef struct {
    uint8_t hour;             // 闹钟设定的小时 (0-23): 用户通过按键设置的触发小时
    uint8_t minute;           // 闹钟设定的分钟 (0-59): 用户通过按键设置的触发分钟
    uint8_t is_on;            // 闹钟使能开关 (1: 开启, 0: 关闭): 总开关，关闭后即使时间匹配也不响
    uint8_t is_snoozing;      // 该路是否处于贪睡状态 (1: 是, 0: 否): 标记位，用于 UI 显示或逻辑判断
    
    AlarmStatus_t status;     // 当前逻辑状态: 引用上方枚举，记录闹钟是在响、在歇还是在等
    
    uint32_t next_trigger_sec; 
    /** * @brief 下次允许触发的绝对时间戳 (当日总秒数)
     * 功能：
     * 1. 处理贪睡逻辑：当按下贪睡键时，此变量被设为“当前总秒数 + $180$”（即 $3$ 分钟后）。
     * 2. 触发保护：当闹钟正常停止后，此变量设为“当前分钟的第 $59$ 秒”，防止一分钟内循环触发。
     */
} Alarm_t;

extern Alarm_t alarms[ALARM_COUNT]; 
// 存储 4 路闹钟配置数据的数组
extern uint8_t ringing_idx;       
// 当前正在响铃的闹钟索引序号 (0-3)
extern int16_t ring_cnt;  
// f 响铃剩余时间计时器
 extern int16_t snooze_cnt;
// 贪睡剩余时间计时器
         

void Alarm_Init(void);
void Alarm_Check(DS1302_Time* current_time);
void Alarm_Stop(void);
void Alarm_Snooze(void);
uint8_t Alarm_IsRinging(void);
void Alarm_UpdateStatusString(char* str);
static uint32_t Get_Total_Sec(DS1302_Time* t);
void Alarm_Snooze_Logic(uint8_t type);
void Update_Alarm_Status_Line(char *out_buf);
#endif
