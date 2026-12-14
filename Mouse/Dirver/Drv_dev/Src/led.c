#include "Led.h"

// PB5 红灯、PE5 绿灯，低电平点亮。引脚模式由 GPIO_Init 配置。
void Led_Set(u8 red, u8 green)
{
    if (red)
        GPIO_Reset(GPIOB, GPIO_PIN_5);
    else
        GPIO_Set(GPIOB, GPIO_PIN_5);

    if (green)
        GPIO_Reset(GPIOE, GPIO_PIN_5);
    else
        GPIO_Set(GPIOE, GPIO_PIN_5);
}

void Led_Init(void)
{
    Led_Set(0, 0);
}

void Led_On(void)
{
    GPIO_Reset(GPIOB, GPIO_PIN_5);
}

void Led_Off(void)
{
    GPIO_Set(GPIOB, GPIO_PIN_5);
}
