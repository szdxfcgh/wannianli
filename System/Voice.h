#ifndef __VOICE_H
#define __VOICE_H

#include "stm32f10x.h"

// 根据你的文件命名规则定义的索引
#define V_NOW_TIME    61  //“现在的时间的是...”
#define V_HOUR_UNIT   62  //“点”：小时数值后的单位。
#define V_MIN_UNIT    63  //“分”：分钟数值后的单位。
#define V_ZERO        60  //“零”：用于播报“零几分”的情况。
#define V_SHARP       64  //“整”：用于整点播报，如“十点整”。
#define V_YEAR_UNIT    69  // “年” (00069.mp3)
#define V_MONTH_UNIT   70  // “月” (00070.mp3)
#define V_DAY_UNIT     71  // “日” (00071.mp3)

// 指令宏定义
#define JQ_CMD_APPOINT_TRACK    0x07       //指定曲目播放：告诉模块接下来的数据是你要播放的音频索引号。
#define JQ_CMD_SET_VOLUME       0x13       //设置音量：用于调节音量大小，通常后面紧跟 0-30 之间的数值。

void Voice_Init(void);
void Voice_PlayIndex(uint16_t index);
void Voice_AnnounceTime(uint16_t y, uint8_t mon, uint8_t d, uint8_t h, uint8_t m);
void Voice_PlayPath(uint16_t fileNum) ;
void Voice_SetLoopMode(uint8_t mode);
void Voice_UART_Send(uint8_t *buf, uint8_t len);

#endif
