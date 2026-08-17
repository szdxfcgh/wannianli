/*******************************************************
 * @Filename: dht11.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-16
 * @Description: 
 * 1. 实现 DHT11 温湿度传感器的单总线 (Single-Wire) 通信驱动;
 * 2. 包含主机起始信号触发、从机响应检测及 40 位数据解析逻辑;
 * 3. 实时计算校验和 (Checksum)，确保环境数据的准确性与可靠性;
 * 4. 配合万年历系统，实现每 1.5 秒一次的后台数据静默采集。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-16 23:59:00
 * @modification: 
 * 1. 规范化函数注释块，增加 @Calls 与 @CalledBy 逻辑描述;
 * 2. 优化 GPIO 模式切换函数，确保双向通讯的稳定性;
 * 3. 整理代码缩进与行内注释，匹配工程标准样例手册。
 *******************************************************/
#include "dht11.h"       
// DHT11 驱动头文件（引脚宏/数据结构/函数声明）
#include "Delay.h"                                           
// 延时函数头文件（DHT11 通信必须用 us/ms 延时）

/****************************************************
*******************
* @Function: static void DHT11_Mode_Config(GPIOMode_TypeDef Mode)
* @Description:
*   配置 DHT11 数据引脚工作模式：
*   - 输出模式：用于 MCU 发送起始信号；
*   - 输入模式：用于读取 DHT11 响应及数据位。
* @Calls:
*   GPIO_Init()
* @CalledBy:
*   DHT11_Init()
*   DHT11_Read_Data()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   Mode：GPIO_Mode_Out_PP（推挽输出）或 GPIO_Mode_IPU（上拉输入）
* @Output:
*   DHT11 数据引脚模式被重新配置
* @Return: 无
* @Others:
*   DHT11 为单总线双向数据线，必须在收发阶段切换输入/输出模式。
*****************************************************/
static void DHT11_Mode_Config(GPIOMode_TypeDef Mode)
{
    GPIO_InitTypeDef GPIO_InitStructure;                                        
    // GPIO 初始化结构体（用于配置 DHT11 引脚）
    GPIO_InitStructure.GPIO_Pin = DHT11_GPIO_PIN;                               
    // 选择 DHT11 数据引脚
    GPIO_InitStructure.GPIO_Mode = Mode;                                       
    // 设置 DHT11 引脚模式（输出/输入）
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;                           
    // GPIO 速度配置 50MHz（标准库配置项）
    GPIO_Init(DHT11_GPIO_PORT, &GPIO_InitStructure);                            
    // 初始化 DHT11 数据引脚为指定模式
}

/****************************************************
*******************
* @Function: void DHT11_Init(void)
* @Description:
*   初始化 DHT11：
*   - 使能 DHT11 数据引脚所在 GPIO 时钟；
*   - 配置数据引脚为推挽输出；
*   - 将数据线拉高进入空闲状态。
* @Calls:
*   RCC_APB2PeriphClockCmd()
*   DHT11_Mode_Config()
*   GPIO_SetBits()
* @CalledBy:
*   系统初始化阶段（main() 或应用初始化函数中调用一次）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output:
*   DHT11 数据引脚进入空闲高电平状态
* @Return: 无
* @Others:
*   DHT11 空闲时总线应保持高电平。
*****************************************************/
void DHT11_Init(void)
{
    RCC_APB2PeriphClockCmd(DHT11_RCC_PORT, ENABLE);                             
    // 使能 DHT11 所在 GPIO 端口时钟
    DHT11_Mode_Config(GPIO_Mode_Out_PP);                                       
    // 配置数据引脚为推挽输出（准备拉高空闲）
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);                              
    // 数据线拉高（进入空闲状态）
}

/****************************************************
*******************
* @Function: static uint8_t DHT11_Read_Byte(void)
* @Description:
*   从 DHT11 读取 1 个字节（8 位）数据：
*   - 每位数据先经历 50us 低电平，再进入高电平；
*   - 延时约 40us 后读取高电平状态判断 0/1：
*       高电平仍为1 -> 该位为1（高电平约70us）
*       高电平已回到0 -> 该位为0（高电平约26~28us）
* @Calls:
*   GPIO_ReadInputDataBit()
*   Delay_us()
* @CalledBy:
*   DHT11_Read_Data()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: 无
* @Return:
*   dat：读取到的 8 位数据（高位先读，逐位左移拼接）
* @Others:
*   若总线异常卡死，while 等待可能导致函数阻塞；工程中可加超时机制增强健壮性。
*****************************************************/
static uint8_t DHT11_Read_Byte(void)
{
    uint8_t i, dat = 0;                                                        
    // i：位计数变量；dat：字节数据缓存（初值为0）
    for (i = 0; i < 8; i++)                                                    
    // 循环读取 8 位数据
    {
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == RESET);
        // 等待该位的低电平结束（进入高电平阶段，准备判断 0/1）
        Delay_us(40);                                                          
        // 延时约 40us 后采样电平（区分 0/1 的关键时刻）
        dat <<= 1;                                                             
        // 左移一位，为写入新读到的 bit 腾出位置（高位先拼接）
        if (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == SET)     
        // 若此时仍为高电平，则判定该位为 1（高电平持续约 70us）
        {
            dat |= 1;                                                          
            // 置当前位为 1
            while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == SET);
            // 等待高电平结束（进入下一位的间隔低电平）
        }
    }
    return dat;                                                                
    // 返回读取到的字节数据
}

/****************************************************
*******************
* @Function: uint8_t DHT11_Read_Data(DHT11_Data_t *DHT11_Data)
* @Description:
*   读取 DHT11 温湿度数据完整流程：
*   1) 主机发送起始信号（拉低≥18ms，拉高20~40us）
*   2) 切换输入，检测从机响应（低80us + 高80us）
*   3) 读取 40 位数据（5 字节）
*   4) 校验和校验（前4字节之和的低8位应等于第5字节）
*   5) 输出湿度整数与温度整数到结构体
* @Calls:
*   DHT11_Mode_Config()
*   GPIO_SetBits()
*   GPIO_ResetBits()
*   GPIO_ReadInputDataBit()
*   Delay_ms()
*   Delay_us()
*   DHT11_Read_Byte()
* @CalledBy:
*   上层应用（周期采集温湿度显示/记录时调用）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   DHT11_Data：温湿度数据结构体指针（用于输出读取结果）
* @Output:
*   DHT11_Data->humi：湿度整数部分
*   DHT11_Data->temp：温度整数部分
* @Return:
*   1：读取成功且校验通过
*   0：读取失败或校验失败
* @Others:
*   DHT11 数据格式：buf[0]=湿度整数，buf[1]=湿度小数，buf[2]=温度整数，buf[3]=温度小数，buf[4]=校验和。
*****************************************************/
uint8_t DHT11_Read_Data(DHT11_Data_t *DHT11_Data)
{
    DHT11_Mode_Config(GPIO_Mode_Out_PP);                                        
    // 切换为输出模式（主机发送起始信号）
    GPIO_ResetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);                            
    // 拉低数据线（通知 DHT11 开始一次通信）
    Delay_ms(20);                                                              
    // 拉低至少 18ms（此处取 20ms 确保满足协议要求）
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);                              
    // 拉高数据线（结束起始信号的低电平阶段）
    Delay_us(30);                                                              
    // 拉高保持 20~40us（此处取 30us）
    DHT11_Mode_Config(GPIO_Mode_IPU);                                          
    // 切换为输入模式（释放总线，准备接收 DHT11 响应）
    if (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == RESET)       
    // 检测从机响应：若出现低电平则认为 DHT11 已响应
    {
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == RESET);
        // 等待响应低电平结束（约 80us）
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == SET);  
        // 等待响应高电平结束（约 80us），进入数据传输阶段
        uint8_t buf[5];                                                        
        // 数据缓冲区：用于存放 5 字节（共 40 位）数据
        for(uint8_t i = 0; i < 5; i++)                                         
        // 循环读取 5 个字节数据
        {
            buf[i] = DHT11_Read_Byte();                                        
            // 读取 1 字节并存入缓冲区
        }

        if (buf[4] == (uint8_t)(buf[0] + buf[1] + buf[2] + buf[3]))            
        // 校验判断：前4字节和的低8位应等于第5字节（校验和）
        {
            DHT11_Data->humi = buf[0];                                         
            // 输出湿度整数部分
            DHT11_Data->temp = buf[2];                                         
            // 输出温度整数部分
            return 1;                                                          
            // 返回成功
        }
    }
    return 0;                                                                  
    // 返回失败（无响应/读取异常/校验失败）
}

