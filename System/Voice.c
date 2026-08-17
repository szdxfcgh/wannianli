/*******************************************************
 * @Filename: Voice.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-16
 * @Description: 
 * 1. 实现 JQ8x00/JQ8900 系列语音模块的串口控制协议;
 * 2. 采用 USART1 (PA9/PA10) 与模块进行异步串行通信;
 * 3. 支持指定索引播放、文件路径播放及基于多段音频拼接的时间播报功能;
 * 4. 配合闹钟模块实现 00065-00068.mp3 铃声的触发与停止控制 。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-18 23:30:00
 * @modification: 
 * 1. 规范化函数注释块，增加 @Calls 与 @CalledBy 逻辑描述;
 * 2. 修正分段播报时的时间间隔参数，解决语音重叠卡顿问题;
 * 3. 整理代码对齐格式，匹配工程标准样例手册要求。
 *******************************************************/
#include "Voice.h"
// 语音模块驱动头文件（包含指令宏、语音索引宏、函数声明等）
#include "Delay.h"
// 延时函数头文件（语音分段播放需要时序间隔）
#include <stdio.h>
// 标准输入输出库（用于 sprintf 生成路径字符串）
#include <string.h>
// 字符串处理库（可用于 strlen 等）

/****************************************************
*******************
* @Function: static void Voice_UART_Send(uint8_t *buf, uint8_t len)
* @Description:
*   串口发送底层函数（阻塞式）：将一段指令缓冲区逐字节发送到 USART1。
* @Calls:
*   USART_ClearFlag()
*   USART_SendData()
*   USART_GetFlagStatus()
* @CalledBy:
*   Voice_Init()
*   Voice_PlayIndex()
*   Voice_PlayPath()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   buf：待发送数据缓冲区指针
*   len：发送长度（字节）
* @Output: 无
* @Return: 无
* @Others:
*   采用等待 USART_FLAG_TC（发送完成）方式，确保每字节都发完后再发下一个。
*****************************************************/
void Voice_UART_Send(uint8_t *buf, uint8_t len)
{
    for (uint8_t i = 0; i < len; i++)
    // 遍历发送缓冲区的每一个字节
    {
        USART_ClearFlag(USART1, USART_FLAG_TC);
        // 清除发送完成标志（避免上一字节残留标志导致误判）
        USART_SendData(USART1, buf[i]);
        // 发送当前字节数据到 USART1 数据寄存器
        while (USART_GetFlagStatus(USART1, USART_FLAG_TC) == RESET);
        // 等待当前字节发送完成（TC=1 表示移位寄存器与数据寄存器都发送完）
    }
}

/*******************************************************
 * @Function:      void Voice_SetLoopMode(uint8_t mode)
 * @Description:   设置 JQ8900 语音模块的循环模式，构造并发送符合 AA 协议格式的 5 字节指令帧。
 * @Calls:         void Voice_UART_Send(uint8_t *data, uint8_t len);
 * @CalledBy:      void Alarm_Stop(void);
 * void Alarm_Snooze_Logic(uint8_t type);
 * void Alarm_Check(DS1302_Time* current_time);
 * @TableAccessed: 无
 * @TableUpdated:  JQ8900 模块内部播放状态（硬件层面）
 * @Input:         uint8_t mode: 循环参数（0x00:全盘, 0x01:单曲循环, 0x02:单曲停止）
 * @Output:        通过 USART1 向外部语音模块发送 5 字节串行数据帧
 * @Return:        无
 * @Others:        校验和 $SM$ 的计算公式为：$SM = (Header + Cmd + Len + Data) \pmod{256}$。
 *******************************************************/
void Voice_SetLoopMode(uint8_t mode)
{
    uint8_t cmd[5];
    // 定义发送缓冲区：共 5 字节（起始码 + 指令 + 长度 + 数据 + 校验）
    cmd[0] = 0xAA;
    // 协议起始码（固定为 0xAA）
    cmd[1] = 0x18;
    // 指令码 0x18：设置循环模式
    cmd[2] = 0x01;
    // 数据长度：本指令仅包含 1 个数据字节（mode）
    cmd[3] = mode;
    // 数据字节：循环模式参数，由上层传入
    cmd[4] = (uint8_t)(cmd[0] + cmd[1] + cmd[2] + cmd[3]);
    // 校验和 SM：从 cmd[0] 到 cmd[3] 累加后的低 8 位
    Voice_UART_Send(cmd, 5);
    // 发送指令帧到语音模块（USART1）
}

/****************************************************
*******************
* @Function: void Voice_PlayPath(uint16_t fileNum)
* @Description:
*   按“路径/文件名”播放（0x08 指令）：适用于常见“插 USB 当U盘拷文件”的模式。
*   - 根目录文件命名为 00001.mp3 ~ 00064.mp3 等
*   - 通过路径字符串 "/00061*???" 的形式让模块按文件名查找播放
* @Calls:
*   sprintf()
*   Voice_UART_Send()
* @CalledBy:
*   Voice_AnnounceTime()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   fileNum：5位数字文件名（如 61 代表 00061.mp3）
* @Output: 模块开始播放对应文件
* @Return: 无
* @Others:
*   指令格式（AA 协议）：
*   [0]0xAA 起始码
*   [1]0x08 指令码（路径播放）
*   [2]长度 = 盘符(1B) + 路径字符串(NB)
*   [3]盘符：0x02（FLASH/内置盘，具体以模块说明为准）
*   [4..]路径 ASCII
*   [末]校验和：从起始码到最后一个数据字节求和的低8位
*****************************************************/
void Voice_PlayPath(uint16_t fileNum)
{
    uint8_t cmd[16];
    // 发送指令缓冲区（本例固定长度足够容纳“盘符+路径+校验”）
    char path_str[12];
    // 路径字符串缓冲区（"/" + 5位数字 + "*" + "???" + '\0'，长度需要>=11）
    sprintf(path_str, "/%05d*???", fileNum);
    // 生成根目录路径字符串（例如 "/00061*???"）
    uint8_t pathLen = 10;
    // 路径字符串有效长度（不包含 '\0'，"/00061*???" 正好 10 字节）
    cmd[0] = 0xAA;
    // 起始码（AA 协议帧头）
    cmd[1] = 0x08;
    // 指令码：路径播放
    cmd[2] = pathLen + 1;
    // 数据长度：盘符 1 字节 + 路径字符串 pathLen 字节
    cmd[3] = 0x02;
    // 盘符选择：0x02（FLASH/内置盘，按模块手册规定）
    for(uint8_t i = 0; i < pathLen; i++)
    // 将路径字符串逐字节写入指令数据区
    {
        cmd[4 + i] = (uint8_t)path_str[i];
        // 写入路径 ASCII 字符到指令缓冲区
    }
    uint16_t sum = 0;
    // 校验和累加变量（用于计算所有字节之和）
    for(uint8_t i = 0; i < (4 + pathLen); i++)
    // 计算校验和：从 cmd[0] 到 cmd[3+pathLen] 的字节求和
    {
        sum += cmd[i];
        // 累加当前字节
    }
    cmd[4 + pathLen] = (uint8_t)(sum & 0xFF);
    // 校验和取低 8 位写入最后一字节
    Voice_UART_Send(cmd, 5 + pathLen);
    // 发送整帧指令：帧头3字节 + 盘符1字节 + 路径 pathLen 字节 + 校验1字节
}

/****************************************************
*******************
* @Function: void Voice_Init(void)
* @Description:
*   初始化语音模块串口通信：
*   - 配置 PA9 为 USART1_TX 复用推挽输出
*   - 配置 PA10 为 USART1_RX 浮空输入
*   - 初始化 USART1：9600-N-8-1
*   - 上电延时等待模块稳定
*   - 发送设置音量指令（0x13）
* @Calls:
*   RCC_APB2PeriphClockCmd()
*   GPIO_Init()
*   USART_Init()
*   USART_Cmd()
*   Delay_ms()
*   Voice_UART_Send()
* @CalledBy:
*   系统初始化阶段（main() 或应用初始化函数中调用一次）
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: USART1 初始化完成，模块音量被设置
* @Return: 无
* @Others:
*   音量值范围需参考模块手册，本例设置为 20（可按需求调整）。
*****************************************************/
void Voice_Init(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);
    // 使能 GPIOA 与 USART1 外设时钟
    GPIO_InitTypeDef GPIO_InitStructure;
    // GPIO 初始化结构体（配置 PA9/PA10 用）
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9;
    // 选择 PA9（USART1_TX）
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 设置 GPIO 输出速度 50MHz
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    // PA9 配置为复用推挽输出（USART1 发送）
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 初始化 PA9
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_10;
    // 选择 PA10（USART1_RX）
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    // PA10 配置为浮空输入（USART1 接收）
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 初始化 PA10
    USART_InitTypeDef USART_InitStructure;
    // USART 初始化结构体（配置串口参数用）
    USART_InitStructure.USART_BaudRate = 9600;
    // 设置波特率 9600
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    // 数据位 8 位
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    // 停止位 1 位
    USART_InitStructure.USART_Parity = USART_Parity_No;
    // 无校验
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    // 无硬件流控
    USART_InitStructure.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    // 开启收发模式（即使不接收也建议保持一致配置）
    USART_Init(USART1, &USART_InitStructure);
    // 初始化 USART1 参数
    USART_Cmd(USART1, ENABLE);
    // 使能 USART1
    Delay_ms(500);
    // 上电等待模块稳定（防止刚上电立即发指令无响应）
    uint8_t vol_cmd[5] = {0xAA, 0x13, 0x01, 20, 0};
    // 设置音量指令帧：AA + 0x13(音量) + 长度1 + 音量值 + 校验
    vol_cmd[4] = vol_cmd[0] + vol_cmd[1] + vol_cmd[2] + vol_cmd[3];
    // 计算校验和（前4字节求和低8位）
    Voice_UART_Send(vol_cmd, 5);
    // 发送设置音量指令
}

/****************************************************
*******************
* @Function: void Voice_PlayIndex(uint16_t index)
* @Description:
*   按“曲目索引”播放（0x07 指令）：由模块内部曲目序号播放。
* @Calls:
*   Voice_UART_Send()
* @CalledBy:
*   （可供上层按索引播放使用）
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   index：曲目索引号（具体与模块排序规则有关）
* @Output: 模块开始播放对应索引曲目
* @Return: 无
* @Others:
*   指令格式：AA + 0x07 + 0x02 + DataH + DataL + 校验
*****************************************************/
void Voice_PlayIndex(uint16_t index)
{
    uint8_t cmd[6];
    // 指令缓冲区（固定 6 字节）
    cmd[0] = 0xAA;
    // 起始码
    cmd[1] = JQ_CMD_APPOINT_TRACK;
    // 指令码：指定曲目播放（通常为 0x07）
    cmd[2] = 0x02;
    // 数据长度：2 字节（高位+低位）
    cmd[3] = (uint8_t)(index >> 8);
    // 曲目索引高字节
    cmd[4] = (uint8_t)(index & 0xFF);
    // 曲目索引低字节
    cmd[5] = (uint8_t)(cmd[0] + cmd[1] + cmd[2] + cmd[3] + cmd[4]);
    // 校验和：前 5 字节求和低 8 位
    Voice_UART_Send(cmd, 6);
    // 发送指令帧
}

/*******************************************************
 * @Function:      void Voice_AnnounceTime(uint16_t y, uint8_t mon, uint8_t d, uint8_t h, uint8_t m)
 * @Description:   按预设文件名全量拼接并播报日期与时间。格式：现在时间是 + YYYY年 + MM月 + DD日 + HH点 + MM分/整。
 * @Calls:         void Voice_PlayPath(uint16_t path);
 * void Delay_ms(uint32_t ms);
 * @CalledBy:      void Handle_Key_Event(uint8_t key);
 * void Alarm_Check(DS1302_Time* current_time);
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         uint16_t y: 年份  ; uint8_t mon: 月份  ; uint8_t d: 日  ; 
 * uint8_t h: 小时  ; uint8_t m: 分钟  
 * @Output:        通过串口发送一系列音频播放指令串
 * @Return:        无
 * @Others:        该函数为阻塞执行，总播报耗时约为 $10 \sim 15$ 秒，具体取决于年份与时间长度。
 *******************************************************/
void Voice_AnnounceTime(uint16_t y, uint8_t mon, uint8_t d, uint8_t h, uint8_t m)
{
    // --- 1. 报头：播放“现在的时间是”（00061.mp3） ---
    Voice_PlayPath(V_NOW_TIME);
    Delay_ms(1200);

    // --- 2. 播报年份（逐位拼凑，如 2026 -> 2, 0, 2, 6） ---
    // 千位
    Voice_PlayPath(y / 1000); 
    Delay_ms(600);
    // 百位
    if ((y / 100) % 10 == 0) Voice_PlayPath(V_ZERO); else Voice_PlayPath((y / 100) % 10);
    Delay_ms(600);
    // 十位
    if ((y / 10) % 10 == 0) Voice_PlayPath(V_ZERO); else Voice_PlayPath((y / 10) % 10);
    Delay_ms(600);
    // 个位
    if (y % 10 == 0) Voice_PlayPath(V_ZERO); else Voice_PlayPath(y % 10);
    Delay_ms(600);
    
    Voice_PlayPath(V_YEAR_UNIT); // 播放“年”（00069.mp3）
    Delay_ms(800);

    // --- 3. 播报月份（1-12，直接使用已有数字音频） ---
    Voice_PlayPath(mon);
    Delay_ms(800);
    Voice_PlayPath(V_MONTH_UNIT); // 播放“月”（00070.mp3）
    Delay_ms(800);

    // --- 4. 播报日期（1-31，直接使用已有数字音频） ---
    Voice_PlayPath(d);
    Delay_ms(800);
    Voice_PlayPath(V_DAY_UNIT); // 播放“日”（00071.mp3）
    Delay_ms(800);

    // --- 5. 播报小时（0-23） ---
    if (h == 0) Voice_PlayPath(V_ZERO); 
    else Voice_PlayPath(h);
    Delay_ms(800);
    Voice_PlayPath(V_HOUR_UNIT); // 播放“点”（00062.mp3）
    Delay_ms(800);

    // --- 6. 播报分钟（0-59） ---
    if (m == 0)
    {
        Voice_PlayPath(V_SHARP); // 播放“整”（00064.mp3）
        Delay_ms(800);
    }
    else
    {
        if (m < 10) // 小于 10 分钟补“零”
        {
            Voice_PlayPath(V_ZERO);
            Delay_ms(800);
        }
        Voice_PlayPath(m);
        Delay_ms(1200);
        Voice_PlayPath(V_MIN_UNIT); // 播放“分”（00063.mp3）
        Delay_ms(800);
    }
}

