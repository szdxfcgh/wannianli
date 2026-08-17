/*******************************************************
 * @Filename: Timer.c
 * @Author: 莫丰源 李嘉兴
 * @Version: V1.2
 * @Date: 2026-01-19
 * @Description:
 * 1. 基于 TIM2 构建系统固定节拍（当前配置为 3ms）作为波形/采样调度的时间基准；
 * 2. 在 TIM2 更新中断中统一分发 Generator_1ms_Callback() 任务，实现 ADC 采样与串口数据同步；
 * 3. 与应用层全局模式 current_mode 联动：仅在 MODE_GEN_SINE 下调用 Update_Sine_Wave_Logic() 驱动 MCP4725 输出正弦；
 * 4. 通过 NVIC 最高抢占优先级配置，保证波形生成相关任务的实时性，降低主循环阻塞对波形的影响。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-19 23:10:00
 * @modification:
 * 1. 将 TIM2 定时基准设为 3ms（PSC=7199, ARR=29），适配实际 ADC/I2C 时序稳定需求；
 * 2. 中断内增加模式判定逻辑，仅在正弦波模式下步进查表更新 DAC，减少无效中断负载。
 *******************************************************/
#include "mcp4725.h"

/*******************************************************
 * @Function:      static void I2C_Delay(void)
 * @Description:   软件模拟微秒级延时，用于确保 I2C 总线在起止信号及数据传输时的时序稳定性。
 * @Calls:         无
 * @CalledBy:      I2C_Start, I2C_Stop, I2C_SendByte, I2C_WaitAck 等 I2C 协议函数
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        通过消耗 CPU 指令周期产生物理时间偏移
 * @Return:        无
 * @Others:        在 $72MHz$ 主频下，$i=300$ 约为 $5 \sim 10\mu s$ 的延时，满足标准模式 I2C 速率要求。
 *******************************************************/
static void I2C_Delay(void) 
{
    uint16_t i = 300; 
    // 变量定义：初始化 16 位计数器，预置循环次数以决定延时长度

    while(i--); 
    // 逻辑空转：执行递减判断循环，通过纯软件指令消耗时长来实现微秒级物理延时
}

/*******************************************************
 * @Function:      void MCP4725_Init(void)
 * @Description:   初始化 MCP4725 的 I2C 通讯引脚，并执行 JTAG 重映射以释放 PA15 端口。
 * @Calls:         void RCC_APB2PeriphClockCmd(uint32_t RCC_APB2Periph, FunctionalState NewState);
 * void GPIO_PinRemapConfig(uint32_t GPIO_Remap, FunctionalState NewState);
 * void GPIO_Init(GPIO_TypeDef* GPIOx, GPIO_InitTypeDef* GPIO_InitStruct);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      void Generator_Init(void);
 * @TableAccessed: 无
 * @TableUpdated:  GPIOA, GPIOB, AFIO 硬件寄存器状态
 * @Input:         无
 * @Output:        配置 PB14(SCL) 与 PA15(SDA) 为 50MHz 开漏输出模式
 * @Return:        无
 * @Others:        必须开启 AFIO 时钟并禁用 JTAG 功能，否则 PA15 将保持在调试输入态导致通讯失败。
 *******************************************************/
void MCP4725_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    // 变量定义：声明 GPIO 初始化结构体，用于配置引脚的电气特性
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    // 时钟使能：开启 GPIOA、GPIOB 以及复用功能时钟 AFIO，为重映射操作提供时钟源
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE);
    // 关键操作：禁用 JTAG 调试接口功能以释放 PA15 端口，使其能作为普通 $GPIO$ 使用
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 速率设置：配置 GPIO 输出频率为 $50MHz$，确保 I2C 模拟时钟沿的陡峭度
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_OD; 
    // 模式选择：配置为开漏输出 ($Out\_OD$)，配合外部上拉电阻实现标准 I2C 总线结构
    GPIO_InitStructure.GPIO_Pin = MCP_SDA_PIN;
    // 引脚选择：指定 PA15 为模拟 I2C 的数据线 (SDA)
    GPIO_Init(MCP_SDA_PORT, &GPIO_InitStructure);
    // 硬件写入：初始化 PA15 端口参数
    GPIO_InitStructure.GPIO_Pin = MCP_SCL_PIN;
    // 引脚选择：指定 PB14 为模拟 I2C 的时钟线 (SCL)
    GPIO_Init(MCP_SCL_PORT, &GPIO_InitStructure);
    // 硬件写入：初始化 PB14 端口参数
    GPIO_SetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 总线控制：将 SDA 线预置为高电平，使其进入 I2C 标准空闲状态
    GPIO_SetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 总线控制：将 SCL 线预置为高电平，完成 $I^2C$ 物理总线初始化
}

/*******************************************************
 * @Function:      void I2C_Start(void)
 * @Description:   产生 I2C 起始信号：在 SCL 高电平期间拉低 SDA，宣告数据传输开始。
 * @Calls:         void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * void GPIO_ResetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * static void I2C_Delay(void);
 * @CalledBy:      void MCP4725_Write_Data(uint16_t data);
 * @TableAccessed: 无
 * @TableUpdated:  GPIOA, GPIOB 硬件引脚电平状态
 * @Input:         无
 * @Output:        在总线上产生一个标准的 Start Condition
 * @Return:        无
 * @Others:        起始信号执行后，SCL 被拉低以进入“总线繁忙”状态，准备发送首个字节。
 *******************************************************/
void I2C_Start(void)
{
    GPIO_SetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 准备动作：将 SDA 线释放至高电平，为后续产生下降沿做准备
    GPIO_SetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 状态建立：确保 SCL 处于高电平，这是 $I^2C$ 判定起始信号的物理窗口期
    I2C_Delay();
    // 时序维持：执行微秒级延时，满足协议对起始信号建立时间 $t_{SU;STA}$ 的要求
    GPIO_ResetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 核心动作：在 SCL 为高时强行拉低 SDA，正式在总线上发出起始探测信号
    I2C_Delay();
    // 时序维持：保持当前状态，满足起始信号保持时间 $t_{HD;STA}$ 的物理约束
    GPIO_ResetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 总线锁定：将 SCL 线拉低，钳住总线以便后续数据位的稳定加载与切换
}

/*******************************************************
 * @Function:      void I2C_Stop(void)
 * @Description:   产生 I2C 停止信号：在 SCL 高电平期间将 SDA 由低电平拉高，释放总线控制权。
 * @Calls:         void GPIO_ResetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * static void I2C_Delay(void);
 * @CalledBy:      void MCP4725_Write_Data(uint16_t data);
 * @TableAccessed: 无
 * @TableUpdated:  GPIOA, GPIOB 硬件引脚电平状态
 * @Input:         无
 * @Output:        在总线上产生一个标准的 Stop Condition
 * @Return:        无
 * @Others:        停止信号结束后，SDA 和 SCL 均处于高电平空闲态，允许其他主机或后续通讯介入。
 *******************************************************/
void I2C_Stop(void)
{
    GPIO_ResetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 准备阶段：确保 SCL 处于低电平，允许 SDA 在不触发起始/停止条件的情况下改变状态
    GPIO_ResetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 准备阶段：将 SDA 拉至低电平，为后续产生“上升沿”停止动作做物理准备
    I2C_Delay();
    // 时序维持：执行微秒级延时，确保硬件电平切换满足从机的最小响应时间约束
    GPIO_SetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 窗口开启：拉高 SCL，建立判定停止信号的逻辑高电平窗口期
    GPIO_SetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 核心动作：在 SCL 为高期间拉高 SDA，产生上升沿，正式触发 I2C 停止协议
    I2C_Delay();
    // 状态加固：释放总线后进行最后延时，确保总线空闲时间 $t_{BUF}$ 符合协议标准
}


/*******************************************************
 * @Function:      void I2C_SendByte(uint8_t byte)
 * @Description:   通过软件模拟方式在 I2C 总线上串行发送一个 8 位数据字节（高位在前）。
 * @Calls:         void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * void GPIO_ResetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * static void I2C_Delay(void);
 * @CalledBy:      void MCP4725_Write_Data(uint16_t data);
 * @TableAccessed: 无
 * @TableUpdated:  GPIOA, GPIOB 硬件引脚电平状态
 * @Input:         uint8_t byte: 待发送的 $8$ 位原始字节数据
 * @Output:        在 SDA 线上产生连续的位流，并在 SCL 线上同步产生 8+1 个时钟脉冲
 * @Return:        无
 * @Others:        函数末尾包含了一个“盲发”应答脉冲，不检查从机实际的 $ACK$ 状态以提高执行效率。
 *******************************************************/
void I2C_SendByte(uint8_t byte) {
    uint8_t i;
    // 变量定义：声明循环计数器，用于控制 $8$ 个数据位的串行迭代
    for (i = 0; i < 8; i++) {
    // 串行循环：进入位处理循环，按照 $I^2C$ 标准从最高位 (MSB) 开始逐位发送
        if (byte & 0x80) GPIO_SetBits(MCP_SDA_PORT, MCP_SDA_PIN);
        // 位判定：若当前最高位为 $1$，则将 SDA 数据线拉高
        else GPIO_ResetBits(MCP_SDA_PORT, MCP_SDA_PIN);
        // 位判定：若当前最高位为 $0$，则将 SDA 数据线拉低
        byte <<= 1;
        // 数据移位：将字节左移一位，使下一个待发送位进入 $0x80$ 判定窗口
        I2C_Delay();
        // 时序维持：等待 SDA 电平稳定，满足数据建立时间要求
        GPIO_SetBits(MCP_SCL_PORT, MCP_SCL_PIN);
        // 时钟触发：拉高 SCL，告知从机此时 SDA 上的电平为有效数据位，触发采样
        I2C_Delay();
        // 时序维持：保持 SCL 高电平，满足协议规定的最小脉冲宽度
        GPIO_ResetBits(MCP_SCL_PORT, MCP_SCL_PIN);
        // 节拍结束：拉低 SCL，完成一个数据位的传输周期，准备下一位
    }
    // --- 接收应答位 (简化盲发处理) ---
    GPIO_SetBits(MCP_SDA_PORT, MCP_SDA_PIN);
    // 释放总线：将 SDA 切换至输入/高阻态（由上拉电阻拉高），准备监听从机信号
    GPIO_SetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 应答窗口：产生第 $9$ 个时钟脉冲的高电平部分，给从机反馈 $ACK$ 的物理窗口
    I2C_Delay();
    // 时序维持：确保应答脉冲宽度符合硬件识别要求
    GPIO_ResetBits(MCP_SCL_PORT, MCP_SCL_PIN);
    // 事务结束：拉低 SCL，正式结束一个字节（含应答位）的传输流程
}

/*******************************************************
 * @Function:      void MCP4725_Write_Data(uint16_t value)
 * @Description:   通过 I2C 快速模式向 MCP4725 写入 12 位 DAC 数值，直接更新输出寄存器。
 * @Calls:         void I2C_Start(void);
 * void I2C_SendByte(uint8_t byte);
 * void I2C_Stop(void);
 * @CalledBy:      void Update_Sine_Wave_Logic(void);
 * void Generator_SetMode(WaveMode_t mode);
 * @TableAccessed: 无
 * @TableUpdated:  MCP4725 硬件 DAC 输出电压
 * @Input:         uint16_t value: 12 位数字量，范围 0 \sim 4095
 * @Output:        驱动外部 DAC 产生 $V_{out} = \frac{value}{4095} \times V_{CC} 的模拟电压
 * @Return:        无
 * @Others:        快速模式下不写入 EEPROM，仅更新易失性 DAC 寄存器，适合高频波形合成。
 *******************************************************/
void MCP4725_Write_Data(uint16_t value) 
{
    if (value > 4095) value = 4095; 
    // 数值限幅：确保输入数据不超过 12 位 DAC 的物理量程上限，防止数据溢出导致输出异常
    I2C_Start(); 
    // 协议启动：产生起始信号，接管总线控制权
    I2C_SendByte(0xC0); 
    // 设备寻址：发送 MCP4725 器件写地址（假设 $A0=GND$），宣告后续为数据写入操作
    I2C_SendByte((uint8_t)((value >> 8) & 0x0F)); 
    // 高位填充：发送第一个数据字节，包含 4 位快速模式指令头（全为 0）及数据的高 4 位
    I2C_SendByte((uint8_t)(value & 0xFF));
    // 低位填充：发送第二个数据字节，包含剩余的低 8 位数据，完成 12 位完整数据传输
    I2C_Stop(); 
    // 协议终止：产生停止信号，释放 I2C 总线并触发 DAC 内部电压转换刷新
}
