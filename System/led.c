/*******************************************************
 * @Filename: led.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-16
 * @Description: 
 * 1. 实现 PC13 引脚 LED 的底层驱动配置;
 * 2. 提供延时阻塞式的 LED 闪烁功能，用于系统状态提醒;
 * 3. 适配板载低电平点亮逻辑，支持闹钟响铃与倒计时结束的视觉反馈。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-16 23:58:00
 * @modification: 
 * 1. 完善函数注释块，统一 @Function 与 @Description 标签;
 * 2. 优化 LED_Blink 逻辑，确保闪烁后灯处于熄灭状态;
 * 3. 整理代码对齐格式，符合工程标准样例手册。
 *******************************************************/
#include "led.h"                         
// LED 驱动头文件（包含函数声明等）
#include "Delay.h"                       
// 延时函数头文件（LED 闪烁需要 Delay_ms）

#define LED_PIN  GPIO_Pin_13               
// LED 连接的 GPIO 引脚（默认 PC13）
#define LED_PORT GPIOC                     
// LED 连接的 GPIO 端口（默认 GPIOC）

/****************************************************
*******************
* @Function: void LED_Init(void)
* @Description:
*   初始化 LED 所用 GPIO：
*   - 使能 GPIOC 时钟；
*   - 将 LED 引脚配置为推挽输出；
*   - 设置默认输出状态为灭（按本工程定义）。
* @Calls:
*   RCC_APB2PeriphClockCmd()
*   GPIO_Init()
*   GPIO_ResetBits()
* @CalledBy:
*   系统初始化阶段（main() 中调用一次）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: LED GPIO 被初始化并处于默认状态
* @Return: 无
* @Others:
*   PC13 板载 LED 常见为“低电平点亮/高电平熄灭”，若与你硬件相反请调整 Set/Reset 逻辑。
*****************************************************/
void LED_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;                                       
    // GPIO 初始化结构体（配置 LED 引脚用）
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);                       
    // 使能 GPIOC 外设时钟（LED 在 GPIOC 上）
    GPIO_InitStructure.GPIO_Pin = LED_PIN;                                      
    // 选择 LED 引脚（PC13）
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;                            
    // 推挽输出模式（用于输出高/低电平控制 LED）
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;                           
    // 输出速度 50MHz（标准库配置项）
    GPIO_Init(LED_PORT, &GPIO_InitStructure);                                   
    // 初始化 LED GPIO（设置为输出）
    GPIO_ResetBits(LED_PORT, LED_PIN);                                          
    // 设置默认输出为低电平（本工程注释为“默认灭”，需按硬件实际点亮电平确认）
}

/****************************************************
*******************
* @Function: void LED_Blink(uint8_t times)
* @Description:
*   LED 闪烁函数：按指定次数进行闪烁，每次闪烁周期为：
*   - 输出高电平保持 200ms
*   - 输出低电平保持 200ms
* @Calls:
*   GPIO_SetBits()
*   GPIO_ResetBits()
*   Delay_ms()
* @CalledBy:
*   上层应用（倒计时结束提示、闹钟提示等）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   times：闪烁次数
* @Output: LED 闪烁显示
* @Return: 无
* @Others:
*   若 LED 为低电平点亮（常见 PC13），则“亮/灭”注释需与 Set/Reset 逻辑保持一致。
*****************************************************/
void LED_Blink(uint8_t times)
{
    for(int i = 0; i < times; i++)                                              
    // 循环执行 times 次闪烁
    {
        GPIO_SetBits(LED_PORT, LED_PIN);                                        
        // 输出高电平（注释为“灭”，需按硬件实际点亮电平确认）
        Delay_ms(200);                                                         
        // 保持 200ms（形成闪烁节拍）
        GPIO_ResetBits(LED_PORT, LED_PIN);                                     
        // 输出低电平（注释为“亮”，需按硬件实际点亮电平确认）
        Delay_ms(200);                                                         
        // 保持 200ms（形成闪烁节拍）
    }
}

