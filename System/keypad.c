/******************************************************************************
 * @Filename:      keypad.c
 * @Author:        莫丰源 李嘉兴
 * @Version:       1.00
 * @Date:          2026-01-16
 * @Description:   4x4 矩阵键盘驱动模块。
 *                1) 通过“列输出 + 行输入”的方式扫描按键；
 *                2) 返回键值 1~16（0 表示无按键）；
 *                3) 内置消抖：检测到按下后延时确认，并等待松手后返回键值。
 * @Hardware:      行列连接如下（已将 R3 从 PB8 更换为 PB10）：
 *                - 列线（输出）：C4->PB0, C3->PB1, C2->PB4, C1->PB11
 *                - 行线（输入）：R4->PB9, R3->PB10, R2->PB7, R1->PB6
 * @Note:          1) PB4 默认可能被 JTAG 复用占用，初始化中已禁用 JTAG 释放 PB4；
 *                2) 本模块采用阻塞式消抖与“等待松手”，适用于 100ms 主任务轮询调用；
 *                3) 如需支持长按/连发，可在上层对 KeyNum 做状态机处理。
 ******************************************************************************/

#include "keypad.h"
// 键盘模块头文件（提供 Keypad_Init/Keypad_Scan 声明与 GPIO 定义）
#include "Delay.h"
// 延时模块头文件（使用 Delay_ms() 实现按键消抖与等待松手）

/*******************************************************
 * @Function:      void Keypad_Init(void)
 * @Description:   初始化 4x4 矩阵键盘相关 GPIO，包含引脚重映射与模式配置。
 * @Calls:         void RCC_APB2PeriphClockCmd(u32, FunctionalState);
 * void GPIO_PinRemapConfig(u32, FunctionalState);
 * void GPIO_Init(GPIO_TypeDef*, GPIO_InitTypeDef*);
 * void GPIO_SetBits(GPIO_TypeDef*, u16);
 * @CalledBy:      void Calendar_App_Init(void);
 * @TableAccessed: 无
 * @TableUpdated:  GPIOB 硬件寄存器状态
 * @Input:         无
 * @Output:        初始化键盘矩阵对应的 8 路 GPIO 引脚
 * @Return:        无
 * @Others:        通过禁用 JTAG 释放 PB3/PB4 引脚是确保矩阵键盘正常工作的关键。
 *******************************************************/
void Keypad_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    // 定义 GPIO 初始化结构体变量，用于配置 GPIOB 引脚模式
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB | RCC_APB2Periph_AFIO, ENABLE);
    // 使能 GPIOB 时钟（键盘全部在 GPIOB）并使能 AFIO（用于重映射配置）
    GPIO_PinRemapConfig(GPIO_Remap_SWJ_JTAGDisable, ENABLE);
    // 禁用 JTAG 功能并保留 SWD 调试接口，释放 PB3/PB4 等 JTAG 占用引脚供普通 GPIO 使用
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_11;
    // 选择 4 路列线对应引脚：C4=PB0, C3=PB1, C2=PB4, C1=PB11
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    // 将列线配置为推挽输出，用于逐列输出“低电平”进行扫描
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    // 设置输出速度为 50MHz，满足 GPIO 翻转需要（矩阵键盘对速度不敏感，但规范写全）
    GPIO_Init(GPIOB, &GPIO_InitStructure);
    // 初始化列线引脚方向与输出模式
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_6 | GPIO_Pin_7 | GPIO_Pin_10 | GPIO_Pin_9;
    // 选择 4 路行线对应引脚：R1=PB6, R2=PB7, R3=PB10, R4=PB9
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    // 将行线配置为上拉输入模式，未按下时读到 1，按下闭合后读到 0
    GPIO_Init(GPIOB, &GPIO_InitStructure);
    // 初始化行线引脚方向与输入模式
    GPIO_SetBits(GPIOB, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_11);
    // 默认将所有列线置高，避免上电后误触发与短暂的“扫描态低电平”干扰
}

/*******************************************************
 * @Function:      uint8_t Keypad_Scan(void)
 * @Description:   扫描 4x4 矩阵键盘并返回键值，采用逐列拉低扫描与软件消抖机制。
 * @Calls:         void GPIO_SetBits(GPIO_TypeDef*, u16);
 * void GPIO_ResetBits(GPIO_TypeDef*, u16);
 * u8 GPIO_ReadInputDataBit(GPIO_TypeDef*, u16);
 * void Delay_ms(u32);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         无
 * @Output:        无
 * @Return:        uint8_t: 0 表示无按键按下，1-16 表示对应的矩阵键值
 * @Others:        本函数为阻塞式设计，检测到按键后会进入等待松手循环，防止按键连发。
 *******************************************************/
uint8_t Keypad_Scan(void)
{
    uint8_t KeyNum = 0;
    // 键值返回变量，0 表示当前未检测到按键

    GPIO_SetBits(GPIOB, GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_11);
    // 扫描第 1 列前，先将其它列（PB1/PB4/PB11）拉高，避免串扰
    GPIO_ResetBits(GPIOB, GPIO_Pin_0);
    // 将第 1 列（C4=PB0）拉低，按下该列任意键会把对应行线拉低
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0)
    // 检测第 1 列 + 行 R4（PB9）是否被拉低
    {
        Delay_ms(20);
        // 20ms 延时消抖，过滤按键机械抖动
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0) Delay_ms(20);
        // 等待松手：按住不放则一直阻塞，松手后再返回键值
        KeyNum = 1;
        // 第 1 列第 1 行（R4）映射为键值 1
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0)
    // 检测第 1 列 + 行 R3（PB10）是否被拉低（R3 已改为 PB10）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 5;
        // 第 1 列第 2 行（R3）映射为键值 5
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0)
    // 检测第 1 列 + 行 R2（PB7）是否被拉低
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 9;
        // 第 1 列第 3 行（R2）映射为键值 9
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0)
    // 检测第 1 列 + 行 R1（PB6）是否被拉低
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 13;
        // 第 1 列第 4 行（R1）映射为键值 13
    }

    GPIO_SetBits(GPIOB, GPIO_Pin_0 | GPIO_Pin_4 | GPIO_Pin_11);
    // 扫描第 2 列前，将其它列（PB0/PB4/PB11）拉高，避免串扰
    GPIO_ResetBits(GPIOB, GPIO_Pin_1);
    // 将第 2 列（C3=PB1）拉低
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0)
    // 检测第 2 列 + 行 R4（PB9）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 2;
        // 第 2 列第 1 行映射为键值 2
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0)
    // 检测第 2 列 + 行 R3（PB10）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 6;
        // 第 2 列第 2 行映射为键值 6
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0)
    // 检测第 2 列 + 行 R2（PB7）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 10;
        // 第 2 列第 3 行映射为键值 10
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0)
    // 检测第 2 列 + 行 R1（PB6）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 14;
        // 第 2 列第 4 行映射为键值 14
    }

    GPIO_SetBits(GPIOB, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_11);
    // 扫描第 3 列前，将其它列（PB0/PB1/PB11）拉高
    GPIO_ResetBits(GPIOB, GPIO_Pin_4);
    // 将第 3 列（C2=PB4）拉低（需已禁用 JTAG 释放 PB4）
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0)
    // 检测第 3 列 + 行 R4（PB9）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 3;
        // 第 3 列第 1 行映射为键值 3
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0)
    // 检测第 3 列 + 行 R3（PB10）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 7;
        // 第 3 列第 2 行映射为键值 7
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0)
    // 检测第 3 列 + 行 R2（PB7）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 11;
        // 第 3 列第 3 行映射为键值 11
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0)
    // 检测第 3 列 + 行 R1（PB6）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 15;
        // 第 3 列第 4 行映射为键值 15
    }

    GPIO_SetBits(GPIOB, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4);
    // 扫描第 4 列前，将其它列（PB0/PB1/PB4）拉高
    GPIO_ResetBits(GPIOB, GPIO_Pin_11);
    // 将第 4 列（C1=PB11）拉低
    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0)
    // 检测第 4 列 + 行 R4（PB9）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 4;
        // 第 4 列第 1 行映射为键值 4
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0)
    // 检测第 4 列 + 行 R3（PB10）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 8;
        // 第 4 列第 2 行映射为键值 8
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0)
    // 检测第 4 列 + 行 R2（PB7）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 12;
        // 第 4 列第 3 行映射为键值 12
    }

    if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0)
    // 检测第 4 列 + 行 R1（PB6）
    {
        Delay_ms(20);
        // 消抖确认
        while (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6) == 0) Delay_ms(20);
        // 等待松手
        KeyNum = 16;
        // 第 4 列第 4 行映射为键值 16
    }
    GPIO_SetBits(GPIOB, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_11);
    // 扫描结束后恢复所有列线为高电平，回到空闲状态，避免持续拉低造成误判
    return KeyNum;
    // 返回扫描得到的键值（0 表示无按键，1~16 表示对应按键）
}
//uint8_t Keypad_Scan(void)   //行列反转法版
//{
//    uint8_t KeyNum = 0;
//    // 键值返回变量，0 表示无按键

//    uint8_t r = 0, c = 0;
//    // 行列编号缓存，1~4
//    GPIO_InitTypeDef GPIO_InitStructure;
//    // GPIO 配置结构体
//    GPIO_StructInit(&GPIO_InitStructure);
//    // 关键：把结构体所有字段初始化为默认值，避免垃圾值影响配置
//    uint16_t Rows = GPIO_Pin_6 | GPIO_Pin_7 | GPIO_Pin_10 | GPIO_Pin_9;
//    // R1=PB6,R2=PB7,R3=PB10,R4=PB9
//    uint16_t Cols = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_4 | GPIO_Pin_11;
//    // C4=PB0,C3=PB1,C2=PB4,C1=PB11（PB4 需已释放 JTAG）
//    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
//    // 行线先做输入上拉
//    GPIO_InitStructure.GPIO_Pin = Rows;
//    // 选择行线引脚
//    GPIO_Init(GPIOB, &GPIO_InitStructure);
//    // 应用行线配置
//    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
//    // 列线做推挽输出
//    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
//    // 关键：输出模式必须设置速度
//    GPIO_InitStructure.GPIO_Pin = Cols;
//    // 选择列线引脚
//    GPIO_Init(GPIOB, &GPIO_InitStructure);
//    // 应用列线配置
//    GPIO_ResetBits(GPIOB, Cols);
//    // 所有列拉低，用来判断“哪一行被拉低”
//    Delay_us(50);
//    // 等待电平稳定
//    if ((GPIOB->IDR & Rows) != Rows)
//    // 只要有任意一行被拉低，则不等于全 1 的 Rows
//    {
//        Delay_ms(20);
//        // 消抖
//        if ((GPIOB->IDR & Rows) != Rows)
//        // 二次确认确实按下

//        {
//            if      (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_9)  == 0) r = 1;
//            // R4=PB9

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_10) == 0) r = 2;
//            // R3=PB10

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7)  == 0) r = 3;
//            // R2=PB7

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6)  == 0) r = 4;
//            // R1=PB6

//            GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
//            // 行线改成推挽输出

//            GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
//            // 输出模式必须设置速度

//            GPIO_InitStructure.GPIO_Pin = Rows;
//            // 选择行线引脚

//            GPIO_Init(GPIOB, &GPIO_InitStructure);
//            // 应用行线输出配置

//            GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
//            // 列线改成输入上拉

//            GPIO_InitStructure.GPIO_Pin = Cols;
//            // 选择列线引脚

//            GPIO_Init(GPIOB, &GPIO_InitStructure);
//            // 应用列线输入上拉配置

//            GPIO_ResetBits(GPIOB, Rows);
//            // 行全拉低，用来判断“哪一列被拉低”

//            Delay_us(50);
//            // 等待电平稳定

//            if      (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_0)  == 0) c = 1;
//            // C4=PB0

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_1)  == 0) c = 2;
//            // C3=PB1

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_4)  == 0) c = 3;
//            // C2=PB4

//            else if (GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_11) == 0) c = 4;
//            // C1=PB11

//            if (r != 0 && c != 0)
//            // 行列都识别到

//            {
//                KeyNum = (r - 1) * 4 + c;
//                // 合成 1~16 键值
//            }

//            while ((GPIOB->IDR & Cols) != Cols)
//            // 等待松手：列线全部恢复为 1 才退出

//            {
//            }
//            // 空循环等待松手（也可以加 Delay_ms(1) 降低占用）

//            Delay_ms(20);
//            // 松手后再消抖一次
//        }
//    }

//    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
//    // 扫描结束后建议恢复：行输入上拉
//    GPIO_InitStructure.GPIO_Pin = Rows;
//    // 选择行线引脚
//    GPIO_Init(GPIOB, &GPIO_InitStructure);
//    // 应用行线配置
//    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
//    // 列输出推挽
//    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
//    // 输出速度
//    GPIO_InitStructure.GPIO_Pin = Cols;
//    // 选择列线引脚
//    GPIO_Init(GPIOB, &GPIO_InitStructure);
//    // 应用列线配置
//    GPIO_SetBits(GPIOB, Cols);
//    // 列线恢复为高电平空闲态
//    return KeyNum;
//    // 返回键值
//}
