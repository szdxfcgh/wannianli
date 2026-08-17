/*******************************************************
 * @Filename: Serial.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-18
 * @Description: 
 * 1. 实现 USART2 硬件外设的底层驱动配置;
 * 2. 建立 printf 重定向机制，支持通过标准 C 库函数输出调试信息;
 * 3. 针对 MATLAB 物理波形监测进行优化，支持 115200 高速数据传输;
 * 4. 为信号发生器模块提供数据外传接口，实现采样数值的实时可视化。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-18 23:55:00
 * @modification: 
 * 1. 规范化函数注释块，增加 @Calls 与 @CalledBy 逻辑描述;
 * 2. 优化 fputc 阻塞等待逻辑，确保高速传输下的数据完整性;
 * 3. 整理代码对齐格式，匹配工程标准样例手册要求。
 *******************************************************/
#include "Serial.h"
// 包含串口模块头文件，提供 USART2 初始化/发送接口与 printf 重定向声明
/*******************************************************
 * @Function: Serial_Init
 * @Description: 初始化 USART2 硬件外设及对应的 GPIO 引脚
 * @Calls: RCC_APB1PeriphClockCmd, GPIO_Init, USART_Init
 * @CalledBy: main
 * @Input: 无
 * @Output: PA2 (TX), PA3 (RX)
 * @Return: 无
 * @Others: 波特率固定为 115200，以满足 10Hz 波形采样点的实时性要求
 *******************************************************/
void Serial_Init(void)
{
    // 本函数用于初始化 USART2 以及其 GPIO 引脚，使串口具备收发能力
    
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);
    // 使能 USART2 外设时钟，否则无法访问 USART2 寄存器并进行串口通信
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    // 使能 GPIOA 时钟，否则 PA2/PA3 不能配置为串口复用功能
    GPIO_InitTypeDef GPIO_InitStructure;
    // 定义 GPIO 初始化结构体变量，用于配置 USART2 的 TX/RX 引脚模式
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AF_PP;
    // 配置 PA2 为复用推挽输出模式，用作 USART2_TX（发送）
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_2;
    // 选择 PA2 引脚作为初始化对象
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 设置输出速率为 50MHz，满足串口发送翻转速度需求
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 初始化 PA2 引脚，使其具备 USART2_TX 复用输出功能
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    // 配置 PA3 为上拉输入模式，用作 USART2_RX（接收）
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_3;
    // 选择 PA3 引脚作为初始化对象
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 保持结构体字段完整，统一风格（对输入模式影响不大）
    GPIO_Init(GPIOA, &GPIO_InitStructure);
    // 初始化 PA3 引脚，使其具备 USART2_RX 输入功能
    USART_InitTypeDef USART_InitStructure;
    // 定义 USART 初始化结构体变量，用于配置波特率与数据格式等参数
    USART_InitStructure.USART_BaudRate = 115200;
    // 设置波特率为 115200，需与串口助手/MATLAB 保持一致
    USART_InitStructure.USART_WordLength = USART_WordLength_8b;
    // 设置数据位长度为 8 位
    USART_InitStructure.USART_StopBits = USART_StopBits_1;
    // 设置停止位为 1 位（8-N-1 格式）
    USART_InitStructure.USART_Parity = USART_Parity_No;
    // 关闭奇偶校验（N：None）
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    // 关闭硬件流控（不使用 RTS/CTS）
    USART_InitStructure.USART_Mode = USART_Mode_Tx | USART_Mode_Rx;
    // 同时开启发送与接收功能，满足调试输出与上位机交互需求
    USART_Init(USART2, &USART_InitStructure);
    // 将配置写入 USART2 寄存器，完成 USART2 参数初始化
    USART_Cmd(USART2, ENABLE);
    // 使能 USART2 外设开始工作，否则无法真正收发数据
}

/*******************************************************
 * @Function:      void Serial_SendByte(uint8_t Byte)
 * @Description:   通过 USART2 硬件外设发送单个字节数据，采用阻塞式轮询确保发送完成。
 * @Calls:         void USART_SendData(USART_TypeDef* USARTx, uint16_t Data);
 * FlagStatus USART_GetFlagStatus(USART_TypeDef* USARTx, uint16_t USART_FLAG);
 * @CalledBy:      void Serial_SendString(char *String);
 * void Serial_Printf(char *format, ...);
 * @TableAccessed: 无
 * @TableUpdated:  USART2->DR (数据寄存器)
 * @Input:         uint8_t Byte: 准备通过串口发出的 8 位原始数据字节
 * @Output:        驱动 USART2 发送引脚 (TX) 产生串行波形
 * @Return:        无
 * @Others:        该函数会阻塞 CPU 运行，直到 $TXE$ 标志置位，表示发送数据寄存器已准备好接收新数据。
 *******************************************************/
void Serial_SendByte(uint8_t Byte)
{
       USART_SendData(USART2, Byte);
    // 将 1 字节数据写入 USART2 发送数据寄存器 DR，启动硬件发送
    while (USART_GetFlagStatus(USART2, USART_FLAG_TXE) == RESET);
    // 阻塞等待 TXE 置位：表示发送数据寄存器已空，可以写入下一个字节
}
/*******************************************************
 * @Function:      int fputc(int ch, FILE *f)
 * @Description:   重定向 C 标准库输出函数至 USART2，使 printf 等函数能通过串口打印调试信息。
 * @Calls:         void Serial_SendByte(uint8_t Byte);
 * @CalledBy:      printf, putchar, puts 等 C 标准库输出接口
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         int ch: 由标准库处理后的待打印字符; FILE *f: 指向文件结构的指针（重定向中忽略）
 * @Output:        将格式化后的字符流通过 USART2 发送至上位机
 * @Return:        int: 返回打印的字符 ch，符合标准库对 fputc 的成功反馈要求
 * @Others:        使用前务必在 MDK 工程设置中勾选 "Use MicroLIB"，否则程序可能会进入半主机模式死机。
 *******************************************************/
int fputc(int ch, FILE *f)
{
    Serial_SendByte((uint8_t)ch);
    // 将标准库输出的单个字符通过 USART2 发送到上位机
    return ch;
    // 返回写入的字符，符合 fputc 标准接口约定，保证 printf 正常工作
}
