/*******************************************************
 * @Filename:    calendar_app.c
 * @Author:      莫丰源 李嘉兴
 * @Version:     1.10
 * @Date:        2026-01-19
 * @Description: 
 * 1. 万年历系统核心应用层，实现基于状态机的多界面切换逻辑；
 * 2. 采用双层节拍调度：10ms 级实时按键与数据采集，100ms 级 UI 渲染与闹钟逻辑；
 * 3. 核心集成：DS1302 时间管理、4路独立闹钟优先级调度、DHT11 环境监测及信号发生器渲染；
 * 4. 包含完善的息屏/唤醒管理逻辑及显存残留清理机制。
 * @History:
 * @ReviseAuthor: 莫丰源 李嘉兴
 * @ReviseDate:   2026-01-18 23:30:00
 * @Modification: 
 * 1. 优化任务权重，确保波形数据在 10ms 周期内优先处理；
 * 2. 修正 Show_Clock_Interface 秒刷新判定，解决 LCD 增量刷新时的闪烁问题。
 *******************************************************/

/* ============================ 头文件包含 ============================ */
#include "calendar_app.h"
#include "alarm.h"
#include "ds1302.h"
#include "lcd12864.h"
#include "keypad.h"
#include "led.h"
#include "Delay.h"
#include "stdio.h"
#include "env_monitor.h"
#include "Voice.h"
#include <string.h>
#include "Serial.h"
#include "generator.h"
/* ============================ 类型定义 ============================ */

// 应用层状态机模式枚举（用于 switch 分发不同界面与按键语义）

/* ============================ 静态/全局变量 ============================ */
 AppMode_t current_mode = MODE_CLOCK;
// 当前应用工作模式（默认上电进入主时钟界面）
static DS1302_Time t;
// DS1302 时间缓存结构体（存放当前时间或待设置时间）
static char buf[32];
// LCD 显示字符串拼接缓冲区（用于 sprintf 输出到屏幕）
static uint8_t set_idx = 0;
// 调时模式字段索引（0年 1月 2日 3时 4分 5秒）
static uint8_t alarm_sel = 0;
// 闹钟设置模式：当前选择的闹钟路数索引（0~3 对应 4 路闹钟）
static uint8_t alarm_fld = 0;
// 闹钟设置模式：当前编辑字段（0小时 1分钟 2开关）
static uint8_t is_counting = 0;
// 倒计时运行标志（1=正在倒计时运行，0=未运行）
static uint8_t mode_changed = 1;
// 界面切换标志位（1=刚切换界面需要强制刷新，0=正常增量刷新）
static int32_t cd_sec = 0;
// 倒计时剩余秒数（倒计时运行时每秒递减）
static uint8_t env_show_type = SHOW_TEMP;
// 温湿度曲线显示类型（SHOW_TEMP=温度曲线，SHOW_HUMI=湿度曲线）
uint8_t is_lcd_off = 0;    // 息屏状态标志位
/* ============================ 私有函数声明 ============================ */
static void Show_Clock_Interface(void);
// 主时钟界面显示函数（按秒刷新，叠加倒计时显示）
static void Show_Setting_Interface(void);
// 调时界面显示函数（显示时间并给出字段光标提示）
static void Show_Countdown_Interface(void);
// 倒计时设置界面显示函数（显示当前设定的倒计时秒数）
static void Show_Alarm_Set_Interface(void);
// 闹钟设置界面显示函数（显示所选闹钟参数与光标位置）
static void Handle_Key_Event(uint8_t key);
// 按键处理函数（按当前模式解释键值并执行对应操作）
static void Show_Sine_Interface(void);
static void Show_Square_Interface(void); 

/*******************************************************
 * @Function:      static uint8_t Get_Max_Day(uint16_t year, uint8_t month)
 * @Description:   判定特定年份下某个月份的最大天数（含精密闰年判定）。
 * @Calls:         无
 * @CalledBy:      Handle_Key_Event
 * Is_Month_Allowed
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         uint16_t year: 待判定的完整年份（如 2026）
 * uint8_t month: 待判定的月份索引（1-12）
 * @Output:        无
 * @Return:        uint8_t: 该月拥有的最大天数（28、29、30 或 31）
 * @Others:        闰年规则：四年一闰，百年不闰，四百年再闰
 *******************************************************/
static uint8_t Get_Max_Day(uint16_t year, uint8_t month)
{
    
    if (month == 1 || month == 3 || month == 5 || month == 7 || 
        month == 8 || month == 10 || month == 12) return 31;
		 // 1, 3, 5, 7, 8, 10, 12月31天
        if (month == 4 || month == 6 || month == 9 || month == 11) return 30;
     // 4, 6, 9, 11月30天
        if (month == 2) // 2月判定
    {
        // 闰年规则：四年一闰，百年不闰，四百年再闰
        if ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) 
            return 29;
        else 
            return 28;
    }
    return 31;
}

/*******************************************************
 * @Function:      static uint8_t Is_Month_Allowed(uint16_t year, uint8_t month, uint8_t day)
 * @Description:   判定在当前的“日”背景下，目标“月”是否合法。
 * @Calls:         Get_Max_Day
 * @CalledBy:      Handle_Key_Event
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         uint16_t year: 待判定年份
 * uint8_t month: 目标切换月份
 * uint8_t day: 当前锁定的日期数值
 * @Output:        无
 * @Return:        uint8_t: 1 = 合法（该月装得下此日），0 = 非法
 * @Others:        用于调时模式下切换月份时的逻辑保护
 *******************************************************/
static uint8_t Is_Month_Allowed(uint16_t year, uint8_t month, uint8_t day)
{
    if (day <= Get_Max_Day(year, month)) 
    // 调用天数查询函数，判定当前日期是否在目标月份的最大允许范围内
    {
        return 1;
        // 日期在该月上限之内，判定为合法跳转
    }

    return 0;
    // 日期超出目标月份最大天数（如 31 日跳转至 2 月），判定为非法
}

/*******************************************************
 * @Function:      void Calendar_App_Init(void)
 * @Description:   初始化应用层各子模块硬件外设与逻辑参数。
 * @Calls:         LED_Init, DS1302_Init, LCD12864_Init, Keypad_Init, 
 * Alarm_Init, Env_Init, LCD12864_Clear
 * @CalledBy:      main
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        初始化硬件 GPIO 及软件状态机
 * @Return:        无
 * @Others:        顺序初始化确保底层驱动优先于界面显示
 *******************************************************/
void Calendar_App_Init(void)
{
    LED_Init();
    // 初始化 LED 指示灯外设，配置 GPIO 模式用于状态提示
    DS1302_Init();
    // 初始化 DS1302 时钟芯片通讯接口，准备进行实时时间读写
    LCD12864_Init();
    // 初始化 LCD12864 液晶屏显示参数及串行通讯引脚
    Keypad_Init();
    // 初始化 4x4 矩阵键盘 GPIO，配置列输出与行输入上拉模式
    Alarm_Init();
    // 初始化闹钟控制模块逻辑，清空响铃标志位与状态记录
    Env_Init();
    // 执行环境监测模块初始化，包含 DHT11 配置与绘图显存预填
    LCD12864_Clear();
    // 调用文本清屏指令，擦除 DDRAM 显存以确保上电界面纯净
}

/*******************************************************
 * @Function:      void Calendar_App_Task(void)
 * @Description:   应用层核心任务调度器，采用双层节拍机制处理交互与渲染。
 * @Calls:         Keypad_Scan, Handle_Key_Event, Alarm_IsRinging, Alarm_Stop, 
 * LCD12864_Clear_GDRAM, Alarm_Snooze, DS1302_GetTime, Alarm_Check, 
 * LCD12864_SetSleep, Env_Update_Data, LCD12864_ShowString, 
 * u32 __2sprintf(char*, const char*, ...), Delay_ms, 
 * Generator_GetRealVolt, Env_Update_Voltage, double __aeabi_f2d(float), 
 * int __2printf(const char*, ...), Show_Clock_Interface, 
 * Show_Setting_Interface, Show_Countdown_Interface, 
 * Show_Alarm_Set_Interface, Env_Draw_Interface, 
 * Show_Sine_Interface, Show_Square_Interface
 * @CalledBy:      main
 * @TableAccessed: alarms[], t, current_mode, env_show_type, ringing_idx
 * @TableUpdated:  slow_task_count, env_bg_tick, is_lcd_off, mode_changed
 * @Input:         无
 * @Output:        LCD 屏幕显示输出与串口数据流输出
 * @Return:        无
 * @Others:        高频任务 10ms (交互)，慢速任务 100ms (逻辑/UI)
 *******************************************************/
void Calendar_App_Task(void)
{
    static uint8_t slow_task_count = 0;
    // 静态变量：用于慢速任务分频计数（10ms 循环步进）
    static uint16_t env_bg_tick = 0;
    // 静态变量：用于降频处理环境数据采集（约 1.5s 周期）

    /* --- 1. 交互层 (处理按键) --- */
    uint8_t key = Keypad_Scan(); 
    // 高频扫描：每 10ms 实时捕捉矩阵键盘的物理键值输入
    if (key != 0) 
    // 逻辑判定：检测到当前有按键按下
    {
        Handle_Key_Event(key); 
        // 模式分发：根据当前状态机模式解析并执行按键语义
        if (Alarm_IsRinging()) 
        // 响铃判定：检查当前是否有闹钟正在触发
        {
            if (key == 2) 
            // K2 键按下：执行停止闹钟指令
            { 
                Alarm_Stop(); 
                // 调用闹钟模块：停止响铃并重置状态
                LCD12864_Clear_GDRAM(); 
                // 显存清理：彻底抹除屏幕上的波形残影或文字
                mode_changed = 1; 
                // 标记界面切换：强制下一次 UI 渲染进行全屏重绘
            }
            else if(key == 3) 
            // K3 键按下：执行贪睡模式指令
            { 
                Alarm_Snooze(); 
                // 调用闹钟模块：进入贪睡计时逻辑
                LCD12864_Clear_GDRAM(); 
                // 显存清理：清理屏幕防止界面叠影
                mode_changed = 1; 
                // 标记重绘标志位
            }
        }
    }

    /* --- 2. 后台逻辑层 (时间与闹钟检测) --- */
    if (++slow_task_count >= 33) 
    // 慢速节拍控制：约每 100ms 进入一次逻辑处理块
    {
        slow_task_count = 0;
        // 复位分频计数器
        
        if (current_mode == MODE_CLOCK || current_mode == MODE_SLEEP) {
            DS1302_GetTime(&t); 
        } 
        // 硬件同步：从 DS1302 芯片读取最新的实时时间到结构体
        
        Alarm_Check(&t); 
        // 闹钟检索：对比当前时间与设定时间，判断是否响铃

        if (Alarm_IsRinging() && is_lcd_off) 
        // 自动唤醒逻辑：若响铃时处于息屏状态则强制点亮屏幕
        {
            is_lcd_off = 0;
            // 复位息屏标志位
            LCD12864_SetSleep(0); 
            // 调用驱动：向 LCD 发送唤醒指令并点亮背光
            LCD12864_Clear_GDRAM(); 
            // 响起瞬间清理全屏显存，保证闹钟界面整洁
            mode_changed = 1;
            // 标记界面强制重绘
        }

        if (++env_bg_tick >= 15) 
        // 降频采集：每 15 次慢任务执行（约 1.5s）读取一次 DHT11
        {
            Env_Update_Data();
            // 环境采集：读取 DHT11 温湿度并推入历史数组
            env_bg_tick = 0;
            // 复位环境节拍计数器
        }
    }

    /* --- 3. 【最高优先级渲染】 闹钟界面拦截 --- */
    if (Alarm_IsRinging()) 
    // 界面劫持逻辑：只要闹钟在响，强制覆盖所有常规 UI 分支
    {
        LCD12864_ShowString(1, 0, "!! ALARM !!");
        // 行 0：显示闹钟警示标题
        sprintf(buf, "No.%d %02d:%02d", ringing_idx + 1, alarms[ringing_idx].hour, alarms[ringing_idx].minute);
        // 格式化：拼接当前触发的闹钟编号与设定时间
        LCD12864_ShowString(0, 1, buf);
        // 行 1：显示闹钟详细信息
        LCD12864_ShowString(0, 2, "K2:STOP K3:SNOZ");
        // 行 2：显示当前交互按键提示
        
        Delay_ms(3);
        // 微小延时：保证 LCD 串行通讯稳定
        return; 
        // 优先级拦截：直接退出函数，不执行常规界面渲染
    }

    /* --- 4. 普通渲染层 --- */
    if (is_lcd_off) 
    // 节能判定：若处于息屏状态则直接跳过渲染层
    {
        Delay_ms(3); 
        // 保持循环周期基本恒定
        return; 
        // 退出任务函数
    }

    if (current_mode == MODE_GEN_SQUARE) 
    // 信号逻辑：在方波模式下执行实时电压反馈与上位机通讯
    {
        float v_real = Generator_GetRealVolt();
        // 获取电压：从 ADC 模块读取经过处理的实时反馈电压值
        Env_Update_Voltage(v_real);
        // 更新历史：将电压点推入绘图缓冲区
        printf("Q:%.2f\r\n", v_real); 
        // 串口上报：将电压数据以协议格式发送给上位机 Matlab
    }

    switch (current_mode) 
    // 状态机分发：根据当前模式调用不同的 UI 渲染子函数
    {
        case MODE_CLOCK:      Show_Clock_Interface();     break;
        // 时钟模式：显示万年历、倒计时及闹钟图标
        case MODE_SET_TIME:   Show_Setting_Interface();   break;
        // 调时模式：显示时间参数并绘制移动光标
        case MODE_COUNTDOWN:  Show_Countdown_Interface(); break;
        // 倒计时设置：显示预设时间
        case MODE_SET_ALARM:  Show_Alarm_Set_Interface(); break;
        // 闹钟设置：显示路数选择与开关状态
        case MODE_ENV_TRACE:  Env_Draw_Interface(env_show_type); break;
        // 环境监测：绘制温湿度历史曲线图
        case MODE_GEN_SINE:   Show_Sine_Interface();      break;
        // 正弦波模式：界面渲染逻辑
        case MODE_GEN_SQUARE: Show_Square_Interface();    break;
        // 方波模式：界面渲染逻辑
        default:              break;
    }

    Delay_ms(3); 
    // 节拍维持：完成任务后进行微小延时，确保主循环调度周期稳定
}

/*******************************************************
 * @Function:      static void Show_Clock_Interface(void)
 * @Description:   主时钟界面显示逻辑，包含时间日期刷新、倒计时维护及闹钟状态监控。
 * @Calls:         u32 __2sprintf(char*, const char*, ...), 
 * void LCD12864_ShowString(u8 x, u8 y, char *str), 
 * void LED_Blink(u8 times), 
 * void Update_Alarm_Status_Line(char *buf)
 * @CalledBy:      Calendar_App_Task
 * @TableAccessed: t, mode_changed, is_counting, cd_sec
 * @TableUpdated:  last_sec (静态), mode_changed, tick (静态), cd_sec, is_counting
 * @Input:         无
 * @Output:        LCD12864 全屏文本渲染
 * @Return:        无
 * @Others:        采用增量刷新技术，仅在秒跳变时触发重绘以消除闪烁
 *******************************************************/
static void Show_Clock_Interface(void)
{
    static uint8_t last_sec = 255;
    // 静态变量：存储上一次刷新的秒数值，初始设为非法值确保首次进入必刷新

    if (mode_changed || t.second != last_sec)
    // 逻辑判定：若处于模式切换瞬间或实时秒数发生跳变，则执行屏幕更新
    {
        sprintf(buf, "20%02d年%02d月%02d日", t.year, t.month, t.day);
        // 格式化：拼接当前年份（含20前缀）、月份与日期字符串
        LCD12864_ShowString(0, 0, buf);
        // 屏幕渲染：在 LCD 第 1 行起始位置显示日期信息

        sprintf(buf, "%02d时%02d分%02d秒", t.hour, t.minute, t.second);
        // 格式化：拼接当前小时、分钟与秒钟字符串
        LCD12864_ShowString(1, 1, buf);
        // 屏幕渲染：在 LCD 第 2 行缩进 1 字符位置显示时间信息

        last_sec = t.second;
        // 状态同步：更新旧秒值缓存，用于下一次循环的跳变判定
        mode_changed = 0;
        // 标志位复位：清除界面切换标记，进入稳定的秒增量刷新状态
    }

    if(is_counting)
    // 状态检查：判定系统当前是否正处于倒计时运行状态
    {
        static uint16_t tick = 0;
        // 静态变量：软件节拍计数器，用于将 100ms 任务周期累加为秒
        if(++tick >= 333)
        // 逻辑判定：当累加满 10 次 100ms 周期（即到达 1 秒间隔）
        {
            if(cd_sec > 0) cd_sec--;
            // 数值维护：若剩余秒数尚未归零，则执行递减操作
            tick = 0;
            // 节拍重置：清零计数器，开始下一秒的累加周期
        }

        if(cd_sec <= 0)
        // 边界判定：检测倒计时数值是否已耗尽归零
        {
            is_counting = 0;
            // 状态变更：强制停止倒计时逻辑
            LED_Blink(5);
            // 硬件反馈：触发 LED 快速闪烁 5 次，作为到时提醒
        }

        sprintf(buf, "Timer:%3ds", cd_sec);
        // 格式化：拼接倒计时剩余秒数，采用 3 位固定宽度占位
        LCD12864_ShowString(0, 3, buf);
        // 屏幕渲染：在 LCD 第 4 行显示实时倒计时数值
    }
    else
    // 闲置分支：当前未启动倒计时功能
    {
        LCD12864_ShowString(0, 3, "                ");
        // 屏幕清理：用 16 个半角空格强制覆盖第 4 行，清除历史残影
    }

    char alarm_msg[20]; 
    // 局部变量：定义临时缓冲区用于存储从闹钟模块获取的状态行字符
    Update_Alarm_Status_Line(alarm_msg); 
    // 数据交互：调用闹钟模块接口，获取当前 4 路闹钟的运行状态缩写

    LCD12864_ShowString(0, 2, "                "); 
    // 屏幕清理：在重绘前先清空第 3 行，防止不同长度状态字符重叠
    LCD12864_ShowString(0, 2, alarm_msg);
    // 屏幕渲染：在 LCD 第 3 行显示最新的闹钟状态信息（如 A1 S2 等）
}

/*******************************************************
 * @Function:      static void Show_Setting_Interface(void)
 * @Description:   时间调整界面显示函数，负责渲染日期时间参数并绘制交互光标。
 * @Calls:         u32 __2sprintf(char*, const char*, ...), 
 * void LCD12864_ShowString(u8 x, u8 y, char *str)
 * @CalledBy:      Calendar_App_Task
 * @TableAccessed: t, set_idx
 * @TableUpdated:  buf
 * @Input:         无
 * @Output:        LCD12864 第 0 至 3 行文本渲染输出
 * @Return:        无
 * @Others:        利用常量数组映射实现光标随字段选择动态平移
 *******************************************************/
static void Show_Setting_Interface(void)
{
    LCD12864_ShowString(0, 0, "TIME SET");
    // 屏幕渲染：在 LCD 第 1 行起始位置显示“TIME SET”模式标题

    sprintf(buf, "20%02d-%02d-%02d", t.year, t.month, t.day);
    // 格式化：拼接待设置的日期字符串，年份通过 20 前缀补全为四位

    LCD12864_ShowString(0, 1, buf);
    // 屏幕渲染：在 LCD 第 2 行显示格式化后的 YYYY-MM-DD 日期

    sprintf(buf, "%02d:%02d:%02d", t.hour, t.minute, t.second);
    // 格式化：拼接待设置的时间字符串，采用标准时分秒冒号分隔格式

    LCD12864_ShowString(0, 2, buf);
    // 屏幕渲染：在 LCD 第 3 行显示格式化后的 HH:MM:SS 时间

    LCD12864_ShowString(0, 3, "                ");
    // 屏幕清理：在第 4 行绘制 16 个半角空格，彻底清除上一位置的光标残留

    const uint8_t pos[] = {2, 5, 8, 0, 3, 6};
    // 常量定义：建立字段索引 set_idx 与光标在屏幕横坐标列位置的映射关系

    LCD12864_ShowString(pos[set_idx], 3, "^^");
    // 光标绘制：根据当前选择的字段索引，在对应位置下方绘制“^^”编辑光标
}

/*******************************************************
 * @Function:      static void Show_Alarm_Set_Interface(void)
 * @Description:   闹钟设置界面显示函数，负责在屏幕上呈现指定闹钟的参数与编辑光标。
 * @Calls:         u32 __2sprintf(char*, const char*, ...), 
 * void LCD12864_ShowString(u8 x, u8 y, char *str)
 * @CalledBy:      Calendar_App_Task
 * @TableAccessed: alarms[] (闹钟结构体数组), alarm_sel (当前选择索引), 
 * alarm_fld (编辑字段索引)
 * @TableUpdated:  buf
 * @Input:         无
 * @Output:        LCD12864 第 0 至 2 行文本渲染输出
 * @Return:        无
 * @Others:        由慢速任务节拍驱动，确保数值修改时界面的即时反馈
 *******************************************************/
static void Show_Alarm_Set_Interface(void)
{
    sprintf(buf, "ALARM %d", alarm_sel + 1);
    // 逻辑处理：拼接闹钟标题字符串，将 0-3 的数组索引转换为用户直观的 1-4 编号
    LCD12864_ShowString(0, 0, buf);
    // 屏幕渲染：在 LCD 第 1 行 (Line 0) 起始位置绘制闹钟标题
    sprintf(buf, "%02d:%02d %s",
            alarms[alarm_sel].hour,
            alarms[alarm_sel].minute,
            alarms[alarm_sel].is_on ? "ON " : "OFF");
    // 逻辑处理：拼接闹钟时间参数，并利用三目运算符将布尔使能标志转换为 ON/OFF 字符串
    LCD12864_ShowString(0, 1, buf);
    // 屏幕渲染：在 LCD 第 2 行 (Line 1) 显示当前闹钟的小时、分钟及开关状态
    LCD12864_ShowString(0, 2, "                ");
    // 屏幕清理：在重绘光标前用 16 个半角空格清空第 3 行，彻底消除光标移动残影
    if(alarm_fld==0) LCD12864_ShowString(0, 2, "^^");
    // 条件判定：若当前编辑字段为“小时” (Index 0)，则在小时数值下方绘制对齐光标
    else if(alarm_fld==1) LCD12864_ShowString(3, 2, "^^");
    // 条件判定：若当前编辑字段为“分钟” (Index 1)，则在分钟数值下方绘制对齐光标
    else LCD12864_ShowString(6, 2, "^^");
    // 默认分支：当前编辑字段为“开关” (Index 2)，在 ON/OFF 字符下方绘制对齐光标
}

/*******************************************************
 * @Function:      static void Handle_Key_Event(uint8_t key)
 * @Description:   按键事件处理函数，作为应用层状态机的输入转换层，根据模式解析键值语义。
 * @Calls:         void GPIO_SetBits(GPIO_TypeDef*, u16);
 * void LCD12864_WriteCmd(u8);
 * void LCD12864_Clear(void);
 * void LCD12864_Clear_GDRAM(void);
 * void GPIO_ResetBits(GPIO_TypeDef*, u16);
 * void Generator_SetMode(u8);
 * void LED_Blink(u8);
 * void Voice_AnnounceTime(u16, u8, u8, u8, u8);
 * void DS1302_GetTime(DS1302_Time*);
 * u8 Is_Month_Allowed(u16, u8, u8);
 * u8 Get_Max_Day(u16, u8);
 * void DS1302_SetTime(DS1302_Time*);
 * @CalledBy:      void Calendar_App_Task(void)
 * @TableAccessed: alarms[] (闹钟参数数组), current_mode (当前模式), t (时间结构体)
 * @TableUpdated:  current_mode, set_idx, alarm_sel, alarm_fld, is_counting, cd_sec, 
 * env_show_type, mode_changed, is_lcd_off
 * @Input:         uint8_t key: 矩阵键盘扫描返回的物理键值（1 ~ 16）
 * @Output:        无
 * @Return:        无
 * @Others:        同一按键在不同界面功能不同；K16 具有全局最高优先级息屏控制权
 *******************************************************/
static void Handle_Key_Event(uint8_t key)
{
    if (key == 16) 
    // 全局逻辑：判定按下的是否为 K16 功能键
    {
        if (is_lcd_off == 0) 
        // 状态分支：当前处于亮屏状态，准备进入息屏
        {
            is_lcd_off = 1;
            // 更新标志：置位息屏状态标志位
            LCD12864_WriteCmd(0x08); 
            // 硬件控制：向 LCD 发送关闭显示指令
            GPIO_ResetBits(GPIOA, GPIO_Pin_11); 
            // 硬件控制：拉低 PA11 截止三极管，关闭屏幕背光
            current_mode = MODE_SLEEP; 
            // 模式切换：将系统状态机切入睡眠模式
        }
        else 
        // 状态分支：当前处于息屏状态，准备执行唤醒
        {
            is_lcd_off = 0;
            // 更新标志：复位息屏状态标志位
            GPIO_SetBits(GPIOA, GPIO_Pin_11); 
            // 硬件控制：拉高 PA11 导通三极管，点亮屏幕背光
            LCD12864_WriteCmd(0x0C); 
            // 硬件控制：向 LCD 发送开启显示指令
            
            LCD12864_Clear(); 
            // 显存清理：彻底清除 DDRAM 文本残影
            LCD12864_Clear_GDRAM(); 
            // 显存清理：清除绘图层乱码点阵，确保唤醒界面干净
            
            current_mode = MODE_CLOCK; 
            // 模式还原：唤醒后默认重置回主时钟界面
            mode_changed = 1; 
            // 渲染控制：强制触发一次全屏重绘
        }
        return; 
        // 流程拦截：处理完全局 K16 逻辑后直接退出，屏蔽后续模式逻辑
    }

    if (is_lcd_off) return;
    // 权限校验：若处于息屏状态，屏蔽 K16 以外的所有按键响应

    switch (current_mode)
    // 状态分发：依据当前模式解释具体的按键业务语义
    {
        case MODE_SLEEP:
        // 睡眠模式分支：处理唤醒逻辑
            if (key == 16) 
            // 判定 K16：执行唤醒屏幕动作
            {
                current_mode = MODE_CLOCK;
                // 切换至主时钟模式
                is_lcd_off = 0; 
                // 复位状态位
                LCD12864_SetSleep(0); 
                // 调用驱动：执行开指令并开启背光
                
                LCD12864_Clear();
                // 清除文本显示缓存
                LCD12864_Clear_GDRAM();
                // 清除图形显示缓存
                mode_changed = 1; 
                // 标记界面需要强制刷新
            }
            return;
            // 退出分支

        case MODE_CLOCK:
        // 主时钟界面分支：处理模式入口及报时
            if (key == 1)
            // K1 按下：进入时间设定模式
            {
                current_mode = MODE_SET_TIME;
                // 切换模式
                set_idx = 0;
                // 字段重置：默认从“年”字段开始编辑
                LCD12864_Clear();
                // 清屏准备新 UI
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 5)
            // K5 按下：进入倒计时设置界面
            {
                current_mode = MODE_COUNTDOWN;
                // 切换模式
                is_counting = 0;
                // 逻辑重置：设置期间强制停止后台运行
                cd_sec = 60;
                // 参数预置：默认显示 60 秒倒计时
                LCD12864_Clear();
                // 清屏
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 6) 
            // K6 按下：切换至正弦波产生模式
            {
                current_mode = MODE_GEN_SINE; 
                // 切换模式
                mode_changed = 1; 
                // 标记强制刷新
                LCD12864_Clear(); 
                // 清屏
            }

            if (key == 7) 
            // K7 按下：切换至方波产生模式
            {
                current_mode = MODE_GEN_SQUARE;
                // 切换模式
                Generator_SetMode(WAVE_SQUARE); 
                // 硬件驱动：开启 PWM 与 DAC 方波输出逻辑
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 9)
            // K9 按下：进入闹钟管理界面
            {
                current_mode = MODE_SET_ALARM;
                // 切换模式
                alarm_sel = 0;
                // 字段重置：默认选择第 1 路闹钟
                alarm_fld = 0;
                // 字段重置：默认编辑小时位
                LCD12864_Clear();
                // 清屏
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 10)
            // K10 按下：进入环境曲线追踪界面
            {
                current_mode = MODE_ENV_TRACE;
                // 切换模式
                LCD12864_Clear();
                // 深度清屏：防止字符干扰曲线显示
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 11)
            // K11 按下：执行语音时间播报
            {
                LED_Blink(2);
                // 硬件交互：闪烁 2 次作为播报启动提示
                Voice_AnnounceTime(t.year + 2000, t.month, t.day, t.hour, t.minute);
                // 硬件驱动：通过串口发送语音指令拼接
            }
            break;

        case MODE_SET_ALARM:
        // 闹钟配置界面分支
            if (key == 1)
            // K1 按下：循环切换当前编辑字段（时->分->开关）
            {
                alarm_fld = (alarm_fld + 1) % 3;
                // 逻辑计算：字段索引 0,1,2 循环
            }

            if (key == 2|| key == 3)
            // 判定调整键：按下 K2(+) 或 K3(-)
            {
                if (key == 2) 
                // 加法逻辑处理
                {
                    if (alarm_fld == 0) alarms[alarm_sel].hour = (alarms[alarm_sel].hour + 1) % 24;
                    // 小时递增：0-23 循环
                    if (alarm_fld == 1) alarms[alarm_sel].minute = (alarms[alarm_sel].minute + 1) % 60;
                    // 分钟递增：0-59 循环
                    if (alarm_fld == 2) alarms[alarm_sel].is_on = 1;
                    // 使能设定：开启当前闹钟路数
                }
                else if (key == 3) 
                // 减法逻辑处理
                {
                    if (alarm_fld == 0) alarms[alarm_sel].hour = (alarms[alarm_sel].hour == 0) ? 23 : (alarms[alarm_sel].hour - 1);
                    // 小时递减：下限 0 回绕至 23
                    if (alarm_fld == 1) alarms[alarm_sel].minute = (alarms[alarm_sel].minute == 0) ? 59 : (alarms[alarm_sel].minute - 1);
                    // 分钟递减：下限 0 回绕至 59
                    if (alarm_fld == 2) alarms[alarm_sel].is_on = 0;
                    // 使能设定：关闭当前闹钟路数
                }

                if (alarms[alarm_sel].is_on) 
                // 联动逻辑：若闹钟被开启，则同步重置状态
                {
                    alarms[alarm_sel].status = ST_A;     
                    // 状态重归：恢复为待触发状态
                    alarms[alarm_sel].is_snoozing = 0;   
                    // 标记清除：取消可能的贪睡挂起
                    
                    DS1302_Time t_now;
                    // 定义临时变量获取当前物理时间
                    DS1302_GetTime(&t_now);
                    // 同步时间
                    uint32_t now = (uint32_t)t_now.hour * 3600 + (uint32_t)t_now.minute * 60 + t_now.second;
                    // 时间换算：计算当前总秒数基准
                    alarms[alarm_sel].next_trigger_sec = now + 1; 
                    // 安全机制：设置安全触发防线，防止瞬间误响铃
                }
                else 
                // 联动逻辑：若闹钟被关闭，则彻底注销
                {
                    alarms[alarm_sel].status = ST_NONE;  
                    // 状态置空：不再参与后台轮询
                    alarms[alarm_sel].is_snoozing = 0;
                    // 标记重置
                }
            }

            if (key == 4)
            // K4 按下：退出闹钟设置返回主界面
            {
                current_mode = MODE_CLOCK;
                // 模式回退
                LCD12864_Clear();
                // 清屏
                mode_changed = 1;
                // 标记强制刷新
            }

            if (key == 13)
            // K13 按下：切换待设置的闹钟通道 (1-4)
            {
                alarm_sel = (alarm_sel + 1) % 4;
                // 索引轮转
            }
            break;

        case MODE_SET_TIME:
        // 时间调整界面分支
            if (key == 1) 
            // K1 按下：顺序切换年/月/日/时/分/秒字段
            {
                if (++set_idx > 5) set_idx = 0; 
                // 索引 0-5 循环切换
            }

            if (key == 2) 
            // K2 按下：数值增加逻辑
            {
                uint16_t cur_yr = t.year + 2000; 
                // 换算完整年份基准
                
                if (set_idx == 0) 
                // 调整“年”
                {
                    t.year = (t.year + 1) % 100;
                    // 00-99 年循环
                    if (!Is_Month_Allowed(t.year + 2000, t.month, t.day))
                    // 合法性校验：防止闰平年切换导致日期非法
                        t.day = Get_Max_Day(t.year + 2000, t.month);
                        // 逻辑修正：强制降至当月最大天数
                }
                else if (set_idx == 1) 
                // 调整“月”
                {
                    do {
                        t.month = (t.month % 12) + 1;
                        // 1-12 月递增循环
                    } while (!Is_Month_Allowed(cur_yr, t.month, t.day)); 
                    // 自动跳转：避开当前“日”在目标月中不存在的情况
                }
                else if (set_idx == 2) 
                // 调整“日”
                {
                    uint8_t m_day = Get_Max_Day(cur_yr, t.month);
                    // 查询当月上限
                    t.day = (t.day % m_day) + 1;
                    // 1-MaxDay 循环
                }
                else if (set_idx == 3) t.hour = (t.hour + 1) % 24;
                // 调整“时”：0-23 循环
                else if (set_idx == 4) t.minute = (t.minute + 1) % 60;
                // 调整“分”：0-59 循环
                else if (set_idx == 5) t.second = 0;
                // 调整“秒”：按键即清零
            }

            if (key == 3) 
            // K3 按下：数值减少逻辑
            {
                uint16_t cur_yr = t.year + 2000;
                // 年份换算
                
                if (set_idx == 0) 
                // 调整“年”：倒退处理
                {
                    t.year = (t.year == 0) ? 99 : t.year - 1;
                    // 边界回绕
                    if (!Is_Month_Allowed(t.year + 2000, t.month, t.day))
                    // 闰平切换安全检查
                        t.day = Get_Max_Day(t.year + 2000, t.month);
                }
                else if (set_idx == 1) 
                // 调整“月”：反向循环
                {
                    do {
                        t.month = (t.month == 1) ? 12 : t.month - 1;
                        // 回绕逻辑
                    } while (!Is_Month_Allowed(cur_yr, t.month, t.day));
                }
                else if (set_idx == 2) 
                // 调整“日”：反向循环
                {
                    uint8_t m_day = Get_Max_Day(cur_yr, t.month);
                    t.day = (t.day == 1) ? m_day : t.day - 1;
                }
                else if (set_idx == 3) t.hour = (t.hour == 0) ? 23 : t.hour - 1;
                else if (set_idx == 4) t.minute = (t.minute == 0) ? 59 : t.minute - 1;
                else if (set_idx == 5) t.second = 0;
            }

            if (key == 4) 
            // K4 按下：执行保存并返回主界面
            {
                DS1302_SetTime(&t);
                // 硬件写回：将内存中修改后的时间写入 DS1302 寄存器
                current_mode = MODE_CLOCK;
                // 模式回退
                LCD12864_Clear();
                // 清屏
                mode_changed = 1;
                // 标记强制刷新
            }
            break;

        case MODE_COUNTDOWN:
        // 倒计时管理界面分支
            if (key == 1)
            // K1 按下：正式开启倒计时
            {
                is_counting = 1;
                // 置位运行标志
                current_mode = MODE_CLOCK;
                // 返回主时钟界面监控
                LCD12864_Clear();
                // 清屏
                mode_changed = 1;
            }

            if (key == 2)
            // K2 按下：步进增加 10 秒
            {
                cd_sec += 10;
            }

            if (key == 3)
            // K3 按下：步进减少 10 秒
            {
                if (cd_sec > 10) cd_sec -= 10;
                // 范围锁定：防止数值溢出为负
            }

            if (key == 4)
            // K4 按下：放弃设置并回退
            {
                current_mode = MODE_CLOCK;
                LCD12864_Clear();
                mode_changed = 1;
            }
            break;

        case MODE_ENV_TRACE:
        // 环境监测曲线界面分支
            if (key == 4)
            // K4 按下：退出图形模式返回主界面
            {
                current_mode = MODE_CLOCK;
                LCD12864_Clear();
                mode_changed = 1;
            }

            if (key == 11)
            // K11 按下：在温度和湿度曲线之间循环切换
            {
                env_show_type = (env_show_type == SHOW_TEMP) ? SHOW_HUMI : SHOW_TEMP;
                // 数据源切换
            }

            if (key == 16)
            // K16 按下：一键进入深度睡眠模式
            {
                current_mode = MODE_SLEEP;
                LCD12864_Clear();
                mode_changed = 1;
            }
            break;

        case MODE_GEN_SINE:
        // 正弦波产生模式分支
            if (key == 4) 
            // K4 按下：停发信号并退出
            {
                current_mode = MODE_CLOCK;
                Generator_SetMode(WAVE_OFF); 
                // 硬件驱动：切断 DAC 信号输出源
                LCD12864_Clear();
                mode_changed = 1;
            }
            break;

        case MODE_GEN_SQUARE:
        // 方波产生模式分支
            if (key == 4) 
            // K4 按下：停发信号并退出
            {
                current_mode = MODE_CLOCK;
                Generator_SetMode(WAVE_OFF); 
                // 硬件驱动：关闭方波产生逻辑
                LCD12864_Clear();
                mode_changed = 1;
            }
            break;

        default:
            break;
    }
}
/*******************************************************
 * @Function:      static void Show_Countdown_Interface(void)
 * @Description:   倒计时设置界面显示函数，在 LCD12864 上呈现用户预设的倒计时总时长。
 * @Calls:         void LCD12864_ShowString(u8 x, u8 y, char *str);
 * u32 __2sprintf(char *buf, const char *format, ...);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: cd_sec (倒计时设定秒数)
 * @TableUpdated:  buf (全局/静态显示缓冲区)
 * @Input:         无
 * @Output:        LCD12864 第 0 行与第 1 行文本渲染输出
 * @Return:        无
 * @Others:        利用 %03d 格式化确保数值变化时字符位移固定，防止屏幕残影
 *******************************************************/
static void Show_Countdown_Interface(void)
{
    LCD12864_ShowString(0, 0, "TIMER SET");
    // 屏幕渲染：在 LCD 硬件第 1 行 (Line 0) 位置显示倒计时配置模式标题

    sprintf(buf, "%03ds", cd_sec);
    // 逻辑处理：利用编译器内置函数将秒数转换为 3 位固定宽度的格式化字符串

    LCD12864_ShowString(0, 1, buf);
    // 屏幕渲染：在 LCD 硬件第 2 行 (Line 1) 位置呈现格式化后的倒计时数值
}
/*******************************************************
 * @Function:      static void Show_Square_Interface(void)
 * @Description:   方波发生器图形显示函数，负责在屏幕上实时绘制物理反馈电压波形图及数值。
 * @Calls:         void LCD12864_Clear(void);
 * void Env_Clear_Graph(void);
 * void Env_Draw_Interface(uint8_t type);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: mode_changed (模式切换标志位), volt_history (电压历史数据数组)
 * @TableUpdated:  mode_changed (重置切换状态)
 * @Input:         无
 * @Output:        LCD12864 全屏图形刷新与电压数值显示
 * @Return:        无
 * @Others:        采用智能刷新机制，仅在模式切入瞬间清屏以杜绝闪烁
 *******************************************************/
static void Show_Square_Interface(void)
{
    if (mode_changed)
    // 逻辑判定：检查模式切换标志位，判断当前是否为刚进入方波模式的第一个节拍
    {
        LCD12864_Clear();
        // 硬件操作：执行全屏文本显存清理，彻底擦除上一功能界面的文字残影

        Env_Clear_Graph();
        // 显存重置：清空绘图历史数据数组，确保当前模式的波形从干净的画布起始处滑入

        mode_changed = 0;
        // 状态更新：复位模式切换标志位，锁定单次初始化逻辑，防止主循环中频繁清屏产生闪烁
    }

    Env_Draw_Interface(SHOW_VOLT);
    // 核心渲染：调用图形模块统一接口，在屏幕上方呈现电压数值并绘制动态波形折线图
}

/*******************************************************
 * @Function:      static void Show_Sine_Interface(void)
 * @Description:   正弦波发生器图形显示函数，负责在正弦波模式下进行 UI 渲染与波形绘制。
 * @Calls:         void LCD12864_Clear(void);
 * void Env_Clear_Graph(void);
 * void Env_Draw_Interface(uint8_t type);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: mode_changed (模式切换标志位)
 * @TableUpdated:  mode_changed (重置切换状态)
 * @Input:         无
 * @Output:        LCD12864 全屏图形刷新与实时电压波形显示
 * @Return:        无
 * @Others:        利用标志位判定实现单次清屏逻辑，有效防止波形更新时的屏幕闪烁
 *******************************************************/
static void Show_Sine_Interface(void)
{
    if (mode_changed)
    // 逻辑判定：检查模式切换标志位，确保进入正弦波模式时仅执行一次初始化清屏
    {
        LCD12864_Clear();
        // 硬件操作：执行全屏文本显存清理，彻底擦除上一功能界面的文字残留

        Env_Clear_Graph();
        // 逻辑重置：清空绘图历史数据数组，确保波形从屏幕右侧平滑滑入画布

        mode_changed = 0;
        // 状态同步：复位模式切换标志位，锁定显示状态以杜绝后续刷新产生的闪烁
    }

    Env_Draw_Interface(SHOW_VOLT);
    // 核心渲染：调用统一绘图接口，在屏幕上方显示“V: x.xxV”文字并绘制 1-5V 动态波形图
}
