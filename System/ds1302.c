#include "ds1302.h"                                                                 // DS1302 驱动头文件（包含引脚宏、结构体定义等）

/****************************************************
*******************
* @Filename: ds1302.c
* @Author: 莫丰源 李嘉兴
* @Version: 1.00
* @Date: 2026-01-16
* @Description:
*   DS1302 串行时钟芯片驱动程序（STM32 标准库版，GPIO 模拟三线接口）。
*   （1）实现功能：
*       - DS1302 初始化（GPIO/空闲电平设置）
*       - DS1302 寄存器读写（单字节读写）
*       - 时间设置/读取（BCD <-> 十进制转换）
*   （2）接口与时序说明：
*       - 使用三线接口：CE(片选)、SCLK(时钟)、IO(数据线，双向)
*       - 数据传输 LSB first（低位先传/先读）
*       - IO 为单线双向：写数据前切换输出，读数据前切换输入
*       - 通过 ds1302_delay() 提供粗略延时以满足时序要求
*   （3）对外接口函数：
*       - DS1302_Init(): 初始化 DS1302 硬件接口
*       - DS1302_SetTime(DS1302_Time* time): 设置时钟时间
*       - DS1302_GetTime(DS1302_Time* time): 读取时钟时间
*       - DS1302_WriteReg(uint8_t addr, uint8_t data): 写寄存器
*       - DS1302_ReadReg(uint8_t addr): 读寄存器
*   （4）注意事项：
*       - 写时间前必须关闭写保护（WP=0），写完再开启写保护（WP=1）
*       - 读操作时必须先将 IO 配置为输入模式，否则可能总线冲突读不到正确数据
*       - 延时循环与主频/优化有关，若读取不稳定需调整 ds1302_delay() 循环次数
* @History
*   @reviseauthor: （填写）
*   @revisedate: （填写）
*   @modification: （填写修改内容）
*****************************************************/

/****************************************************
*******************
* @Function: void ds1302_delay(void)
* @Description:
*   DS1302 通信时序延时函数（微秒级粗略延时），用于保证 IO 翻转满足 DS1302 时序要求。
* @Calls: 无
* @CalledBy:
*   DS1302_WriteByte();
*   DS1302_ReadByte();
*   DS1302_WriteReg();
*   DS1302_ReadReg();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: 无
* @Return: 无
* @Others:
*   该延时为粗略循环延时，与主频/编译优化有关，若时序不稳定需调整循环次数或改用定时器延时。
*****************************************************/
void ds1302_delay(void)
{
    uint8_t i = 10;                                                                 
    // 延时循环计数变量（数值越大延时越长）
    while(i--);                                                                     
    // 空循环延时（用于满足 DS1302 时序）
}

/****************************************************
*******************
* @Function: void DS1302_IO_OUT(void)
* @Description:
*   配置 DS1302 IO 引脚为推挽输出模式（用于 MCU 向 DS1302 发送数据）。
* @Calls:
*   GPIO_Init();
* @CalledBy:
*   DS1302_WriteByte();
*   DS1302_ReadReg();（读完后恢复输出）
*   DS1302_Init();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: IO 引脚模式被配置为输出
* @Return: 无
* @Others:
*   DS1302 的 IO 为单线双向数据线，写数据前必须切换为输出模式。
*****************************************************/
void DS1302_IO_OUT(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;                                            
    // GPIO 初始化结构体（配置 IO 引脚模式用）
    GPIO_InitStructure.GPIO_Pin = DS1302_IO_PIN;                                    
    // 选择 DS1302 IO 引脚
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;                                
    // 推挽输出模式（单总线输出数据）
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;                               
    // 输出速度 50MHz（标准库配置项）
    GPIO_Init(DS1302_GPIO_PORT, &GPIO_InitStructure);                               
    // 初始化 DS1302 IO 为输出模式
}

/****************************************************
*******************
* @Function: void DS1302_IO_IN(void)
* @Description:
*   配置 DS1302 IO 引脚为上拉输入模式（用于 MCU 从 DS1302 读取数据）。
* @Calls:
*   GPIO_Init();
* @CalledBy:
*   DS1302_ReadByte();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: IO 引脚模式被配置为输入
* @Return: 无
* @Others:
*   DS1302 读数据时 MCU 必须释放 IO 线（切换为输入），否则总线会冲突导致读不到正确数据。
*****************************************************/
void DS1302_IO_IN(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;                                            
    // GPIO 初始化结构体（配置 IO 引脚模式用）
    GPIO_InitStructure.GPIO_Pin = DS1302_IO_PIN;                                    
    // 选择 DS1302 IO 引脚
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;                                   
    // 上拉输入模式（释放总线并读取 DS1302 输出）
    GPIO_Init(DS1302_GPIO_PORT, &GPIO_InitStructure);                               
    // 初始化 DS1302 IO 为输入模式
}

/****************************************************
*******************
* @Function: uint8_t DecToBCD(uint8_t dec)
* @Description:
*   十进制转 BCD 码（DS1302 寄存器采用 BCD 格式存储时间数据）。
* @Calls: 无
* @CalledBy:
*   DS1302_SetTime();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   dec：十进制数值（0~99）
* @Output: 无
* @Return:
*   返回对应的 BCD 编码（高4位为十位，低4位为个位）
* @Others:
*   仅适用于 0~99 范围数据，超范围可能产生错误编码。
*****************************************************/
uint8_t DecToBCD(uint8_t dec)
{
    return ((dec / 10) << 4) | (dec % 10);                                          
    // 十进制转 BCD：十位放高4位，个位放低4位
}

/****************************************************
*******************
* @Function: uint8_t BCDToDec(uint8_t bcd)
* @Description:
*   BCD 码转十进制（从 DS1302 读到的寄存器值需要转十进制使用/显示）。
* @Calls: 无
* @CalledBy:
*   DS1302_GetTime();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   bcd：BCD 编码（高4位十位，低4位个位）
* @Output: 无
* @Return:
*   返回十进制数值
* @Others:
*   若输入不是标准 BCD（每4位>9），结果无意义。
*****************************************************/
uint8_t BCDToDec(uint8_t bcd)
{
    return ((bcd >> 4) * 10) + (bcd & 0x0F);                                        
    // BCD 转十进制：十位*10 + 个位
}

/****************************************************
*******************
* @Function: void DS1302_WriteByte(uint8_t dat)
* @Description:
*   向 DS1302 发送 1 个字节数据（低位先发送，符合 DS1302 时序）。
* @Calls:
*   DS1302_IO_OUT();
*   GPIO_SetBits();
*   GPIO_ResetBits();
*   ds1302_delay();
* @CalledBy:
*   DS1302_WriteReg();
*   DS1302_ReadReg();（发送读地址）
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   dat：待发送字节数据
* @Output: 无
* @Return: 无
* @Others:
*   DS1302 为低位优先（LSB first），每一位在 SCLK 上升沿锁存。
*****************************************************/
void DS1302_WriteByte(uint8_t dat)
{
    uint8_t i;                                                                      
    // 位循环计数（发送8位）
    DS1302_IO_OUT();                                                                
    // 切换 IO 为输出模式（准备驱动数据线）
    for (i = 0; i < 8; i++)                                                         
    // 循环发送 8 位数据（LSB->MSB）
    {
        GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                          
        // SCLK 拉低（准备写当前位）
        ds1302_delay();                                                             
        // 时序延时（保证稳定）
        if (dat & 0x01)                                                             
        // 判断当前最低位是否为1（DS1302 低位先发）
        {
            GPIO_SetBits(DS1302_GPIO_PORT, DS1302_IO_PIN);                          
            // IO 输出高电平（发送1）
        }
        else
        {
            GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_IO_PIN);                        
            // IO 输出低电平（发送0）
        }

        dat >>= 1;                                                                  
        // 数据右移一位（准备下一位）
        GPIO_SetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                            
        // SCLK 拉高（DS1302 在上升沿锁存该位）
        ds1302_delay();                                                             
        // 时序延时（保证锁存稳定）
    }
}

/****************************************************
*******************
* @Function: uint8_t DS1302_ReadByte(void)
* @Description:
*   从 DS1302 读取 1 个字节数据（低位先读取）。
* @Calls:
*   DS1302_IO_IN();
*   GPIO_ReadInputDataBit();
*   GPIO_SetBits();
*   GPIO_ResetBits();
*   ds1302_delay();
* @CalledBy:
*   DS1302_ReadReg();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: 无
* @Return:
*   读取到的 8 位数据
* @Others:
*   读操作前必须切换 IO 为输入模式，释放总线，否则会与 DS1302 输出冲突导致读错。
*****************************************************/
uint8_t DS1302_ReadByte(void)
{
    uint8_t i, dat = 0;                                                             
    // i：位循环计数；dat：接收数据缓存（初值0）
    DS1302_IO_IN();                                                                 
    // 切换 IO 为输入模式（释放数据线由 DS1302 驱动）
    for (i = 0; i < 8; i++)                                                         
    // 循环读取 8 位数据（LSB->MSB）
    {
        dat >>= 1;                                                                  
        // 右移一位（为写入最高位腾出位置，配合下面 OR 0x80）
        GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                          
        // SCLK 拉低（DS1302 在此时准备输出数据位）
        ds1302_delay();                                                             
        // 时序延时（等待数据稳定）

        if (GPIO_ReadInputDataBit(DS1302_GPIO_PORT, DS1302_IO_PIN))                 
        // 读取 IO 电平（为1表示当前位为1）
        {
            dat |= 0x80;                                                            
            // 置最高位为1（配合 dat>>=1 实现低位先读的拼装）
        }
        GPIO_SetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                            
        // SCLK 拉高（完成一位读周期）
        ds1302_delay();                                                             
        // 时序延时（保证周期满足要求）
    }
    return dat;                                                                     
    // 返回读取到的字节数据
}

/****************************************************
*******************
* @Function: void DS1302_WriteReg(uint8_t addr, uint8_t data)
* @Description:
*   向 DS1302 指定寄存器写入 1 字节数据：
*   - CE 拉高开始通信；
*   - 发送写地址；
*   - 发送数据；
*   - CE 拉低结束通信。
* @Calls:
*   GPIO_SetBits();
*   GPIO_ResetBits();
*   DS1302_WriteByte();
*   ds1302_delay();
* @CalledBy:
*   DS1302_SetTime();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   addr：寄存器写地址（最低位应为0）
*   data：待写入的数据
* @Output: 无
* @Return: 无
* @Others:
*   写寄存器前需确保关闭写保护（0x8E 写 0x00）。
*****************************************************/
void DS1302_WriteReg(uint8_t addr, uint8_t data)
{
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                
    // CE 先拉低（确保处于空闲状态）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                              
    // SCLK 拉低（时钟初始为低）
    ds1302_delay();                                                                 
    // 时序延时（满足 CE/SCLK 建立时间）
    GPIO_SetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                  
    // CE 拉高（开始一次 DS1302 通信）
    ds1302_delay();                                                                 
    // 时序延时（确保 DS1302 进入通信状态）
    DS1302_WriteByte(addr);                                                         
    // 发送寄存器地址（写地址）
    DS1302_WriteByte(data);                                                         
    // 发送写入数据
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                
    // CE 拉低（结束通信）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                              
    // SCLK 拉低（释放时钟线）
}

/****************************************************
*******************
* @Function: uint8_t DS1302_ReadReg(uint8_t addr)
* @Description:
*   从 DS1302 指定寄存器读取 1 字节数据：
*   - CE 拉高开始通信；
*   - 发送读地址；
*   - 读取数据；
*   - CE 拉低结束通信；
*   - 恢复 IO 为输出模式，避免数据线浮空。
* @Calls:
*   GPIO_SetBits();
*   GPIO_ResetBits();
*   DS1302_WriteByte();
*   DS1302_ReadByte();
*   DS1302_IO_OUT();
*   ds1302_delay();
* @CalledBy:
*   DS1302_GetTime();
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   addr：寄存器读地址（最低位应为1）
* @Output: 无
* @Return:
*   读取到的寄存器数据
* @Others:
*   读完后建议恢复 IO 输出，避免 IO 引脚长期输入导致浮空或受干扰。
*****************************************************/
uint8_t DS1302_ReadReg(uint8_t addr)
{
    uint8_t data;                                                                   
    // 读取数据缓存变量
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                
    // CE 拉低（确保空闲）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                              
    // SCLK 拉低（时钟初始为低）
    ds1302_delay();                                                                 
    // 时序延时（满足建立时间）
    GPIO_SetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                  
    // CE 拉高（开始通信）
    ds1302_delay();                                                                 
    // 时序延时（确保 DS1302 准备好）
    DS1302_WriteByte(addr);                                                         
    // 发送寄存器读地址
    data = DS1302_ReadByte();                                                       
    // 读取寄存器数据字节
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                
    // CE 拉低（结束通信）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                              
    // SCLK 拉低（释放时钟线）
    DS1302_IO_OUT();                                                                
    // 恢复 IO 为输出模式（避免数据线浮空/避免下一次写入前忘记切换）
    return data;                                                                    
    // 返回读取到的数据
}

/****************************************************
*******************
* @Function: void DS1302_Init(void)
* @Description:
*   初始化 DS1302 硬件接口 GPIO：
*   - 使能 DS1302 所在 GPIO 端口时钟；
*   - 配置 SCLK、CE 为推挽输出；
*   - 配置 IO 初始为输出；
*   - 设置 CE=0，SCLK=0 作为空闲状态。
* @Calls:
*   RCC_APB2PeriphClockCmd();
*   GPIO_Init();
*   GPIO_ResetBits();
*   DS1302_IO_OUT();
* @CalledBy:
*   系统初始化阶段（main() 中调用一次）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input: 无
* @Output: 无
* @Return: 无
* @Others:
*   若 IO 引脚与 CE/SCLK 不在同一端口，需分别使能对应 GPIO 时钟并分端口初始化。
*****************************************************/
void DS1302_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;                                            
    // GPIO 初始化结构体（配置 CE/SCLK/IO 引脚用）
    RCC_APB2PeriphClockCmd(DS1302_RCC, ENABLE);                                      
    // 使能 DS1302 所在 GPIO 端口时钟
    GPIO_InitStructure.GPIO_Pin = DS1302_SCLK_PIN | DS1302_CE_PIN;                  
    // 选择 SCLK 与 CE 引脚（IO 单独配置）
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;                                
    // 推挽输出模式（驱动 CE/SCLK）
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;                               
    // 输出速度 50MHz（标准库配置项）
    GPIO_Init(DS1302_GPIO_PORT, &GPIO_InitStructure);                               
    // 初始化 DS1302 的 SCLK/CE 引脚为输出
    DS1302_IO_OUT();                                                                
    // 初始化 IO 引脚为输出模式（默认由 MCU 驱动）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_CE_PIN);                                
    // CE 置低（空闲状态）
    GPIO_ResetBits(DS1302_GPIO_PORT, DS1302_SCLK_PIN);                              
    // SCLK 置低（空闲状态）
}

/****************************************************
*******************
* @Function: void DS1302_SetTime(DS1302_Time* time)
* @Description:
*   设置 DS1302 时间寄存器：
*   - 先关闭写保护（WP=0）；
*   - 将秒/分/时/日/月/年按 BCD 写入对应寄存器；
*   - 写完后重新开启写保护（WP=1）。
* @Calls:
*   DS1302_WriteReg();
*   DecToBCD();
* @CalledBy:
*   上层应用（设置时间界面保存时调用）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   time：时间结构体指针（year/month/day/hour/minute/second）
* @Output: 无
* @Return: 无
* @Others:
*   DS1302 的年寄存器通常为 0~99（对应 2000~2099 需上层显示时自行加 2000）。
*****************************************************/
void DS1302_SetTime(DS1302_Time* time)
{
    DS1302_WriteReg(0x8E, 0x00);                                                    
    // 关闭写保护（允许写入时间寄存器）
    DS1302_WriteReg(0x80, DecToBCD(time->second));                                  
    // 写入秒寄存器（BCD 格式）
    DS1302_WriteReg(0x82, DecToBCD(time->minute));                                  
    // 写入分寄存器（BCD 格式）
    DS1302_WriteReg(0x84, DecToBCD(time->hour));                                    
    // 写入时寄存器（BCD 格式）
    DS1302_WriteReg(0x86, DecToBCD(time->day));                                     
    // 写入日寄存器（BCD 格式）
    DS1302_WriteReg(0x88, DecToBCD(time->month));                                   
    // 写入月寄存器（BCD 格式）
    DS1302_WriteReg(0x8C, DecToBCD(time->year));                                    
    // 写入年寄存器（BCD 格式，0~99）
    DS1302_WriteReg(0x8E, 0x80);                                                    
    // 开启写保护（防止误写）
}

/****************************************************
*******************
* @Function: void DS1302_GetTime(DS1302_Time* time)
* @Description:
*   读取 DS1302 当前时间寄存器：
*   - 从秒/分/时/日/月/年寄存器读取 BCD；
*   - 转换为十进制填入 time 结构体。
* @Calls:
*   DS1302_ReadReg();
*   BCDToDec();
* @CalledBy:
*   上层应用（主界面刷新时间显示时周期调用）。
* @TableAccessed: 无
* @TableUpdated: 无
* @Input:
*   time：时间结构体指针（用于输出读取结果）
* @Output:
*   time->year/month/day/hour/minute/second 被更新
* @Return: 无
* @Others:
*   若秒寄存器最高位 CH=1（时钟停止），读取到的秒值会异常，上层可加检查处理。
*****************************************************/
void DS1302_GetTime(DS1302_Time* time)
{
    time->second = BCDToDec(DS1302_ReadReg(0x81));                                  
    // 读取秒寄存器并转十进制（读地址最低位为1）
    time->minute = BCDToDec(DS1302_ReadReg(0x83));                                  
    // 读取分寄存器并转十进制
    time->hour   = BCDToDec(DS1302_ReadReg(0x85));                                  
    // 读取时寄存器并转十进制
    time->day    = BCDToDec(DS1302_ReadReg(0x87));                                  
    // 读取日寄存器并转十进制
    time->month  = BCDToDec(DS1302_ReadReg(0x89));                                  
    // 读取月寄存器并转十进制
    time->year   = BCDToDec(DS1302_ReadReg(0x8D));                                  
    // 读取年寄存器并转十进制
}
