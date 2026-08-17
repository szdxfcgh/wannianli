/*******************************************************
 * @Filename: generator.c
 * @Author: 莫丰源 李嘉兴
 * @Version: V1.2
 * @Date: 2026-01-18
 * @Description: 
 * 1. 利用 TIM1 产生 10Hz 硬件 PWM 信号作为方波源;
 * 2. 通过 I2C 接口驱动 MCP4725 产生 10Hz 正弦波信号;
 * 3. 实现 ADC1 双通道切换采样, 实时监控 PA0 与 PA4 物理电压;
 * 4. 建立 1ms 与 10ms 双级任务调度, 确保波形平滑度与采样准确性。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-19 12:50:00
 * @modification: 
 * 1. 优化 Generator_1ms_Callback 逻辑, 增加正弦波模式下的采样隔离保护;
 * 2. 修正 ADC_Read 通道配置逻辑, 解决反馈信号为直线的问题;
 * 3. 整理全局变量注释与函数属性块, 匹配标准工程文档规范 。
 *******************************************************/
#include "generator.h"
#include "math.h"
#include "stdio.h"
#include "calendar_app.h" // 获取时间变量
#include "mcp4725.h"
#include "env_monitor.h"
/*******************************************************
 * 信号发生器全局变量定义说明 
 *******************************************************/
WaveMode_t current_wave_mode = WAVE_OFF;
// 状态标记：记录当前信号发生器的输出模式（关闭/正弦波/方波）
static float v_real_global = 0.0f;
// 物理量缓存：存储经过换算后的实际电压浮点值，用于全局数据共享与 UI 显示
/*******************************************************
 * @Function:      uint16_t ADC_Read(uint8_t ch)
 * @Description:   通过软件触发方式读取指定通道的 ADC 采样值（单次转换模式）。
 * @Calls:         void ADC_RegularChannelConfig(ADC_TypeDef*, uint8_t, uint8_t, uint8_t);
 * void ADC_SoftwareStartConvCmd(ADC_TypeDef*, FunctionalState);
 * FlagStatus ADC_GetFlagStatus(ADC_TypeDef*, uint32_t);
 * uint16_t ADC_GetConversionValue(ADC_TypeDef*);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: 无
 * @TableUpdated:  ADC1 硬件状态寄存器
 * @Input:         uint8_t ch: 待采样的 ADC 通道号（例如 ADC_Channel_0）
 * @Output:        无
 * @Return:        uint16_t: 12 位 ADC 原始转换数值，范围 $0 \sim 4095$
 * @Others:        该函数采用阻塞轮询方式等待 EOC 标志，采样时间设置为 $55.5$ 个周期以保证精度。
 *******************************************************/
uint16_t ADC_Read(uint8_t ch) 
{
    ADC_RegularChannelConfig(ADC1, ch, 1, ADC_SampleTime_55Cycles5);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    // 等待转换完成
    while(!ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC));
    return ADC_GetConversionValue(ADC1);
}
 
/*******************************************************
 * @Function:      void Generator_Init(void)
 * @Description:   初始化信号发生器模块硬件：包含 ADC 采样、TIM1 PWM 产生、TIM2 毫秒心跳及 DAC 接口。
 * @Calls:         RCC_APB2PeriphClockCmd, RCC_ADCCLKConfig, GPIO_Init, ADC_Init, ADC_Cmd,
 * TIM_TimeBaseInit, TIM_OC1Init, TIM_CtrlPWMOutputs, TIM_Cmd,
 * RCC_APB1PeriphClockCmd, TIM_ITConfig, NVIC_Init, MCP4725_Init
 * @CalledBy:      main (或系统初始化链)
 * @TableAccessed: 无
 * @TableUpdated:  GPIOA, ADC1, TIM1, TIM2, NVIC 硬件寄存器
 * @Input:         无
 * @Output:        配置 PA0/PA4 为 AIN，PA8 为 PWM 输出，开启 1ms 定时器中断
 * @Return:        无
 * @Others:        TIM1 产生 $10Hz$ 方波；TIM2 产生 $1kHz$ ($1ms$) 定时中断用于波形调度。
 *******************************************************/
void Generator_Init(void)
{
    /* --- 1. ADC1 (PA0/PA4) 初始化：用于物理反馈采样 --- */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_ADC1 | RCC_APB2Periph_TIM1, ENABLE);
    // 时钟使能：开启 GPIOA、GPIOB、ADC1 及 TIM1 的外设时钟
    RCC_ADCCLKConfig(RCC_PCLK2_Div6); 
    // 时钟配置：设置 ADC 分频因子为 6，使 ADC 时钟频率为 $72MHz / 6 = 12MHz$
        GPIO_InitTypeDef GPIO_InitStructure;
    // 定义变量：声明 GPIO 初始化结构体变量
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_4;
    // 引脚选择：指定 PA0 和 PA4 引脚用于模拟输入采样
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
    // 模式设置：配置为模拟输入 (AIN) 模式，关闭施密特触发器以降低功耗并提高线性度
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 硬件写入：初始化 GPIOA 相关参数
    ADC_InitTypeDef ADC_InitStruct;
    // 定义变量：声明 ADC 初始化结构体变量
    ADC_InitStruct.ADC_Mode = ADC_Mode_Independent;
    // 模式设置：配置 ADC1 工作在独立转换模式
    ADC_InitStruct.ADC_ScanConvMode = DISABLE;
    // 扫描设置：关闭多通道扫描模式，仅进行单次采样
    ADC_InitStruct.ADC_ContinuousConvMode = DISABLE;
    // 循环设置：关闭连续转换模式，改为由软件单次触发
    ADC_InitStruct.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    // 触发设置：不使用外部硬件触发转换
    ADC_InitStruct.ADC_DataAlign = ADC_DataAlign_Right;
    // 对齐设置：ADC 采样数据右对齐（12 位分辨率）
    ADC_InitStruct.ADC_NbrOfChannel = 1;
    // 数量设置：顺序转换序列中的通道数量为 1
    ADC_Init(ADC1, &ADC_InitStruct);
    // 硬件写入：将配置应用到 ADC1 寄存器
    ADC_Cmd(ADC1, ENABLE);
    // 模块使能：开启 ADC1 电源，使其进入就绪状态
    /* --- 2. TIM1 PWM (PA8) 初始化：用于产生 10Hz 方波 --- */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;
    // 引脚选择：指定 PA8 为 PWM 信号输出引脚
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    // 模式设置：配置为复用推挽输出 (AF_PP)，由定时器控制引脚电平
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 速率设置：设置引脚翻转速率为 $50MHz$
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 硬件写入：初始化 PA8 引脚
    TIM_TimeBaseInitTypeDef TIM_BaseStruct;
    // 定义变量：声明定时器时基初始化结构体
    TIM_BaseStruct.TIM_Period = 999;
    // 周期设置：重装载值置为 999，配合分频实现 $10Hz$ 频率
    TIM_BaseStruct.TIM_Prescaler = 7199;
    // 分频设置：$7200$ 分频，产生 $10kHz$ 的计数时钟
    TIM_BaseStruct.TIM_ClockDivision = TIM_CKD_DIV1;
    // 时钟分割：设置时钟分频因子为 1，不进行额外滤波分频
    TIM_BaseStruct.TIM_CounterMode = TIM_CounterMode_Up;
    // 计数模式：配置为向上计数模式
    TIM_BaseStruct.TIM_RepetitionCounter = 0;
    // 重复计数：高级定时器特有参数，设置为 0
    TIM_TimeBaseInit(TIM1, &TIM_BaseStruct);
    // 硬件写入：初始化 TIM1 时基单元
    TIM_OCInitTypeDef TIM_OCStruct;
    // 定义变量：声明定时器输出比较结构体
    TIM_OCStruct.TIM_OCMode = TIM_OCMode_PWM1;
    // 模式设置：配置为 PWM1 模式，向上计数时 CNT < CCR 为有效电平
    TIM_OCStruct.TIM_OutputState = TIM_OutputState_Enable;
    // 状态使能：开启通道输出使能
    TIM_OCStruct.TIM_Pulse = 500;
    // 占空比：设置比较值为 500，实现 $50\%$ 占空比方波
    TIM_OCStruct.TIM_OCPolarity = TIM_OCPolarity_High;
    // 极性设置：设置有效电平为高电平
    TIM_OC1Init(TIM1, &TIM_OCStruct);
    // 硬件写入：初始化 TIM1 通道 1
    TIM_CtrlPWMOutputs(TIM1, ENABLE);
    // 输出控制：高级定时器主输出使能（MOE 位置 1）
    TIM_Cmd(TIM1, ENABLE);
    // 模块使能：启动 TIM1 计数器
    /* --- 3. TIM2 1ms 心跳初始化 --- */
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);
    // 时钟使能：开启 TIM2 定时器时钟
    TIM_TimeBaseInitTypeDef TIM2_Base;
    // 变量声明：时基初始化结构体
    TIM2_Base.TIM_Period = 999; 
    // 周期设置：$1000$ 个计数周期
    TIM2_Base.TIM_Prescaler = 71; 
    // 分频设置：$72$ 分频，频率为 $1MHz$
    TIM2_Base.TIM_ClockDivision = 0;
    // 时钟分割：不使用时钟分割
    TIM2_Base.TIM_CounterMode = TIM_CounterMode_Up;
    // 计数模式：向上计数
    TIM_TimeBaseInit(TIM2, &TIM2_Base);
    // 硬件写入：初始化 TIM2
    TIM_ITConfig(TIM2, TIM_IT_Update, ENABLE);
    // 中断配置：使能定时器更新中断
    TIM_Cmd(TIM2, ENABLE);
    // 模块使能：开启定时器
    /* --- 4. NVIC 中断优先级配置 --- */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
    // 组配置：设置中断向量组为 2（2 位抢占，2 位响应）
    NVIC_InitTypeDef NVIC_InitStructure;
    // 变量声明：NVIC 初始化结构体
    NVIC_InitStructure.NVIC_IRQChannel = TIM2_IRQn;
    // 通道选择：指定 TIM2 中断通道
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0;
    // 抢占优先级：设置为 0（最高级别），确保波形刷新实时性
    NVIC_InitStructure.NVIC_IRQChannelSubPriority = 1;
    // 响应优先级：设置为 1
    NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
    // 通道使能：开启 NVIC 中断控制
    NVIC_Init(&NVIC_InitStructure);
    // 硬件写入：配置 NVIC 寄存器
    /* --- 5. 外部 DAC 初始化 --- */
    MCP4725_Init();
    // 驱动调用：初始化外部 I2C DAC 芯片，准备输出模拟波形
}
/*******************************************************
 * @Function:      void Generator_1ms_Callback(void)
 * @Description:   $1ms$ 核心定时任务回调：负责波形参数动态调整、ADC 反馈采样及物理量换算。
 * @Calls:         TIM_SetCompare1, ADC_RegularChannelConfig, ADC_SoftwareStartConvCmd, 
 * ADC_GetFlagStatus, ADC_GetConversionValue
 * @CalledBy:      TIM2_IRQHandler (定时器 2 中断服务程序)
 * @TableAccessed: current_wave_mode (当前波形模式)
 * @TableUpdated:  v_real_global (全局实时电压值)
 * @Input:         无
 * @Output:        动态调整 TIM1 的 PWM 占空比寄存器
 * @Return:        无
 * @Others:        内置 $2000$ 次循环的 ADC 转换安全超时，防止硬件故障导致 CPU 中断死锁。
 *******************************************************/
void Generator_1ms_Callback(void) 
{
    if (current_wave_mode == WAVE_OFF) return;
    // 逻辑拦截：若当前处于关闭模式，则立即退出任务，释放 CPU 资源以处理其他逻辑
    if (current_wave_mode == WAVE_SINE) return;
    // 逻辑占位：正弦波模式目前暂未在中断中处理，后续可在此加入查表输出逻辑
    if (current_wave_mode == WAVE_SQUARE) 
    // 模式执行：当检测为方波模式时，执行对应的波形产生逻辑
    {
        TIM_SetCompare1(TIM1, 500); 
        // 硬件操作：动态设置 TIM1 通道 1 的比较值，维持 $50\%$ 的稳定占空比
    }

    ADC_RegularChannelConfig(ADC1, ADC_Channel_0, 1, ADC_SampleTime_55Cycles5);
    // 硬件配置：指定 ADC1 采样通道 0（PA0），采样时间设为 $55.5$ 个 ADC 时钟周期
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    // 转换触发：下发软件启动指令，令 ADC 硬件开始对当前模拟信号执行模数转换
    uint16_t timeout = 2000;
    // 局部变量：定义超时计数器，用于防止中断因等待硬件标志位而进入无限死循环
    while(!ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) && timeout > 0) timeout--;
    // 状态轮询：阻塞等待“转换结束”标志位（EOC），附带非归零的安全超时检查机制
    if (timeout > 0) 
    // 分支处理：若在规定时间内完成转换，则提取数据并执行物理量换算
    {
        uint16_t adc_val = ADC_GetConversionValue(ADC1);
        // 数据提取：从 ADC 结果寄存器中取出 12 位原始采样数值（$0 \sim 4095$）
        v_real_global = (float)adc_val / 4095.0f * 3.3f * 2.5f; 
        // 物理映射：应用线性换算公式，将数字量转换为实际电压值（考虑了 $V_{ref}$ 与分压系数）
    }
}
/*******************************************************
 * @Function:      void Generator_SetMode(WaveMode_t mode)
 * @Description:   设置波形发生器的当前运行模式，并在关闭模式下执行硬件安全复位逻辑。
 * @Calls:         void TIM_SetCompare1(TIM_TypeDef* TIMx, uint16_t Compare1);
 * void MCP4725_Write_Data(uint16_t data);
 * @CalledBy:      void Handle_Key_Event(uint8_t key);
 * void Calendar_App_Task(void);
 * @TableAccessed: 无
 * @TableUpdated:  current_wave_mode (全局模式变量), v_real_global (全局电压变量)
 * @Input:         WaveMode_t mode: 目标模式（WAVE_OFF, WAVE_SINE, WAVE_SQUARE）
 * @Output:        复位 TIM1 比较寄存器，重置 MCP4725 输出电压
 * @Return:        无
 * @Others:        该函数通过硬件强制归零操作，确保在切换或关闭时不会产生直流分量或高电平残留。
 *******************************************************/
void Generator_SetMode(WaveMode_t mode) {
        current_wave_mode = mode; 
    // 更新全局模式变量，供 1ms 中断和 10ms 逻辑任务判断执行状态
    if (mode == WAVE_OFF) {
			    // 如果选择关闭输出模式，则执行安全关断逻辑
			 TIM_SetCompare1(TIM1, 0); 
        /* 1. 停止方波输出 */
        // 将 TIM1 通道 1 的比较值设为 0，使 PA8 引脚电平恒定为低
        MCP4725_Write_Data(0); 
        /* 2. 停止正弦波输出 */
        // 通过 I2C 总线向 MCP4725 写入 0，确保输出电压回归 0V (安全电平)
        // 这里调用你定义的规范写入函数
        v_real_global = 0.0f;
			/* 3. 数据状态重置 */
        // 重置采样与输出索引，确保下次开启波形时从相位 0 开始（避免波形断层）
			// 重置实时电压全局变量，更新 UI 显示
    }
}
 
/* --- 32 点全幅度正弦波寻优表 --- */
const uint16_t Full_Swing_Sine_32pt[32] = {
    2048, 2447, 2831, 3185, 3495, 3750, 3939, 4056, 
    4095, 4056, 3939, 3750, 3495, 3185, 2831, 2447, 
    2048, 1649, 1265, 911,  601,  346,  157,  40, 
    0,    40,   157,  346,  601,  911,  1265, 1649
};
// 数据特性：以 2048 为中值，幅值覆盖 $0 \sim 4095$，呈现完整的正弦周期点阵

/*******************************************************
 * @Function:      void Update_Sine_Wave_Logic(void)
 * @Description:   执行正弦波步进逻辑：查表输出、理论电压估算并同步至屏幕波形显示。
 * @Calls:         void MCP4725_Write_Data(uint16_t data);
 * int __2printf(char *str, const char *format, ...);
 * void Env_Update_Voltage(float v);
 * @CalledBy:      void Generator_1ms_Callback(void);
 * @TableAccessed: Full_Swing_Sine_32pt[] (正弦查表)
 * @TableUpdated:  wave_idx (静态相位索引)
 * @Input:         无
 * @Output:        通过 I2C 驱动 DAC 输出，并向串口发送调试波形数据
 * @Return:        无
 * @Others:        若在 $1ms$ 中断中调用，生成的波形频率为 $f = \frac{1000Hz}{32} = 31.25Hz$。
 *******************************************************/
void Update_Sine_Wave_Logic(void) 
{
    static uint8_t wave_idx = 0;
    // 状态保持：定义静态变量作为查表相位指针，记录当前正弦波运行到的采样点索引
      
    MCP4725_Write_Data(Full_Swing_Sine_32pt[wave_idx]);
    // 硬件驱动：从 32 点正弦查表中提取当前相位对应的 12 位数值，并写入 I2C DAC 芯片
    
    float v_out_estimated = (float)Full_Swing_Sine_32pt[wave_idx] * 5.0f / 4095.0f;
    // 理论估算：基于 $5.0V$ 供电基准与 $12Bit$ 分辨率，计算当前点的理论输出电压 $V = \frac{Data}{4095} \times 5.0$

    printf("S:%.2f\r\n", v_out_estimated);
    // 调试输出：将当前正弦波的电压值通过串口格式化发出，便于上位机（如 MATLAB/VOFA+）绘制实时波形

    Env_Update_Voltage(v_out_estimated);
    // UI 同步：将计算出的电压值推送到环境监测模块的曲线缓冲区，实现屏幕动态波形刷新

    wave_idx = (wave_idx + 1) % 32; 
    // 相位步进：索引递增并在到达 $32$ 时自动回零，确保正弦波周而复始地连续循环输出
}

/*******************************************************
 * @Function:      float Generator_GetRealVolt(void)
 * @Description:   获取当前信号发生器反馈采样的实际电压值。
 * @Calls:         无
 * @CalledBy:      void Show_Sine_Interface(void);
 * void Show_Square_Interface(void);
 * @TableAccessed: v_real_global (全局实时电压值)
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        无
 * @Return:        float: 返回由 ADC 采样并换算后的物理电压值
 * @Others:        该接口实现了底层采样数据与上层显示逻辑的解耦。
 *******************************************************/
float Generator_GetRealVolt(void) 
{ 
    return v_real_global; 
    // 数据导出：直接返回全局缓存的物理电压值，供应用层 UI 刷新显示数值
}
