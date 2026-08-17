/*******************************************************
 * @Filename: env_monitor.c
 * @Author: 莫丰源 李嘉兴
 * @Version: 1.10
 * @Date: 2026-01-16
 * @Description: 
 * 1. 集成 DHT11 传感器实现温湿度数据的周期性采集与处理;
 * 2. 维护温度、湿度及电压的三路历史数据缓冲区，支持滑动窗口显示;
 * 3. 采用 FrameBuffer (1024 字节) 机制实现 LCD12864 图形模式的无闪烁刷新;
 * 4. 提供统一的图形渲染接口，支持正弦波、方波及环境曲线的实时切换绘制。
 * @History
 * @reviseauthor: 莫丰源 李嘉兴
 * @revisedate: 2026-01-16 23:50:00
 * @modification: 
 * 1. 优化图形刷新逻辑，增加扩充指令集 (0x36) 与基本指令集 (0x30) 的无缝切换;
 * 2. 修正 VOLT 模式下的像素映射算法，适配 1-5V 电压量程;
 * 3. 整理全局变量描述块，规范化函数属性标签，匹配工程标准样例手册。
 *******************************************************/

#include "env_monitor.h"
// 环境监测模块头文件（宏定义、显示类型、函数声明等）
#include "dht11.h"
// DHT11 驱动头文件（温湿度读取接口）
#include "lcd12864.h"
// LCD12864 驱动头文件（文字/图形显示底层接口）
#include "stdio.h"
// 标准 IO（sprintf 用于拼接顶部显示字符串）
#include <stdlib.h>
// 标准库（abs() 绝对值函数，用于 Bresenham 画线算法）
#include <string.h>
// 字符串/内存操作（memset 用于清空 frame_buf）
uint8_t Current_Temp = 0;
// 当前温度（实时值），供界面显示或其他模块读取使用
uint8_t Current_Humi = 0;
// 当前湿度（实时值），供界面显示或其他模块读取使用
static DHT11_Data_t dht_data;
// DHT11 采样数据缓存结构体，用于临时存放一次读取到的温湿度
static uint8_t frame_buf[1024];
// LCD 图形显存缓冲区（128*64/8 = 1024 字节），先在 RAM 里绘制，再统一刷新到 LCD
static uint8_t temp_history[GRAPH_WIDTH];
// 温度历史数组（横向长度 GRAPH_WIDTH），用于绘制温度曲线
static uint8_t humi_history[GRAPH_WIDTH];
// 湿度历史数组（横向长度 GRAPH_WIDTH），用于绘制湿度曲线
static uint8_t volt_history[GRAPH_WIDTH];
// 电压“曲线高度”历史数组（横向长度 GRAPH_WIDTH），用于绘制电压曲线（存的是映射后的像素高度）

/*******************************************************
 * @Function:      void Env_Init(void)
 * @Description:   初始化环境监测模块，包含 DHT11 传感器初始化与绘图缓存预填充。
 * @Calls:         void DHT11_Init(void);
 * @CalledBy:      void Calendar_App_Init(void);
 * @TableAccessed: 无
 * @TableUpdated:  temp_history[], humi_history[], volt_history[]
 * @Input:         无
 * @Output:        初始化传感器硬件接口并预置软件历史数据
 * @Return:        无
 * @Others:        预填充 25℃/50% 默认值可防止开机进入曲线界面时出现全零贴底残影。
 *******************************************************/
void Env_Init(void)
{
    DHT11_Init();
    // 初始化 DHT11 传感器（配置引脚、进入空闲状态，为后续读取做准备）
    for (int i = 0; i < GRAPH_WIDTH; i++)
    // 预填充历史数组，使曲线初始有“基线”，避免全 0 贴底不易观察
    {
        temp_history[i] = 25;
        // 温度历史默认值（示例：25℃，可按实际需要调整）
        humi_history[i] = 50;
        // 湿度历史默认值（示例：50%，可按实际需要调整）
        volt_history[i] = 0;
        // 电压曲线默认高度（像素高度=0，对应图形区最底部）
    }
}

/*******************************************************
 * @Function:      void Env_Update_Data(void)
 * @Description:   更新温湿度数据，通过数组左移实现历史数据的滚动更新（FIFO 逻辑）。
 * @Calls:         uint8_t DHT11_Read_Data(DHT11_Data_TypeDef *DHT11_Data);
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: dht_data (传感器读取原始结构体)
 * @TableUpdated:  Current_Temp, Current_Humi, temp_history[], humi_history[]
 * @Input:         无
 * @Output:        无
 * @Return:        无
 * @Others:        建议调用周期为 2s（DHT11 采样物理限制）；若读取失败则维持旧值以保证曲线连续。
 *******************************************************/
void Env_Update_Data(void)
{
    if (DHT11_Read_Data(&dht_data))
    // 读取成功才更新（读取失败则保持上一次有效值）
    {
        Current_Temp = dht_data.temp;
        // 更新当前温度（整数值）
        Current_Humi = dht_data.humi;
        // 更新当前湿度（整数值）
        for (int i = 0; i < GRAPH_WIDTH - 1; i++)
        // 左移历史数据：丢弃最旧点，为最新点腾位置
        {
            temp_history[i] = temp_history[i + 1];
            // 温度历史左移一位
            humi_history[i] = humi_history[i + 1];
            // 湿度历史左移一位
        }

        temp_history[GRAPH_WIDTH - 1] = Current_Temp;
        // 温度历史末尾写入最新温度
        humi_history[GRAPH_WIDTH - 1] = Current_Humi;
        // 湿度历史末尾写入最新湿度
    }
}

/*******************************************************
 * @Function:      void Env_Update_Voltage(float v)
 * @Description:   更新电压曲线历史数组，将原始电压值映射为像素高度并驱动数组滚动。
 * @Calls:         无
 * @CalledBy:      void Calendar_App_Task(void);
 * @TableAccessed: volt_history[] (电压像素历史数组)
 * @TableUpdated:  volt_history[]
 * @Input:         float v: 当前采集到的实际电压值（建议范围 $0.0V$ ~ $5.0V$）
 * @Output:        更新全局电压绘图历史缓冲区
 * @Return:        无
 * @Others:        采用 $height = v \times 8.0f$ 线性映射，确保波形占据屏幕下方 $40$ 像素区域。
 *******************************************************/
void Env_Update_Voltage(float v)
{
    for (int i = 0; i < GRAPH_WIDTH - 1; i++)
    // 左移历史数据：丢弃最旧点，为最新点腾位置
    {
        volt_history[i] = volt_history[i + 1];
        // 电压高度历史左移一位
    }

    volt_history[GRAPH_WIDTH - 1] = (uint8_t)(v * 8.0f);
    // 将电压值映射为像素高度写入末尾（0~5V -> 0~40px，顶部预留约 20px 文字区）
}

/*******************************************************
 * @Function:      static void Set_Pixel(uint8_t x, uint8_t y)
 * @Description:   在 frame_buf 显存中点亮一个像素。该操作仅影响缓冲区，不直接触发硬件写入。
 * @Calls:         无
 * @CalledBy:      static void Draw_Line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1);
 * void Env_Draw_Interface(uint8_t type);
 * @TableAccessed: frame_buf[] (显存帧缓冲区)
 * @TableUpdated:  frame_buf[]
 * @Input:         uint8_t x: 横坐标，$x \in [0, 127]$
 * uint8_t y: 纵坐标，$y \in [0, 63]$
 * @Output:        修改 frame_buf 指定偏移量下的位状态
 * @Return:        无
 * @Others:        显存布局为横向字节编码，公式：$idx = y \times 16 + \lfloor \frac{x}{8} \rfloor$
 *******************************************************/
static void Set_Pixel(uint8_t x, uint8_t y)
{
    if (x >= 128 || y >= 64) return;
    // 越界保护：超出屏幕范围的点直接丢弃
    uint16_t idx = (uint16_t)y * 16 + (x / 8);
    // 计算像素所在字节索引（每行 128 像素 = 16 字节）
    frame_buf[idx] |= (0x80 >> (x % 8));
    // 将该字节对应 bit 置 1，点亮像素（左侧像素对应高位）
}

/*******************************************************
 * @Function:      static void Draw_Line(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
 * @Description:   Bresenham 画线算法：在 frame_buf 显存中利用整数运算绘制两点间的连续直线。
 * @Calls:         static void Set_Pixel(uint8_t x, uint8_t y);
 * @CalledBy:      void Env_Draw_Interface(uint8_t type);
 * @TableAccessed: 无
 * @TableUpdated:  通过 Set_Pixel 间接修改 frame_buf[]
 * @Input:         uint8_t x1, y1: 直线起点像素坐标
 * uint8_t x2, y2: 直线终点像素坐标
 * @Output:        在帧缓冲区中生成点阵形式的线段数据
 * @Return:        无
 * @Others:        核心逻辑利用误差项 $err$ 决定步进方向，完全规避了浮点数乘除法。
 *******************************************************/
static void Draw_Line(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2)
{
    int dx = abs((int)x2 - (int)x1), sx = (x1 < x2) ? 1 : -1;
    // dx：x 方向距离；sx：x 方向步进（向右 +1 / 向左 -1）
    int dy = -abs((int)y2 - (int)y1), sy = (y1 < y2) ? 1 : -1;
    // dy：y 方向距离（取负用于统一误差表达）；sy：y 方向步进
    int err = dx + dy, e2;
    // err：误差累计项；e2：误差项 2 倍，用于判断是否步进 x 或 y

    while (1)
    // 循环绘制直到到达终点
    {
        Set_Pixel(x1, y1);
        // 在缓冲区点亮当前像素
        if (x1 == x2 && y1 == y2) break;
        // 当前点等于终点则结束
        e2 = 2 * err;
        // 误差扩大 2 倍，避免浮点判断
        if (e2 >= dy) { err += dy; x1 = (uint8_t)((int)x1 + sx); }
        // 若满足条件则沿 x 方向前进一步，并更新误差
        if (e2 <= dx) { err += dx; y1 = (uint8_t)((int)y1 + sy); }
        // 若满足条件则沿 y 方向前进一步，并更新误差
    }
}

/*******************************************************
 * @Function:      static void Flush_To_LCD(void)
 * @Description:   将 frame_buf 缓冲区内容全量刷新到 LCD12864 的图形显存 (GDRAM)。
 * @Calls:         void LCD12864_WriteCmd(uint8_t cmd);
 * void LCD12864_WriteData(uint8_t data);
 * @CalledBy:      void Env_Draw_Interface(uint8_t type);
 * @TableAccessed: frame_buf[] (帧缓冲区)
 * @TableUpdated:  LCD 硬件 GDRAM 寄存器
 * @Input:         无
 * @Output:        LCD 屏幕图形界面全屏更新
 * @Return:        无
 * @Others:        刷新结束后强制切回基本指令集 (0x30)，以兼容后续的文本模式显示。
 *******************************************************/
static void Flush_To_LCD(void)
{
    LCD12864_WriteCmd(0x34);
    // 进入扩展指令集（Extended Instruction Set）
    LCD12864_WriteCmd(0x36);
    // 开启图形显示模式（Graphic Display ON）
    for (uint8_t y = 0; y < 32; y++)
    // 写入上半屏（行 0~31）
    {
        LCD12864_WriteCmd(0x80 + y);
        // 设置垂直地址（Y 地址）
        LCD12864_WriteCmd(0x80);
        // 设置水平地址为 0x80（上半屏起始）
        for (uint8_t x = 0; x < 16; x++)
        // 每行写入 16 字节（16*8=128 像素）
        {
            LCD12864_WriteData(frame_buf[(uint16_t)y * 16 + x]);
            // 写入 frame_buf 对应字节到 LCD
        }
    }

    for (uint8_t y = 0; y < 32; y++)
    // 写入下半屏（行 32~63）
    {
        LCD12864_WriteCmd(0x80 + y);
        // 设置垂直地址（下半屏仍按 0x80+y 设置）
        LCD12864_WriteCmd(0x88);
        // 设置水平地址为 0x88（下半屏起始）
        for (uint8_t x = 0; x < 16; x++)
        // 每行写入 16 字节（128 像素）
        {
            LCD12864_WriteData(frame_buf[(uint16_t)(y + 32) * 16 + x]);
            // 写入 frame_buf 下半屏对应字节到 LCD
        }
    }

    LCD12864_WriteCmd(0x30);
    // 切回基本指令集（Basic Instruction Set），保证后续文字显示正常
}

/*******************************************************
 * @Function:      void Env_Clear_Graph(void)
 * @Description:   清空图形缓冲区 frame_buf，仅在内存层面进行重置，不涉及即时的硬件通讯。
 * @Calls:         void *memset(void *s, int c, size_t n);
 * @CalledBy:      void Env_Init(void);
 * void Env_Draw_Interface(uint8_t type);
 * void Show_Square_Interface(void);
 * void Show_Sine_Interface(void);
 * @TableAccessed: 无
 * @TableUpdated:  frame_buf[] (1024 字节帧缓冲区)
 * @Input:         无
 * @Output:        frame_buf 内存空间全部置为 0x00
 * @Return:        无
 * @Others:        该函数是实现双缓冲效果的关键步骤，确保新一帧绘图不会与上一帧残影叠加。
 *******************************************************/
void Env_Clear_Graph(void)
{
    memset(frame_buf, 0, sizeof(frame_buf));
    // 内存操作：通过 C 标准库函数将整帧 1024 字节的缓冲区全量清零，抹除所有历史点阵数据
}

/*******************************************************
 * @Function:      void Env_Draw_Interface(uint8_t show_type)
 * @Description:   绘制曲线界面（温度/湿度/电压）并全帧刷新至 LCD，实现图形与文本的复合显示。
 * @Calls:         void *memset(void *s, int c, size_t n);
 * static void Draw_Line(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2);
 * static void Flush_To_LCD(void);
 * void LCD12864_WriteCmd(uint8_t cmd);
 * int __2sprintf(char *str, const char *format, ...);
 * void LCD12864_ShowString(uint8_t x, uint8_t y, char *str);
 * @CalledBy:      void Show_Square_Interface(void);
 * void Show_Sine_Interface(void);
 * void Calendar_App_Task(void);
 * @TableAccessed: temp_history[], humi_history[], volt_history[], Current_Temp, Current_Humi
 * @TableUpdated:  frame_buf[] (帧缓冲区)
 * @Input:         uint8_t show_type: 显示模式（SHOW_TEMP / SHOW_HUMI / SHOW_VOLT）
 * @Output:        LCD 屏幕呈现动态曲线图及顶部实时数值状态行
 * @Return:        无
 * @Others:        文字显示必须在 Flush_To_LCD 之后执行，以防止文本模式指令被图形模式覆盖。
 *******************************************************/
void Env_Draw_Interface(uint8_t show_type)
{
    char str[20];
    // 顶部文字缓冲区，用于 sprintf 拼接显示内容
    memset(frame_buf, 0, sizeof(frame_buf));
    // 清空图形缓冲区，保证本次绘制从干净画布开始
    for (uint8_t i = 0; i < GRAPH_WIDTH - 1; i++)
    // 遍历历史数组，相邻两点连线形成曲线
    {
        uint8_t v1;
        // 相邻点的“历史值/像素高度”（当前点）
        uint8_t v2;
        // 相邻点的“历史值/像素高度”（下一点）

        if (show_type == SHOW_TEMP)
        // 温度曲线：使用 temp_history[] 的历史值
        {
            v1 = temp_history[i];
            // 取当前温度历史点
            v2 = temp_history[i + 1];
            // 取下一温度历史点
        }
        else if (show_type == SHOW_HUMI)
        // 湿度曲线：使用 humi_history[] 的历史值
        {
            v1 = humi_history[i];
            // 取当前湿度历史点
            v2 = humi_history[i + 1];
            // 取下一湿度历史点
        }
        else
        // 电压曲线：使用 volt_history[] 的“像素高度值”
        {
            v1 = volt_history[i];
            // 取当前电压高度点（已映射到像素高度）
            v2 = volt_history[i + 1];
            // 取下一电压高度点（已映射到像素高度）
        }

        Draw_Line(i, (uint8_t)(63 - v1), (uint8_t)(i + 1), (uint8_t)(63 - v2));
        // 将数值映射为屏幕坐标并连线（y 轴反向：值越大越靠上）
    }

    Flush_To_LCD();
    // 将 frame_buf 整帧刷新到 LCD 图形区（避免逐点刷新闪烁）

    LCD12864_WriteCmd(0x30);
    // 明确切回基本指令集，确保后续 LCD12864_ShowString() 的文字显示正常

    if (show_type == SHOW_VOLT)
    // 电压模式：显示当前电压（由 volt_history 的像素高度反算）
    {
        sprintf(str, "VOLT:%.2fV 10Hz", (float)volt_history[GRAPH_WIDTH - 1] / 8.0f);
        // 反算电压：height = V*8 => V = height/8（仅用于显示，精度受映射影响）
    }
    else if (show_type == SHOW_TEMP)
    // 温度模式：用 '>' 标记当前展示项
    {
        sprintf(str, ">TEMP:%02dC H:%02d%%", Current_Temp, Current_Humi);
        // 顶部显示：当前温度与湿度，且温度前加 '>' 表示当前为温度曲线
    }
    else
    // 湿度模式：用 '>' 标记当前展示项
    {
        sprintf(str, " T:%02dC >HUMI:%02d%%", Current_Temp, Current_Humi);
        // 顶部显示：当前温度与湿度，且湿度前加 '>' 表示当前为湿度曲线
    }

    LCD12864_ShowString(0, 0, str);
    // 在第 1 行显示顶部状态文字（文字区显示不应再被 Flush_To_LCD 覆盖）
}
