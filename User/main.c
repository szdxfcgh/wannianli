/*******************************************************
 * @Filename: main.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-19
 * @Description: 
 * 1. 本文件为工程入口文件, 负责系统上电后的全局初始化;
 * 2. 完成 Calendar(应用层)、Generator(信号发生器)、Serial(串口)、Voice(语音) 模块初始化;
 * 3. 进入主循环调度 Calendar_App_Task(), 实现多任务分频执行机制;
 * 4. 采用“任务驱动”架构, 业务逻辑由应用层任务函数内部状态机维护。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-19 23:10:00
 * @modification: 
 * 1. 调整初始化顺序, 确保信号发生器硬件资源优先分配;
 * 2. 规范化代码注释格式, 匹配 PDF 样例说明文档要求;
  *******************************************************/

#include "stm32f10x.h"
#include "calendar_app.h"
#include "Serial.h"
#include "Voice.h"
#include "generator.h"
#include "MCP4725.h"
#include "lcd12864.h"
#include "Delay.h"
#include "Timer.h"
/*******************************************************
 * @Function:      int main(void)
 * @Description:   初始化系统硬件环境，展示开机Logo，进入主循环调度应用层任务。
 * @Calls:         
 * void Calendar_App_Init();
 * void Generator_Init();
 * void Serial_Init();
 * void Voice_Init();
 * void MCP4725_Init();
 * void LCD12864_Init();
 * void LCD12864_Draw_Bitmap(const unsigned char *bmp);
 * void Delay_ms(u32 nms);
 * void LCD12864_Clear_GDRAM();
 * void Timer2_Init();
 * void GPIO_PinRemapConfig(u32 Remap, FunctionalState State);
 * void Calendar_App_Task();
 * @CalledBy:      启动文件 startup_stm32f10x_md.s
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        无
 * @Return:        int: 正常情况下进入死循环不返回
 * @Others:        JTAG引脚重映射确保PA15/PB3/PB4可用
 *******************************************************/
int main(void)
{
    Calendar_App_Init();    // 初始化应用层：包含 LED、DS1302、键盘等
    Generator_Init();       // 初始化信号发生器：配置波形输出所需的硬件资源
    Serial_Init();          // 初始化串口模块：配置 USART2 用于数据输出与重定向
    Voice_Init();           // 初始化语音模块：配置串口指令通信与音量默认值
    MCP4725_Init();         // 初始化 DAC 模块：配置 I2C 通讯接口
    LCD12864_Init();        // 初始化 LCD 模块：配置串行控制引脚并进入显示状态

    /* --- 第二阶段：开机 UI 展示 --- */

    LCD12864_Draw_Bitmap(StartUp_Logo); 
	// 在屏幕上绘制全屏 128x64 像素的开机 Logo
    Delay_ms(2000);                     
	// 调用系统延时，强制将 Logo 画面保持展示 2 秒
    LCD12864_Clear_GDRAM();             
	// 彻底清空图形显存缓冲区，防止 Logo 残留干扰后续 UI

    /* --- 第三阶段：后台任务启动 --- */

    Timer2_Init();          
		// 初始化并启动 TIM2 定时器，正式开启后台信号发生逻辑
    while (1)               
    {
       
        GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE); 
         // 关键操作：在循环中持续关闭 JTAG 功能，确保 PA15/PB3/PB4 等引脚能作为 GPIO 正常使用
        Calendar_App_Task(); 
				// 轮询执行应用层任务：处理按键、逻辑运算、界面刷新及闹钟检查
    }
}

