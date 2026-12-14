#include "gpio.h"
void GPIO_Set(GPIO_TypeDef *GPIOx, u32 GPIO_Pin)
{
    GPIOx->BSRR = GPIO_Pin;
}

void GPIO_Reset(GPIO_TypeDef *GPIOx, u32 GPIO_Pin)
{
    GPIOx->BRR = GPIO_Pin;
}

void GPIO_Read(GPIO_TypeDef *GPIOx, u32 GPIO_Pin)
{
    GPIOx->IDR &= GPIO_Pin;
}

/* 单引脚配置：改 CRL/CRH 的 4 位字段，再按模式设置初始电平。
 * 全工程的引脚配置最终都走这里——包括 g_pin_cfg 表和 LCD 总线层，
 * 这样"寄存器移位怎么算"只有一份实现。 */
void GPIO_ConfigPin(GPIO_TypeDef *port, u8 pin, u8 mode, u8 init_val)
{
    vu32 shift = ((u32)pin & 0x7U) * 4U; // 每个引脚占 4 位
    vu32 *cr = (pin < 8) ? &port->CRL : &port->CRH;

    *cr = (*cr & ~(0xFUL << shift)) | ((u32)mode << shift);

    if (mode == GPIO_MODE_IN_PUPD)
    {
        if (init_val)
            port->BSRR = 1U << pin; // 上拉
        else
            port->BRR = 1U << pin; // 下拉
    }
    else if ((mode & 0x3U) != 0) // 输出模式
    {
        if (init_val)
            port->BSRR = 1U << pin; // 高
        else
            port->BRR = 1U << pin; // 低
    }
}

typedef struct
{
    GPIO_TypeDef *port;
    u8 pin;
    u8 mode;
    u8 init_val; //输入:0=pd,1为pu/输出 0为L,1为H
} pincfg_t;

/* 板级引脚总表：换 BSP 只改这里。
 * 表内不允许出现同一个端口同一引脚两次——重复会静默覆盖，没有编译期保护。 */
static const pincfg_t g_pin_cfg[] = {
    // SPI1
    {GPIOA, 5, GPIO_MODE_OUT_AF_PP_50M, 0}, // SCK
    {GPIOA, 6, GPIO_MODE_IN_FLOATING, 0},   // MISO
    {GPIOA, 7, GPIO_MODE_OUT_AF_PP_50M, 0}, // MOSI
    {GPIOE, 2, GPIO_MODE_OUT_PP_50M, 1},    // CS (高=失能)
    /* PMW3360 MOTION低有效。使用浮空输入，不向未知电平的模块输出加3.3V上拉。
     * 用户接线：MOT -> PC5；EXTI映射在Input任务启动后配置。 */
    {GPIOC, 5, GPIO_MODE_IN_FLOATING, 0},

    // SI24R1 SPI2
    {GPIOB, 13, GPIO_MODE_OUT_AF_PP_50M, 0}, // SCK
    {GPIOB, 14, GPIO_MODE_IN_FLOATING, 0},   // MISO
    {GPIOB, 15, GPIO_MODE_OUT_AF_PP_50M, 0}, // MOSI
    {GPIOG, 7, GPIO_MODE_OUT_PP_50M, 1},     // CSN
    {GPIOG, 8, GPIO_MODE_OUT_PP_50M, 0},     // CE
    {GPIOG, 6, GPIO_MODE_IN_PUPD, 1},        // IRQ (PU)

    // BLE UART3
    {GPIOB, 10, GPIO_MODE_OUT_AF_PP_50M, 0}, // TX
    {GPIOB, 11, GPIO_MODE_IN_FLOATING, 0},   // RX
    {GPIOA, 15, GPIO_MODE_OUT_PP_50M, 0},    // BRTS (低=唤醒)
    {GPIOA, 4, GPIO_MODE_IN_PUPD, 1},        // STATUS (PU)

    // Debug UART1
    {GPIOA, 9, GPIO_MODE_OUT_AF_PP_50M, 0}, // TX
    {GPIOA, 10, GPIO_MODE_IN_FLOATING, 0},  // RX

    // 按键 (全部 PU, 按下=低)
    {GPIOE, 0, GPIO_MODE_IN_PUPD, 1}, // 左键
    {GPIOE, 6, GPIO_MODE_IN_PUPD, 1}, // 右键
    {GPIOF, 3, GPIO_MODE_IN_PUPD, 1}, // 侧键1
    {GPIOF, 4, GPIO_MODE_IN_PUPD, 1}, // 侧键2
    {GPIOE, 3, GPIO_MODE_IN_PUPD, 1}, // DPI
    {GPIOE, 4, GPIO_MODE_IN_PUPD, 1}, // 切换模式
    {GPIOA, 0, GPIO_MODE_IN_PUPD, 0}, // WK_UP (PD, 按下=高)

    // LED (推挽, 高=灭)
    {GPIOB, 5, GPIO_MODE_OUT_PP_50M, 1}, // LED0
    {GPIOE, 5, GPIO_MODE_OUT_PP_50M, 1}, // LED1

    // TFT FSMC —— 16 根数据线 + NOE/NWE + A10/NE4 + 背光，全部在本表配置。
    // 驱动层（lcd_bus.c）不再碰 GPIO，只配 FSMC 时序和 DMA。
    // 数据线：D0~D15 与引脚的对应不是顺序排列，改接线时按 D 编号查这 16 行。
    {GPIOD, 14, GPIO_MODE_OUT_AF_PP_50M, 0}, // D0
    {GPIOD, 15, GPIO_MODE_OUT_AF_PP_50M, 0}, // D1
    {GPIOD, 0, GPIO_MODE_OUT_AF_PP_50M, 0},  // D2
    {GPIOD, 1, GPIO_MODE_OUT_AF_PP_50M, 0},  // D3
    {GPIOE, 7, GPIO_MODE_OUT_AF_PP_50M, 0},  // D4
    {GPIOE, 8, GPIO_MODE_OUT_AF_PP_50M, 0},  // D5
    {GPIOE, 9, GPIO_MODE_OUT_AF_PP_50M, 0},  // D6
    {GPIOE, 10, GPIO_MODE_OUT_AF_PP_50M, 0}, // D7
    {GPIOE, 11, GPIO_MODE_OUT_AF_PP_50M, 0}, // D8
    {GPIOE, 12, GPIO_MODE_OUT_AF_PP_50M, 0}, // D9
    {GPIOE, 13, GPIO_MODE_OUT_AF_PP_50M, 0}, // D10
    {GPIOE, 14, GPIO_MODE_OUT_AF_PP_50M, 0}, // D11
    {GPIOE, 15, GPIO_MODE_OUT_AF_PP_50M, 0}, // D12
    {GPIOD, 8, GPIO_MODE_OUT_AF_PP_50M, 0},  // D13
    {GPIOD, 9, GPIO_MODE_OUT_AF_PP_50M, 0},  // D14
    {GPIOD, 10, GPIO_MODE_OUT_AF_PP_50M, 0}, // D15
    // 控制线
    {GPIOD, 4, GPIO_MODE_OUT_AF_PP_50M, 0},  // FSMC_NOE  读使能
    {GPIOD, 5, GPIO_MODE_OUT_AF_PP_50M, 0},  // FSMC_NWE  写使能
    {GPIOG, 0, GPIO_MODE_OUT_AF_PP_50M, 0},  // FSMC_A10  接屏 RS：0=命令 1=数据
    {GPIOG, 12, GPIO_MODE_OUT_AF_PP_50M, 0}, // FSMC_NE4  片选
    // 背光：初始为低（灭），由 LCD_ST7796_Init() 末尾点亮，避免初始化期间花屏
    {GPIOB, 0, GPIO_MODE_OUT_PP_50M, 0},
    // 原表已有、工程内未被引用的引脚。非 FSMC 信号，用途待确认，保留原配置。
    {GPIOG, 13, GPIO_MODE_OUT_PP_50M, 1},
};

/*........调试...........
char getcharport(GPIO_TypeDef *port){
   if(port == GPIOA) return 'A';
   else if(port == GPIOB) return 'B';
   else if(port == GPIOC) return 'C';
   else if(port == GPIOD) return 'D';
   else if(port == GPIOE) return 'E';
   else if(port == GPIOF) return 'F';
   else if(port == GPIOG) return 'G';
   else return '?';
}
   */
void GPIO_Init(void)
{
    /*    测试串口是否跑通
   printf("GPIO_Init start\n");
*/
    // 使能所有 GPIO 时钟
    RCC_APB2ENR_GPIOAEN();
    RCC_APB2ENR_GPIOBEN();
    RCC_APB2ENR_GPIOCEN();
    RCC_APB2ENR_GPIODEN();
    RCC_APB2ENR_GPIOEEN();
    RCC_APB2ENR_GPIOFEN();
    RCC_APB2ENR_GPIOGEN();

    //禁用jawg,保留swd（释放pa15,pb3,4）
    RCC_APB2ENR_AFIOEN();                            // 使能 AFIO 时钟
    Reg_WR(AFIO->MAPR, AFIO_SWJ_Msk, AFIO_SWJ_OSWD); /*    检测要初始化的引脚数目
 printf("total Pin:%d\n", (u32)(sizeof(g_pin_cfg)/sizeof(g_pin_cfg[0])));
*/
    //初始化所有引脚
    for (u32 i = 0; i < sizeof(g_pin_cfg) / sizeof(g_pin_cfg[0]); i++)
    {
        const pincfg_t *c = &g_pin_cfg[i];
        GPIO_ConfigPin(c->port, c->pin, c->mode, c->init_val);
        /*    测试初始化是否成功
      rintf("GPIO:%c pin: %d mode: %d init: %d done\n", getcharport(c->port), c->pin, c->mode, c->init_val);
*/
    }
}
