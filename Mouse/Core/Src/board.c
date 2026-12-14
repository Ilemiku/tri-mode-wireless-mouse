#include "board.h"
#include "gpio.h"
#include "key.h"
#include "Led.h"
#include "systick.h"
#include "uart.h"

#define MOT_LINE (1UL << 5) // PC5，低有效
#define RF_LINE  (1UL << 6) // PG6，低有效
#define USB_LP_IRQ 20U
#define EXTI9_5_IRQ 23U

static void Board_ClockInit(void)
{
    Reg_Set(FLASH_ACR, FLASH_ACR_CFG);
    Reg_Set(RCC->CR, RCC_CR_HSEON);
    while (!Reg_RD(RCC->CR, RCC_CR_HSERDY))
    {
    }

    RCC->CFGR = RCC_CFGR_72MHZ_CONFIG;
    Reg_Set(RCC->CR, RCC_CR_PLLON);
    while (!Reg_RD(RCC->CR, RCC_CR_PLLRDY))
    {
    }

    Reg_Set(RCC->CFGR, RCC_CFGR_SW_PLL);
    while (Reg_RD(RCC->CFGR, RCC_CFGR_SWS_Msk) != RCC_CFGR_SWS_PLL)
    {
    }
}

void Board_Init(void)
{
    Board_ClockInit();
    SystemTick_Init();
    GPIO_Init();
    UART1_Init();
    UART3_Init();
    Led_Init();
    Key_Init();
}

/* 调度前配置共享向量。两条线保持屏蔽，等各自的任务准备好再放行。 */
void Board_IrqInit(void)
{
    SCB->VTOR = 0x08000000UL;
    SCB->AIRCR = SCB_AIRCR_VECTKEY | SCB_AIRCR_GROUP4;
    NVIC->IPR[USB_LP_IRQ] = 4U << 4; // USB 不调用内核 API

    RCC_APB2ENR_AFIOEN();
    Reg_Clr(EXTI->IMR, MOT_LINE | RF_LINE);
    // EXTICR[1] 的位 7:4 选 C，位 11:8 选 G，保留 EXTI4 和 EXTI7。
    Reg_WR(AFIO->EXTICR[1], (15UL << 4) | (15UL << 8), (2UL << 4) | (6UL << 8));
    Reg_Clr(EXTI->RTSR, MOT_LINE | RF_LINE);
    Reg_Set(EXTI->FTSR, MOT_LINE | RF_LINE);
    EXTI->PR = MOT_LINE | RF_LINE; // 写 1 清除，不能读改写
    NVIC->IPR[EXTI9_5_IRQ] = 6U << 4; // 允许调用 FreeRTOS FromISR
    NVIC->ICPR[0] = 1UL << EXTI9_5_IRQ;
    NVIC->ISER[0] = 1UL << EXTI9_5_IRQ;
}

u8 Board_MotionLow(void)
{
    return Reg_RD(GPIOC->IDR, GPIO_PIN_5) == 0;
}

u8 Board_MotionTakeIrq(void)
{
    if (!(EXTI->PR & EXTI->IMR & MOT_LINE))
        return 0;

    Reg_Clr(EXTI->IMR, MOT_LINE); // 一次唤醒后由 Input 决定何时重新放行
    EXTI->PR = MOT_LINE;
    return 1;
}

u8 Board_MotionArm(u8 enable)
{
    Reg_Clr(EXTI->IMR, MOT_LINE);
    EXTI->PR = MOT_LINE;
    if (!enable)
        return 0;

    Reg_Set(EXTI->IMR, MOT_LINE);
    // 下降沿可能发生在屏蔽期间。若引脚仍低，交给任务直接采样。
    if (Board_MotionLow())
    {
        Reg_Clr(EXTI->IMR, MOT_LINE);
        return 0;
    }
    return 1;
}

u8 Board_RadioTakeIrq(void)
{
    if (!(EXTI->PR & EXTI->IMR & RF_LINE))
        return 0;

    EXTI->PR = RF_LINE;
    return 1;
}

void Board_RadioArm(u8 enable)
{
    if (enable)
    {
        EXTI->PR = RF_LINE; // 触发新发送之前清除上一帧挂起
        Reg_Set(EXTI->IMR, RF_LINE);
    }
    else
        Reg_Clr(EXTI->IMR, RF_LINE);
}
