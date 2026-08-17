/*******************************************************
 * @Filename: lcd12864.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.00
 * @Date: 2026-01-16
 * @Description: 
 * 1. 实现 ST7920 控制器的串行驱动逻辑，支持图形与文本显示;
 * 2. 采用 GPIO 模拟三线串行时序：CS(片选)、SID(数据)、CLK(时钟);
 * 3. 针对 STM32F103 优化，提供清屏、初始化及指定坐标字符串显示功能;
 * 4. 配合信号发生器项目，实现波形界面与万年历界面的底层渲染。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-16 23:55:00
 * @modification: 
 * 1. 完善函数注释块，增加 @Calls 与 @CalledBy 逻辑描述;
 * 2. 优化 ShowString 函数的坐标映射算法，适配 128x64 分辨率;
 * 3. 统一代码缩进与对齐格式，匹配工程标准样例手册。
 *******************************************************/
#include "lcd12864.h"        
// LCD12864 驱动头文件（包含引脚宏/函数声明等）

/****************************************************
*******************
* @Function: static void LCD_Delay_us(u32 us)
* @Description:
*   LCD 串行通信用的短延时函数（粗略微秒级延时），用于满足 CLK/SID 的建立保持时间。
* @Calls: 无
* @CalledBy:
*   LCD12864_SendByte()
*   LCD12864_Init()
*   LCD12864_Clear()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   us：延时计数（与主频/优化有关，为粗略延时）
* @Output: 无
* @Return: 无
* @Others:
*   若主频或编译优化变化导致时序不稳定，可调整循环次数或改用定时器精确延时。
*****************************************************/
static void LCD_Delay_us(u32 us)
{
    while(us--);                                                              
    // 空循环延时（粗略延时，满足时序）
}

/****************************************************
*******************
* @Function: void LCD12864_SendByte(u8 byte, u8 startByte)
* @Description:
*   向 LCD12864（ST7920）发送一个字节（串行协议，GPIO 模拟时序）：
*   - 先发送起始字节（0xF8=写命令，0xFA=写数据）
*   - 再发送数据字节的高4位（补0扩展为8位发送）
*   - 再发送数据字节的低4位（补0扩展为8位发送）
* @Calls:
*   LCD_Delay_us()
*   LCD_CS_1/LCD_CS_0（片选控制宏）
*   LCD_CLK_1/LCD_CLK_0（时钟控制宏）
*   LCD_SID_1/LCD_SID_0（数据控制宏）
* @CalledBy:
*   LCD12864_WriteCmd()
*   LCD12864_WriteData()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   byte：待发送的8位数据（命令或数据）
*   startByte：起始字节（0xF8 写命令，0xFA 写数据）
* @Output: 无
* @Return: 无
* @Others:
*   本实现按 ST7920 串行时序：每次发送 8bit 起始 + 8bit(高4位+0填充) + 8bit(低4位+0填充)。
*****************************************************/
void LCD12864_SendByte(u8 byte, u8 startByte)
{
    u8 i;                                                                     
    // 位循环计数变量（用于输出 8 个时钟）
    LCD_CS_1;                                                                 
    // 片选拉高（选中 LCD）
    LCD_CLK_0;                                                                
    // 时钟线初始化为低电平（准备发送）
    for(i=0; i<8; i++)                                                        
    // 第1段：发送起始字节（区分命令/数据）
    {
        if(startByte & 0x80) LCD_SID_1;                                        
        // 起始字节当前位为1则输出高电平
        else                 LCD_SID_0;                                       
        // 起始字节当前位为0则输出低电平
        LCD_CLK_1;                                                           
        // 时钟上升沿（LCD 读取 SID 数据）
        LCD_Delay_us(10);                                                     
        // 时序延时（保证建立保持时间）
        LCD_CLK_0;                                                           
        // 时钟拉低（完成一个时钟周期）
        startByte <<= 1;                                                     
        // 起始字节左移一位（准备发送下一位）
    }

    u8 highNibble = byte & 0xF0;                                              
    // 取数据字节高4位（用于后续发送）

    for(i=0; i<8; i++)                                                        
    // 第2段：发送高4位（后4位补0，共发送8位）
    {
        if(i < 4)                                                             
        // 前4个时钟发送数据位（高4位）
        {
            if(highNibble & 0x80) LCD_SID_1;                                  
            // 当前位为1则输出高电平
            else                  LCD_SID_0;                                  
            // 当前位为0则输出低电平
            highNibble <<= 1;                                                 
            // 高4位数据左移（准备下一位）
        }
        else                                                                  
        // 后4个时钟发送补0位（对齐 ST7920 发送格式）
        {
            LCD_SID_0;                                                        
            // 补0（固定输出0）
        }
        LCD_CLK_1;                                                            
        // 时钟上升沿（LCD 采样数据）
        LCD_Delay_us(5);                                                      
        // 时序延时
        LCD_CLK_0;                                                            
        // 时钟拉低（完成当前位发送）
    }
    u8 lowNibble = (byte << 4) & 0xF0;                                        
    // 取数据字节低4位并左移到高位位置（便于逐位发送）
    for(i=0; i<8; i++)                                                        
    // 第3段：发送低4位（后4位补0，共发送8位）
    {
        if(i < 4)                                                             
        // 前4个时钟发送数据位（低4位）
        {
            if(lowNibble & 0x80) LCD_SID_1;                                   
            // 当前位为1则输出高电平
            else                 LCD_SID_0;                                   
            // 当前位为0则输出低电平
            lowNibble <<= 1;                                                  
            // 低4位数据左移（准备下一位）
        }
        else                                                                  
        // 后4个时钟发送补0位（对齐 ST7920 发送格式）
        {
            LCD_SID_0;                                                        
            // 补0（固定输出0）
        }
        LCD_CLK_1;                                                            
        // 时钟上升沿（LCD 采样数据）
        LCD_Delay_us(5);                                                      
        // 时序延时
        LCD_CLK_0;                                                            
        // 时钟拉低（完成当前位发送）
    }

    LCD_CS_0;                                                                 
    // 片选拉低（结束一次串行传输）
}

/****************************************************
*******************
* @Function: void LCD12864_WriteCmd(u8 cmd)
* @Description:
*   向 LCD 发送指令（封装函数），内部使用起始字节 0xF8。
* @Calls:
*   LCD12864_SendByte()
* @CalledBy:
*   LCD12864_Init()
*   LCD12864_Clear()
*   LCD12864_ShowString()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   cmd：LCD 指令字节
* @Output: 无
* @Return: 无
* @Others:
*   0xF8 表示“写命令”起始字节。
*****************************************************/
void LCD12864_WriteCmd(u8 cmd)
{
    LCD12864_SendByte(cmd, 0xF8);                                              
    // 发送命令字节（起始字节 0xF8）
}

/****************************************************
*******************
* @Function: void LCD12864_WriteData(u8 data)
* @Description:
*   向 LCD 写显示数据（封装函数），内部使用起始字节 0xFA。
* @Calls:
*   LCD12864_SendByte()
* @CalledBy:
*   LCD12864_ShowString()
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   data：LCD 数据字节（ASCII/图形数据等）
* @Output: 无
* @Return: 无
* @Others:
*   0xFA 表示“写数据”起始字节。
*****************************************************/
void LCD12864_WriteData(u8 data)
{
    LCD12864_SendByte(data, 0xFA);                                             
    // 发送数据字节（起始字节 0xFA）
}

/****************************************************
*******************
* @Function: void LCD12864_Init(void)
* @Description:
*   LCD12864 初始化函数：
*   - 使能 GPIO 时钟；
*   - 配置 CS/SID/CLK 为推挽输出；
*   - 上电延时等待 LCD 稳定；
*   - 发送初始化指令：基本指令集、开显示、清屏、地址自增等。
* @Calls:
*   RCC_APB2PeriphClockCmd()
*   GPIO_Init()
*   LCD_Delay_us()
*   LCD12864_WriteCmd()
* @CalledBy:
*   系统初始化阶段（main() 中调用一次）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: LCD 进入可显示状态
* @Return: 无
* @Others:
*   清屏指令耗时较长，需要更长延时等待执行完成。
*****************************************************/
void LCD12864_Init(void)
{
    // 1. 开启 GPIOA 时钟 (PA11/12/13/15 都在这里)
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);
    
    GPIO_InitTypeDef GPIO_InitStructure;
    
    // --- 核心修改点：必须把 GPIO_Pin_11 加进去一起初始化 ---
    GPIO_InitStructure.GPIO_Pin = LCD_CS_PIN | LCD_SID_PIN | LCD_CLK_PIN | GPIO_Pin_11; 
    
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;      // 推挽输出
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    
    // 初始化 GPIOA 端口
    GPIO_Init(GPIOA, &GPIO_InitStructure); 

    // 2. 初始化完成后，立即点亮背光
    LCD_BL_ON(); 

    // 3. LCD 指令初始化流程
    LCD_Delay_us(50000); 
    LCD12864_WriteCmd(0x30); // 基本指令集
    LCD_Delay_us(100); 
    LCD12864_WriteCmd(0x0C); // 开显示
    LCD_Delay_us(100); 
    LCD12864_WriteCmd(0x01); // 清屏
    LCD_Delay_us(10000); 
    LCD12864_WriteCmd(0x06); // 地址自增
    
    // 4. 清除图形显存残影，解决 34 行乱码
    LCD12864_Clear_GDRAM(); 
}

/****************************************************
*******************
* @Function: void LCD12864_Clear(void)
* @Description:
*   LCD 清屏函数（发送清屏指令并等待执行完成）。
* @Calls:
*   LCD12864_WriteCmd()
*   LCD_Delay_us()
* @CalledBy:
*   上层界面刷新/初始化等需要清屏的位置。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: LCD 显示内容清空
* @Return: 无
* @Others:
*   清屏指令执行时间较长，必须等待足够时间。
*****************************************************/
void LCD12864_Clear(void)
{
    LCD12864_WriteCmd(0x01);                                                    
    // 发送清屏指令
    LCD_Delay_us(10000);                                                       
    // 等待清屏执行完成
}

/****************************************************
*******************
* @Function: void LCD12864_ShowString(u8 x, u8 y, char *str)
* @Description:
*   在 LCD 指定位置显示字符串（当前实现按字节写入，适合 ASCII 字符串）。
*   - ST7920 文本模式的行地址映射非连续，需要根据行号选择基地址；
*   - 设置 DDRAM 地址后，循环写入数据字节。
* @Calls:
*   LCD12864_WriteCmd()
*   LCD12864_WriteData()
* @CalledBy:
*   上层界面显示函数（如时间日期显示、菜单显示等）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   x：列坐标（0~7，按汉字位置理解；ASCII 每个字符占半格需上层自行规划）
*   y：行坐标（0~3，共4行）
*   str：待显示字符串（以 '\0' 结束）
* @Output: LCD 对应位置显示字符串
* @Return: 无
* @Others:
*   若要真正支持中文（双字节编码）或图形模式，需要额外字库/图形RAM写入逻辑。
*****************************************************/
void LCD12864_ShowString(u8 x, u8 y, char *str)
{
    u8 addr;                                                                  
    // DDRAM 地址变量（用于设置显示位置）
    switch(y)                                                                 
    // 根据行号选择 ST7920 对应行的起始地址
    {
        case 0: addr = 0x80; break;                                           
        // 第1行起始地址
        case 1: addr = 0x90; break;                                           
        // 第2行起始地址
        case 2: addr = 0x88; break;                                           
        // 第3行起始地址
        case 3: addr = 0x98; break;                                           
        // 第4行起始地址
        default: addr = 0x80; break;                                          
        // 参数异常时默认第1行
    }

    addr += x;                                                                
    // 加上列偏移（移动到目标列）
    LCD12864_WriteCmd(addr);                                                  
    // 设置 DDRAM 地址（指定显示位置）
    while(*str != '\0')                                                       
    // 循环输出字符串直到结束符
    {
        LCD12864_WriteData(*str);                                             
        // 写入当前字符到 LCD 显示RAM
        str++;                                                                
        // 指针后移，准备输出下一个字符
    }
}
/*******************************************************
 * @Function:      void LCD12864_Draw_16x16(u8 x, u8 y, const u8 *font)
 * @Description:   在 LCD12864 的图形模式(GDRAM)下绘制一个 16x16 的点阵汉字。
 * @Calls:         void LCD12864_WriteCmd(uint8_t cmd);
 * void LCD12864_WriteData(uint8_t data);
 * @CalledBy:      无（未被调用）
 * @TableAccessed: 无
 * @TableUpdated:  LCD 硬件图形显存 (GDRAM)
 * @Input:         u8 x: 水平像素坐标 (0-127，建议为16的倍数)
 * u8 y: 垂直像素坐标 (0-63)
 * const u8 *font: 指向 32 字节汉字点阵数组的指针
 * @Output:        LCD 屏幕特定位置显示 16x16 点阵图形
 * @Return:        无
 * @Others:        ST7920 图形模式采用分屏坐标逻辑，写入时需遵循先 Y 后 X 的顺序
 *******************************************************/
void LCD12864_Draw_16x16(u8 x, u8 y, const u8 *font)
{
    u8 i;
    // 定义循环变量，用于遍历 16 行点阵数据
    u8 addr_x = x / 16; 
    // 计算 X 轴的字地址索引：由于 ST7920 每 16 位为一个地址，故像素坐标需除以 16

    LCD12864_WriteCmd(0x34); 
    // 进入扩充指令集（RE=1），同时关闭绘图显示，防止地址切换时产生屏幕闪烁
    
    for(i = 0; i < 16; i++) 
    // 开启 16 轮循环，逐行写入汉字的纵向像素点阵
    {
        if((y + i) < 32)
        // 逻辑判定：检查当前绘制行是否处于 LCD 的上半屏区域（0-31行）
        {
            LCD12864_WriteCmd(0x80 + (y + i)); 
            // 设定上半屏的 Y 地址（垂直坐标）
            LCD12864_WriteCmd(0x80 + addr_x);  
            // 设定上半屏的 X 地址（水平字地址）
        }
        else
        // 分支判定：当前绘制行处于 LCD 的下半屏区域（32-63行）
        {
            LCD12864_WriteCmd(0x80 + (y + i - 32)); 
            // 设定下半屏的 Y 地址（需减去 32 偏移量）
            LCD12864_WriteCmd(0x88 + addr_x);       
            // 设定下半屏的 X 地址（起始基地址为 0x88）
        }
        
        LCD12864_WriteData(font[i * 2]);     
        // 硬件写入：发送当前行的高位 8 位（Left Byte）点阵数据
        LCD12864_WriteData(font[i * 2 + 1]); 
        // 硬件写入：发送当前行的低位 8 位（Right Byte）点阵数据
    }
    
    LCD12864_WriteCmd(0x36); 
    // 发送开启绘图显示指令，使 GDRAM 内存中的数据一次性呈现在屏幕上
    LCD12864_WriteCmd(0x30); 
    // 切回基本指令集模式（RE=0），确保后续文本模式显示不受干扰
}

/*******************************************************
 * @Function:      void LCD12864_Clear_GDRAM(void)
 * @Description:   彻底清除 LCD12864 的图形显存 (GDRAM)，解决界面残留与显示花屏问题。
 * @Calls:         void LCD12864_WriteCmd(uint8_t cmd);
 * void LCD_Delay_us(uint32_t us);
 * void LCD12864_WriteData(uint8_t data);
 * @CalledBy:      LCD12864_Init
 * main
 * Calendar_App_Task
 * Handle_Key_Event
 * @TableAccessed: 无
 * @TableUpdated:  LCD 硬件图形显存 (GDRAM)
 * @Input:         无
 * @Output:        LCD 图形显存清零，屏幕绘图内容消失
 * @Return:        无
 * @Others:        操作 GDRAM 必须进入扩充指令集，结束后需双重保险切回基本指令集。
 *******************************************************/
void LCD12864_Clear_GDRAM(void)
{
    u8 x, y;
    // 定义局部变量用于遍历显存的 X 轴（字）和 Y 轴（像素行）坐标

    LCD12864_WriteCmd(0x34); 
    // 发送指令：进入扩充指令集模式 (RE=1) 以获取 GDRAM 读写权限
    LCD_Delay_us(150); 
    // 硬件延时：确保 RE 标志位在芯片内部稳定置位

    for (y = 0; y < 32; y++)
    // 逻辑循环：ST7920 物理上分上下屏，每部分各 32 行
    {
        LCD12864_WriteCmd(0x80 + y);
        // 硬件操作：设定上半屏 Y 轴坐标（垂直地址 0x80-0x9F）
        LCD12864_WriteCmd(0x80);
        // 硬件操作：设定上半屏 X 轴起始字地址（水平地址 0x80）
        
        for (x = 0; x < 16; x++) 
        // 嵌套循环：每行包含 16 个字地址，覆盖 128 像素宽度
        { 
            LCD12864_WriteData(0x00); 
            // 显存填充：连续写入 16 位空数据（0x0000）以抹除图形点阵
            LCD_Delay_us(20); 
            // 通讯延时：防止在高速 SPI 模式下由于写入过快导致丢包
        }

        LCD12864_WriteCmd(0x80 + y);
        // 硬件操作：设定下半屏 Y 轴坐标（共享 Y 轴地址空间）
        LCD12864_WriteCmd(0x88);
        // 硬件操作：设定下半屏 X 轴起始字地址（水平地址从 0x88 开始）
        
        for (x = 0; x < 16; x++) 
        // 嵌套循环：对下半屏同行的 16 个字地址进行清理
        { 
            LCD12864_WriteData(0x00); 
            // 显存填充：写入空数据实现全屏物理清零
            LCD_Delay_us(20); 
            // 微秒延时：维持串行通讯稳定性
        }
    }

    LCD12864_WriteCmd(0x30); LCD_Delay_us(150);
    // 指令复位：首次尝试切回基本指令集 (RE=0) 并给足延时时间
    LCD12864_WriteCmd(0x30); LCD_Delay_us(150);
    // 指令保险：针对低速兼容屏或干扰环境，二次确认切回文本模式

    LCD12864_WriteCmd(0x0C); 
    // 硬件配置：在完成图形显存清理后重新开启显示开关
    LCD_Delay_us(150);
    // 稳定延时：等待屏幕控制逻辑重新同步
}
/*******************************************************
 * @Function:      void LCD12864_SetSleep(uint8_t sleep)
 * @Description:   控制 LCD12864 进入或退出休眠状态，同步操作指令寄存器与背光硬件引脚。
 * @Calls:         void LCD12864_WriteCmd(uint8_t cmd);
 * void GPIO_ResetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * void GPIO_SetBits(GPIO_TypeDef* GPIOx, uint16_t GPIO_Pin);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: 无
 * @TableUpdated:  无
 * @Input:         uint8_t sleep: 1 为进入休眠（息屏），0 为退出休眠（唤醒）
 * @Output:        修改 LCD 内部显示状态位及 PA11 物理引脚电平
 * @Return:        无
 * @Others:        该函数实现了软件指令与硬件背光断电的同步联动，最大化节能
 *******************************************************/
void LCD12864_SetSleep(uint8_t sleep)
{
    if(sleep) 
    // 逻辑判定：检查输入参数是否为 1，即确定是否执行进入休眠流程
    {
        LCD12864_WriteCmd(0x08); 
        // 硬件指令：向 ST7920 发送“关闭显示”指令，停止显存到屏幕的映射
        LCD_BL_OFF();            
        // 硬件控制：通过底层宏操作（GPIO_ResetBits）拉低 PA11，熄灭 LCD 物理背光
    } 
    else 
    // 分支逻辑：输入参数为 0，执行屏幕唤醒流程
    {
        LCD_BL_ON();             
        // 硬件控制：通过底层宏操作（GPIO_SetBits）拉高 PA11，点亮 LCD 物理背光
        LCD12864_WriteCmd(0x0C); 
        // 硬件指令：向 ST7920 发送“开启显示”指令，恢复正常显示状态
    }
}
 /*******************************************************
 * @Function:      void LCD12864_Draw_Bitmap(const u8 *bmp)
 * @Description:   在 128x64 全屏范围内绘制取模图片数据至图形显存 (GDRAM)。
 * @Calls:         void LCD12864_WriteCmd(uint8_t cmd);
 * void LCD12864_WriteData(uint8_t data);
 * void LCD_Delay_us(uint32_t us);
 * @CalledBy:      int main(void);
 * @TableAccessed: bmp (外部图片位图数组)
 * @TableUpdated:  LCD 硬件图形显存 (GDRAM)
 * @Input:         const u8 *bmp: 指向 1024 字节全屏图片点阵数据的指针
 * @Output:        LCD 屏幕全屏展示位图图像
 * @Return:        无
 * @Others:        ST7920 控制器将 64 行垂直高度拆分为上下两个 32 行并行处理块。
 *******************************************************/
void LCD12864_Draw_Bitmap(const u8 *bmp)
{
    u8 x, y;
    // 定义局部循环变量，用于遍历水平字节坐标与垂直像素行

    LCD12864_WriteCmd(0x34); 
    // 发送指令：进入扩充指令集模式 (RE=1) 以获取绘图控制权
    LCD12864_WriteCmd(0x36); 
    // 发送指令：开启绘图显示功能，使 GDRAM 内容可见
    LCD_Delay_us(150); 
    // 硬件延时：确保扩充指令集设置在芯片内部生效稳定

    for (y = 0; y < 32; y++)
    // 开启纵向循环：针对 ST7920 特殊的上下分屏架构，遍历上半部分 32 行垂直高度
    {
        LCD12864_WriteCmd(0x80 + y);    
        // 硬件操作：设定上半屏 Y 地址（垂直像素坐标 0-31）
        LCD12864_WriteCmd(0x80);         
        // 硬件操作：设定上半屏 X 地址（水平起始字地址索引 0x80）
        for (x = 0; x < 16; x++) 
        // 开启横向循环：遍历 128 像素宽度对应的 16 个 8-bit 数据字节
        { 
            LCD12864_WriteData(bmp[y * 16 + x]); 
            // 硬件写入：将图片数组对应的上半屏点阵数据送入 GDRAM
        }

        LCD12864_WriteCmd(0x80 + y);    
        // 硬件操作：设定下半屏 Y 地址（物理地址与上半屏共享，由 X 地址区分）
        LCD12864_WriteCmd(0x88);         
        // 硬件操作：设定下半屏 X 地址（水平起始地址从 0x88 偏移量开始）
        for (x = 0; x < 16; x++) 
        // 开启横向循环：处理下半屏对应的 16 字节数据宽度
        { 
            LCD12864_WriteData(bmp[(y + 32) * 16 + x]); 
            // 硬件写入：将图片数组后半段（32-63 行）的点阵数据送入显存
        }
    }

    LCD12864_WriteCmd(0x30); 
    // 逻辑复位：退出扩充指令集，切换回基本指令集 (RE=0) 确保护后续文本模式正常
    LCD_Delay_us(150);
    // 稳定延时：等待控制模式切换完成，防止界面产生瞬间毛刺
}
/**
 * @brief  开机 Logo 数据 (128x64 像素)
 * @note   使用 const 关键字确保数据存储在 Flash 中，不占用 RAM
 */
const unsigned char StartUp_Logo[] = {
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x20,0x00,0x00,0x40,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x30,0x00,0x00,0xC0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x38,0x00,0x00,0xE0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x1C,0x1F,0xE1,0xE0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x7E,0xE1,0x31,0xE0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x7F,0x2E,0xA7,0xE0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x6E,0xD5,0x5B,0xE0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x7D,0x55,0x5F,0xA0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x72,0xAA,0xF3,0x60,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x35,0x5A,0x9F,0xE0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x56,0xAB,0x76,0xC0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x51,0x6D,0x15,0x80,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0xA0,0x94,0x2A,0xC0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0xA0,0x70,0x2D,0xA0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x01,0x40,0xC0,0x56,0x60,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x01,0x41,0x81,0xAB,0x40,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x01,0x54,0x05,0x55,0x60,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x02,0xAC,0x19,0x55,0x90,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x01,0x70,0x31,0x2A,0xA0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x40,0xE2,0xD5,0x50,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x03,0xA2,0x4B,0xE8,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x06,0xA6,0x86,0x68,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x2D,0x49,0x87,0xB4,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x2B,0x56,0x32,0x5D,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x58,0xBC,0x7E,0xA6,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x6F,0x60,0x33,0x5D,0x80,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0xAA,0x60,0x32,0xD4,0x80,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x01,0x36,0x10,0x0A,0xB4,0xC0,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x01,0x5A,0x00,0x01,0xEE,0x40,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x03,0x77,0x00,0x03,0x74,0x40,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x01,0xDD,0x00,0x02,0xDA,0xC0,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x01,0xEF,0x00,0x07,0xEF,0x80,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x6B,0x80,0x0D,0x5A,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x7B,0xF0,0x7F,0xFC,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x6D,0xFF,0xAD,0x68,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x76,0xC2,0x37,0xF0,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x63,0xE0,0x1F,0xC0,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x73,0xC0,0x1D,0x00,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x67,0xD8,0xCF,0x00,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x76,0xFD,0xE7,0x80,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x77,0x36,0xA0,0x80,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x00,0x00,0x73,0xFB,0xF0,0x00,0x00,0x01,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x07,0x80,0x00,0x43,0x5F,0xB2,0x00,0x00,0x03,0xC0,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x18,0x00,0x40,0x18,0xC0,0x00,0x00,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0x18,0x19,0xFE,0x1F,0xFC,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x07,0xDF,0x9D,0x36,0x37,0xFC,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x00,0xDF,0x89,0x36,0x30,0xC0,0xCC,0x60,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x04,0xF5,0x81,0x36,0x77,0xF8,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x06,0xB5,0x81,0x36,0xF4,0xC8,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x03,0x84,0x1D,0x36,0x74,0xC8,0xCC,0x60,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x03,0x8C,0x1D,0x36,0x37,0xF8,0xCC,0x60,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x01,0x8E,0x0F,0xF6,0x30,0xC0,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x03,0x8E,0x0F,0xB6,0x36,0xC0,0xFF,0xE0,0x00,0x00,0x00,0x01,
    0x80,0x00,0x00,0x00,0x06,0xDB,0x0C,0x30,0x33,0x80,0x8C,0x60,0x00,0x00,0x00,0x01,
    0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF
};
