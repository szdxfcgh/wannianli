/*******************************************************
 * @File:            Timer.c
 * @Author:          Gemini (AI Collaborator)
 * @Version:         V1.1.0
 * @Date:            2026-01-22
 * @Description:     系统核心节拍发生器与任务调度中心。
 * 负责配置通用定时器 TIM2 产生周期性硬件中断，
 * 为信号发生器模块提供高精度的采样与发波节拍。
 * @Modification:    
 * 1. [2026-01-22] 优化 NVIC 抢占优先级，确保波形合成实时性。
 * 2. [2026-01-22] 接入 Generator_1ms_Callback 实现 MATLAB 通讯。
 * 3. [2026-01-22] 修正 ARR 周期，实测中断节拍为 $3ms$。
 * @Hardware:        STM32F103C8T6 (Internal PLL @ $72MHz$)
 * @Peripheral:      TIM2 (General Purpose Timer), NVIC
 * @Notes:           该模块是整个系统的“心脏”，任何在此中断中的延时操作都会导致
 * 正弦波频率偏移或 UI 刷新卡顿。
 *******************************************************/
#include "stm32f10x.h"
#include "Timer.h"
#include "generator.h"
#include "calendar_app.h" 

extern AppMode_t current_mode;
// 外部引用：声明定义在 calendar_app.c 中的系统级全局模式变量。
// 逻辑中枢：作为整机有限状态机（FSM）的“指挥棒”，决定中断服务函数与主循环的任务流向。
// 线程安全：建议仅在主任务或高优先级中断中修改，其余模块仅执行“只读”判定。

/*******************************************************
 * @Function:      void Timer2_Init(void)
 * @Description:   配置 TIM2 通用定时器，产生固定的时间基准（当前配置为 3ms）用于波形调度。
 * @Calls:         RCC_APB1PeriphClockCmd, TIM_TimeBaseInit, TIM_ITConfig, NVIC_Init, TIM_Cmd
 * @CalledBy:      main (系统初始化阶段)
 * @TableAccessed: 无
 * @TableUpdated:  TIM2 硬件寄存器, NVIC 寄存器
 * @Input:         无
 * @Output:        开启 TIM2 中断，每 3ms 触发一次中断服务程序
 * @Return:        无
 * @Others:        计算公式：$T = \frac{(PSC+1) \times (ARR+1)}{T_{clk}} = \frac{7200 \times 30}{72,000,000} = 0.003s$。
 *******************************************************/
void Timer2_Init(void) {
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE); 
    // 时钟使能：开启 TIM2 的外设时钟，该外设挂载在低速总线 APB1 上
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    // 变量声明：初始化时基配置结构体变量
    TIM_TimeBaseStructure.TIM_Period = 30 - 1;       
    // 周期设置：自动重装载寄存器 (ARR) 设为 29，对应 30 个计数节拍
    TIM_TimeBaseStructure.TIM_Prescaler = 7200 - 1;  
    // 分频设置：预分频器 (PSC) 设为 7199，产生 $10kHz$ 的内部计数频率
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    // 采样滤波：设置时钟分割因子为 1，不进行额外的输入滤波分频
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    // 模式选择：配置为向上计数模式
    TIM_TimeBaseInit(TIM2, &TIM_TimeBaseStructure);
    // 硬件写入：将上述配置写入 TIM2 的时基单元寄存器
    TIM_ITConfig(TIM2, TIM_IT_Update, ENABLE); 
    // 中断配置：使能定时器更新 (Update) 中断，允许在计数溢出时触发中断
    NVIC_InitTypeDef NVIC_InitStructure;
    // 变量声明：中断向量嵌套控制器初始化结构体
    NVIC_InitStructure.NVIC_IRQChannel = TIM2_IRQn;
    // 通道选择：指定中断目标为 TIM2 全局中断
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0; 
    // 抢占优先级：设置为最高优先级 0，确保波形生成的实时性不受其他任务干扰
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
    // 响应优先级：子优先级设为 1
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    // 通道使能：在 NVIC 中激活该中断线路
    NVIC_Init(&NVIC_InitStructure);
    // 硬件写入：应用 NVIC 配置
    TIM_Cmd(TIM2, ENABLE); 
    // 模块使能：正式启动 TIM2 计数器开始计时
}

/*******************************************************
 * @Function:      void TIM2_IRQHandler(void)
 * @Description:   TIM2 中断服务程序：协调信号采集、串口通讯以及 DAC 波形合成。
 * @Calls:         TIM_GetITStatus, TIM_ClearITPendingBit, Generator_1ms_Callback, Update_Sine_Wave_Logic
 * @CalledBy:      硬件中断向量触发
 * @TableAccessed: current_mode (当前系统全局运行模式)
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        触发 ADC 采样及波形步进更新
 * @Return:        无
 * @Others:        虽然名为 1ms_Callback，但实际受此中断节拍限制，每 3ms 执行一次。
 *******************************************************/
void TIM2_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM2, TIM_IT_Update) != RESET)
    // 状态判定：检查是否为 TIM2 的更新中断触发，排除其他异常标志位干扰
    {
        TIM_ClearITPendingBit(TIM2, TIM_IT_Update); 
        // 标志清除：立即手动清除中断挂起位，防止因标志位未复位导致的重复进入

        Generator_1ms_Callback(); 
        // 任务分发：执行核心采样与 MATLAB 串口数据同步任务（实际周期为 $3ms$）

        if (current_mode == MODE_GEN_SINE) 
        // 模式判定：若当前系统处于正弦波发生模式，则驱动 DAC 输出
        {
            Update_Sine_Wave_Logic(); 
            // 逻辑执行：步进查表并更新 MCP4725 模拟电压，合成平滑正弦波形
        }
    }
}
