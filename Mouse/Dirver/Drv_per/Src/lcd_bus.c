#include "lcd_bus.h"

/* 本层只负责总线与 DMA：
 *   FSMC->BCR4 / BTR4 / BWTR4              —— NE4 的控制寄存器与读写时序
 *   DMA2->ISR / IFCR                       —— 通道状态与标志清除（全通道共用）
 *   DMA2_CH1->CCR / CNDTR / CPAR / CMAR    —— 通道 1 的传输配置
 *   LCD_CMD / LCD_DATA                     —— 屏的命令 / 数据窗口（A10 = RS）
 *
 * 引脚不在这里配置：FSMC 的 16 根数据线、NOE/NWE、A10/NE4 以及背光脚，
 * 统一由 gpio.c 的 g_pin_cfg 表在 GPIO_Init() 中配置。换 BSP 只改那张表。
 */

static volatile u8 busy;
static lcd_dma_callback_t done_callback;
volatile u32 g_lcd_dma_done, g_lcd_dma_errors;

/* 前置条件：GPIO_Init() 已执行（引脚已配成复用推挽，背光初始为低）。
 * 调用顺序见 main.c：GPIO_Init() 先于调度器启动，LCD_Bus_Init() 在 UI 任务里被
 * LCD_ST7796_Init() 调用。 */
void LCD_Bus_Init(void)
{
    RCC->AHBENR |= (1UL << 8) | (1UL << 1); /* FSMC、DMA2 */
    FSMC->BCR4 = 0;
    FSMC->BTR4 = (31UL << 8) | 7UL; /* 读总线留足数据建立时间 */
    FSMC->BWTR4 = (7UL << 8) | 3UL; /* 写时序保守起步，后续测量再优化 */
    FSMC->BCR4 = FSMC_BCR_NE4_CFG;
    DMA2_CH1->CCR = 0;
    DMA2->IFCR = DMA_IFCR_CLEAR_CH1;
    NVIC->IPR[56] = 7U << 4; /* 回调中会使用FreeRTOS FromISR接口，数值必须>=5 */
    NVIC->ICPR[1] = 1UL << 24;
    NVIC->ISER[1] = 1UL << 24;
}

void LCD_Bus_Command(u16 command)
{
    LCD_CMD = command;
}
void LCD_Bus_Data(u16 data)
{
    LCD_DATA = data;
}
u16 LCD_Bus_Read(void)
{
    return LCD_DATA;
}
void LCD_Bus_Backlight(u8 on)
{
    if (on)
        GPIOB->BSRR = 1U;
    else
        GPIOB->BRR = 1U;
}

u8 LCD_Bus_DmaStart(const u16 *pixels, u16 count, lcd_dma_callback_t callback)
{
    if (busy || !pixels || !count)
        return 0;
    DMA2_CH1->CCR = 0;
    DMA2->IFCR = DMA_IFCR_CLEAR_CH1;
    NVIC->ICPR[1] = 1UL << 24;
    done_callback = callback;
    busy = 1;
    DMA2_CH1->CPAR = (u32)&LCD_DATA; /* 目的LCD数据口固定，不是逐地址递增 */
    DMA2_CH1->CMAR = (u32)pixels;    /* 源RAM随每个像素递增 */
    DMA2_CH1->CNDTR = count;
    /* MEM2MEM + 16位双方宽度 + MINC + DIR(内存到外设地址) + TE/TC中断。
     * 采用低DMA优先级；不会让UI任务忙等逐像素拷贝。
     * 不开 PINC：屏数据口是固定地址。 */
    DMA2_CH1->CCR = DMA_CCR_MEM2MEM | DMA_CCR_MSIZE_16 | DMA_CCR_PSIZE_16 |
                    DMA_CCR_MINC | DMA_CCR_DIR | DMA_CCR_TEIE | DMA_CCR_TCIE |
                    DMA_CCR_EN;
    return 1;
}

void LCD_Bus_DmaAbort(void)
{
    DMA2_CH1->CCR = 0;
    DMA2->IFCR = DMA_IFCR_CLEAR_CH1;
    NVIC->ICPR[1] = 1UL << 24;
    busy = 0;
    done_callback = 0;
}

void DMA2_Channel1_IRQHandler(void)
{
    u32 flags = DMA2->ISR;
    if (flags & ((1UL << 1) | (1UL << 3)))
    {
        lcd_dma_callback_t callback = done_callback;
        u8 success = (flags & (1UL << 3)) == 0;
        DMA2_CH1->CCR = 0;
        DMA2->IFCR = DMA_IFCR_CLEAR_CH1;
        busy = 0;
        done_callback = 0;
        if (success)
            g_lcd_dma_done++;
        else
            g_lcd_dma_errors++;
        if (callback)
            callback(success);
    }
}
