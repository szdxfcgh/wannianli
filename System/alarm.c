/*******************************************************
* @Filename: alarm.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.20
 * @Date: 2026-01-16
 * @Description: 
 * 1. 管理 4 路独立闹钟的配置、触发及状态机转换;
 * 2. 实现 59 秒响铃窗口：前 55 秒语音播报，后 4 秒静音操作期;
 * 3. 支持手动/自动贪睡机制，贪睡间隔固定为 3 分钟;
 * 4. 通过 PC13 LED 实现响铃期间的视觉闪烁提示。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-18 23:40:00
 * @modification: 
 * 1. 优化自动贪睡逻辑，修复闹钟失效的 bug;
 * 2. 增加 Update_Alarm_Status_Line 函数，支持主界面状态实时预览;
  *******************************************************/
#include "alarm.h"
// 闹钟模块头文件（闹钟结构体/状态枚举/对外接口声明）
#include "Voice.h"
// 语音模块接口（播放指定路径、设置循环模式、底层 UART 发送等）
#include "ds1302.h"
// DS1302 时钟接口（读取当前时间用于计算秒计数）
#include "led.h"
// LED 接口（本模块主要直接操作 PC13，也可能依赖其它 LED 工具函数）
#include <stdio.h>
// sprintf 所需头文件（用于状态行拼接）
#include <string.h>
// strcat/out_buf 清空等字符串处理函数

/* ============================ 4 路闹钟配置数据 ============================ */
Alarm_t alarms[ALARM_COUNT] = {
    {6, 0, 0, 0, ST_NONE, 0},
    // 第 1 路闹钟默认：06:00，关闭，非贪睡，状态空，next_trigger_sec=0
    {7, 0, 0, 0, ST_NONE, 0},
    // 第 2 路闹钟默认：07:00，关闭，非贪睡，状态空，next_trigger_sec=0
    {8, 0, 0, 0, ST_NONE, 0},
    // 第 3 路闹钟默认：08:00，关闭，非贪睡，状态空，next_trigger_sec=0
    {9, 0, 0, 0, ST_NONE, 0}
    // 第 4 路闹钟默认：09:00，关闭，非贪睡，状态空，next_trigger_sec=0
};

uint8_t ringing_idx = 0;
// 当前正在响铃的闹钟索引（0~3），用于定位 alarms[] 以及决定播放音频编号
int16_t ring_cnt = -1;
// 响铃/交互窗口倒计时（单位 100ms）
// 约定：ring_cnt < 0 表示当前不处于响铃/交互窗口；ring_cnt > 0 表示处于响铃/交互窗口中

/*******************************************************
 * @Function:      static uint32_t Get_Total_Sec(DS1302_Time* t)
 * @Description:   将 DS1302_Time 中的时分秒数值转换为当日累计的总秒数。
 * @Calls:         无
 * @CalledBy:      Alarm_Check
 * Alarm_Snooze_Logic
 * Alarm_Stop
 * @TableAccessed: DS1302_Time 结构体成员 (hour, minute, second)
 * @TableUpdated:  无
 * @Input:         DS1302_Time* t: 指向包含时、分、秒信息的 DS1302 时间结构体指针
 * @Output:        无
 * @Return:        uint32_t: 返回当日累计秒数（范围：0 ~ 86399）
 * @Others:        该值用于实现 next_trigger_sec 时间戳比较，有效避免闹钟在“同一分钟内重复触发”。
 *******************************************************/
static uint32_t Get_Total_Sec(DS1302_Time* t)
{
    return (uint32_t)t->hour * 3600 + (uint32_t)t->minute * 60 + t->second;
    // 计算方式：hour*3600 + minute*60 + second，得到当日累计秒数
}

/*******************************************************
 * @Function:      void Alarm_Init(void)
 * @Description:   初始化闹钟模块状态，并将 PC13 指示灯置为“熄灭”。
 * @Calls:         void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      void Calendar_App_Init(void);
 * @TableAccessed: 无
 * @TableUpdated:  ring_cnt (响铃计数器)
 * @Input:         无
 * @Output:        修改 PC13 物理引脚电平
 * @Return:        无
 * @Others:        本函数应在系统初始化阶段调用一次；ring_cnt 置为 -1 表示未响铃。
 *******************************************************/
void Alarm_Init(void)
{
    GPIO_SetBits(GPIOC, GPIO_Pin_13);
    // 将 PC13 置高电平
    ring_cnt = -1;
    // 初始化为非响铃状态，避免上电进入错误的响铃流程
}

/*******************************************************
 * @Function:      uint8_t Alarm_IsRinging(void)
 * @Description:   查询当前系统是否处于“响铃/交互窗口”激活状态。
 * @Calls:         无
 * @CalledBy:      Calendar_App_Task
 * @TableAccessed: ring_cnt (响铃倒计时计数器)
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        无
 * @Return:        uint8_t: 1 表示正在响铃或处于交互窗口；0 表示处于空闲态
 * @Others:        本实现利用 ring_cnt > 0 进行状态判定，该变量以 100ms 为单位递减。
 *******************************************************/
uint8_t Alarm_IsRinging(void)
{
    return (ring_cnt > 0);
    // ring_cnt 以 100ms 为单位倒计时，>0 表示仍处于响铃/交互窗口
}

/*******************************************************
 * @Function:      void Alarm_Stop(void)
 * @Description:   立即强制停止闹钟播放，并清除当前响铃状态与标志位。
 * @Calls:         void Voice_UART_Send(uint8_t *data, uint8_t len);
 * void Voice_SetLoopMode(uint8_t mode);
 * void DS1302_GetTime(DS1302_Time* time);
 * uint32_t Get_Total_Sec(DS1302_Time* t);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: alarms[] (闹钟结构体数组), ringing_idx (当前响铃索引)
 * @TableUpdated:  alarms[], ring_cnt (响铃计数器), GPIOC 寄存器
 * @Input:         无
 * @Output:        熄灭 PC13 指示灯，向语音模块发送停止指令
 * @Return:        无
 * @Others:        设置 61 秒冷却时间戳，确保停止操作后不会在当前分钟内重复触发。
 *******************************************************/
void Alarm_Stop(void)
{
    uint8_t stop_cmd[4] = {0xAA, 0x04, 0x00, 0xAE};
    // 语音模块强制停止指令帧（固定 4 字节），用于立即掐断播放
    Voice_UART_Send(stop_cmd, 4);
    // 通过语音模块 UART 发送“停止播放”指令，避免铃声无法中途停止
    Voice_SetLoopMode(0x02);
    // 恢复为“单曲停止/不循环”模式，防止后续误进入循环播放
    alarms[ringing_idx].is_on = 0;
    // 停止后直接关闭该路闹钟开关（按你的需求：按停止就彻底关闭该闹钟）
    alarms[ringing_idx].status = ST_NONE;
    // 清除该闹钟的状态标记（A/S/W 等显示标志清空）
    alarms[ringing_idx].is_snoozing = 0;
    // 清除贪睡标志，确保不会按贪睡逻辑再次触发
    DS1302_Time t_now;
    // 定义当前时间结构体变量，用于生成“冷却时间戳”
    DS1302_GetTime(&t_now);
    // 从 DS1302 读取当前时间（用于计算 now_sec）
    alarms[ringing_idx].next_trigger_sec = Get_Total_Sec(&t_now) + 61;
    // 设置 61 秒冷却：确保不会在当前分钟内再次触发（防止“刚停止又立刻响”）
    ring_cnt = -1;
    // 退出响铃/交互窗口，回到空闲态
    GPIO_SetBits(GPIOC, GPIO_Pin_13);
    // 熄灭 PC13 指示灯，表示响铃结束
}

/*******************************************************
 * @Function:      static void Alarm_Snooze_Logic(uint8_t type)
 * @Description:   闹钟贪睡核心逻辑：停止当前播放并设置 3 分钟后再次触发的时间戳。
 * @Calls:         void Voice_UART_Send(uint8_t *data, uint8_t len);
 * void Voice_SetLoopMode(uint8_t mode);
 * void DS1302_GetTime(DS1302_Time* time);
 * uint32_t Get_Total_Sec(DS1302_Time* t);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      Alarm_Check
 * Alarm_Snooze
 * @TableAccessed: ringing_idx (当前响铃索引)
 * @TableUpdated:  alarms[], ring_cnt (响铃计数器), GPIOC 寄存器
 * @Input:         uint8_t type: 1 为手动贪睡（按键触发），0 为自动贪睡（无人操作超时）
 * @Output:        熄灭 PC13 指示灯，向语音模块发送停止指令
 * @Return:        无
 * @Others:        利用 next_trigger_sec 机制实现 180 秒后的逻辑回唤。
 *******************************************************/
static void Alarm_Snooze_Logic(uint8_t type)
{
    uint8_t stop_cmd[4] = {0xAA, 0x04, 0x00, 0xAE};
    // 语音模块强制停止指令帧，用于立即停止当前铃声
    Voice_UART_Send(stop_cmd, 4);
    // 强制停止播放，保证进入贪睡后不再继续响
    Voice_SetLoopMode(0x02);
    // 恢复默认“单曲停止”模式，避免后续播放异常
    DS1302_Time t_now;
    // 定义当前时间结构体变量，用于生成“3分钟后触发”的时间戳
    DS1302_GetTime(&t_now);
    // 读取当前时间用于计算 now_sec
    alarms[ringing_idx].is_snoozing = 1;
    // 置位贪睡标志，表示该闹钟处于“等待再次响铃”状态
    alarms[ringing_idx].status = (type == 1) ? ST_S : ST_W;
    // 根据触发来源更新状态标记：手动贪睡 ST_S / 自动等待 ST_W
    alarms[ringing_idx].next_trigger_sec = Get_Total_Sec(&t_now) + 180;
    // 设定 180 秒后再触发（3 分钟贪睡间隔）
    ring_cnt = -1;
    // 退出响铃/交互窗口，进入等待触发状态
    GPIO_SetBits(GPIOC, GPIO_Pin_13);
    // 熄灭 PC13 指示灯（贪睡等待期间不闪烁）
}

/*******************************************************
 * @Function:      void Alarm_Snooze(void)
 * @Description:   手动贪睡接口（按键触发）：进入 3 分钟贪睡模式。
 * @Calls:         static void Alarm_Snooze_Logic(uint8_t type);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        无
 * @Return:        无
 * @Others:        本函数是对 Alarm_Snooze_Logic(1) 的封装，便于上层直接调用。
 *******************************************************/
void Alarm_Snooze(void)
{
    Alarm_Snooze_Logic(1);
    // type=1 表示手动贪睡（按键触发）
}

/*******************************************************
 * @Function:      void Alarm_Check(DS1302_Time* current_time)
 * @Description:   闹钟核心检查与状态机更新，负责定时匹配触发条件并驱动响铃窗口。
 * @Calls:         uint32_t Get_Total_Sec(DS1302_Time* t);
 * void Voice_SetLoopMode(uint8_t mode);
 * void Voice_PlayPath(uint16_t path);
 * void Voice_UART_Send(uint8_t *data, uint8_t len);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * void Alarm_Snooze_Logic(uint8_t type);
 * void GPIO_ResetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: alarms[] (闹钟参数数组), ring_cnt (响铃计数器)
 * @TableUpdated:  alarms[], ring_cnt, ringing_idx, GPIOC 硬件寄存器
 * @Input:         DS1302_Time* current_time: 指向由上层同步好的实时硬件时间结构体指针
 * @Output:        驱动 PC13 指示灯闪烁，并向语音模块发送 UART 音频控制指令
 * @Return:        无
 * @Others:        内置 59s 响应窗口，支持 55s 有声响铃及自动贪睡切换逻辑。
 *******************************************************/
void Alarm_Check(DS1302_Time* current_time)
{
    uint32_t now_sec = Get_Total_Sec(current_time);
    // 计算当前时刻的当日累计秒数，用于与 next_trigger_sec 做时间戳比较

    if (ring_cnt < 0)
    // 仅在“空闲态”才允许触发新闹钟，避免响铃过程中重复进入触发逻辑
    {
        for (uint8_t i = 0; i < ALARM_COUNT; i++)
        // 遍历 4 路闹钟，寻找满足触发条件的闹钟
        {
            if (!alarms[i].is_on) continue;
            // 若该路闹钟未开启，则跳过检查

            if ((current_time->hour == alarms[i].hour &&
                 current_time->minute == alarms[i].minute &&
                 current_time->second == 0 &&
                 now_sec >= alarms[i].next_trigger_sec) ||
                (alarms[i].is_snoozing &&
                 now_sec >= alarms[i].next_trigger_sec))
            // 触发条件：
            // A) 正常到点触发：时分匹配 + 秒=0 + 时间戳已过冷却门限；
            // B) 贪睡触发：is_snoozing=1 且到达 next_trigger_sec（不要求秒=0）
            {
                alarms[i].is_snoozing = 0;
                // 一旦触发，清除贪睡标志，避免重复按“贪睡触发”条件进入
                alarms[i].status = ST_A;
                // 触发时恢复为 A 状态（显示为 Ai），表示该闹钟处于激活/响铃阶段
                ringing_idx = i;
                // 记录当前响铃的闹钟索引，供停止/贪睡/LED 闪烁频率等使用
                ring_cnt = 590;
                // 进入 59 秒总窗口：590 * 100ms = 59.0s
                Voice_SetLoopMode(0x01);
                // 设置语音模块循环模式（通常 0x01 表示循环播放，确保 55 秒内持续有声）
                Voice_PlayPath(65 + i);
                // 播放指定路径编号：第 1~4 路对应 65~68（00065-00068.mp3）
                break;
                // 找到一路触发后立即退出循环，避免同一时刻多路同时进入响铃
            }
        }
    }

    if (ring_cnt > 0)
    // 处于响铃/交互窗口：执行倒计时、LED 闪烁、静音截断、超时自动贪睡等逻辑
    {
        ring_cnt--;
        // 每次调用减少 1（100ms），要求 Alarm_Check 以 100ms 周期稳定调用

        if (ring_cnt == 40)
        // 当剩余 40 个 tick（即 4 秒）时，强制静音：59s - 4s = 前 55 秒有声
        {
            uint8_t stop_cmd[4] = {0xAA, 0x04, 0x00, 0xAE};
            // 语音模块强制停止指令帧
            Voice_UART_Send(stop_cmd, 4);
            // 到 55 秒时精准掐断声音，留下最后 4 秒供用户操作按键
            Voice_SetLoopMode(0x02);
            // 将语音模块恢复为默认模式，避免后续播放状态异常
        }

        uint8_t freq = (ringing_idx + 1) * 2;
        // 按闹钟路数决定 LED 闪烁节奏（路数越大闪烁越快/慢取决于公式）
        if ((ring_cnt / freq) % 2 == 0) GPIO_ResetBits(GPIOC, GPIO_Pin_13);
        // PC13 拉低（通常为点亮），用于在响铃窗口内持续闪烁提示
        else GPIO_SetBits(GPIOC, GPIO_Pin_13);
        // PC13 拉高（通常为熄灭），与上句配合形成闪烁
        if (ring_cnt == 0)
        // 59 秒操作窗结束：无人操作则自动进入贪睡等待（Wi）
        {
            Alarm_Snooze_Logic(0);
            // type=0 表示自动贪睡（无人操作触发），状态记为 ST_W
        }
    }
}

/*******************************************************
 * @Function:      void Update_Alarm_Status_Line(char *out_buf)
 * @Description:   拼接“闹钟状态行”字符串，用于在主界面显示 A/S/W 标志位信息。
 * @Calls:         char *strcat(char *dest, const char *src);
 * int __2sprintf(char *str, const char *format, ...);
 * @CalledBy:      void Show_Clock_Interface(void);
 * @TableAccessed: alarms[] (闹钟参数数组)
 * @TableUpdated:  out_buf (输出缓冲区)
 * @Input:         char *out_buf: 指向存储最终拼接结果的字符数组指针
 * @Output:        通过 out_buf 传出形如 "A1 S2 W3 " 的状态字符串
 * @Return:        无
 * @Others:        out_buf 长度建议 >= 32 字节，以防止 strcat 导致缓冲区溢出。
 *******************************************************/
void Update_Alarm_Status_Line(char *out_buf)
{
    char temp[8];
    // 临时拼接缓冲，用于生成单个闹钟段（例如 "A1 "）
    out_buf[0] = '\0';
    // 清空输出缓冲区，确保后续 strcat 从空字符串开始拼接
    for (uint8_t i = 0; i < ALARM_COUNT; i++)
    // 遍历 4 路闹钟，按顺序拼接状态片段
    {
        if (alarms[i].is_on)
        // 仅当该路闹钟开关开启时才参与显示
        {
            switch (alarms[i].status)
            // 根据状态枚举输出不同前缀字符
            {
                case ST_A: sprintf(temp, "A%d ", i + 1); break;
                // A 表示激活/触发态（Ai）
                case ST_S: sprintf(temp, "S%d ", i + 1); break;
                // S 表示手动贪睡态（Si）
                case ST_W: sprintf(temp, "W%d ", i + 1); break;
                // W 表示自动等待/无人操作贪睡态（Wi）
                default:   temp[0] = '\0'; break;
                // 其它状态不输出（置空 temp，避免拼接垃圾内容）
            }
            strcat(out_buf, temp);
            // 将本路闹钟片段拼接到输出缓冲区末尾，形成整行显示内容
        }
    }
}
