#include "key.h"

#define KEY_DEBOUNCE_SAMPLES 3U

typedef struct
{
    GPIO_TypeDef *port;
    u16 pin;
} KeyPin;

static const KeyPin s_pins[KEY_COUNT] = {
    [KEY_LEFT]  = {GPIOE, GPIO_PIN_0},
    [KEY_RIGHT] = {GPIOE, GPIO_PIN_6},
    [KEY_SIDE1] = {GPIOF, GPIO_PIN_3},
    [KEY_DPI]   = {GPIOE, GPIO_PIN_3},
    [KEY_SIDE2] = {GPIOF, GPIO_PIN_4},
    [KEY_MODE]  = {GPIOE, GPIO_PIN_4},
};
typedef struct
{
    u8 pressed; // 稳定电平转换为按下状态
    u8 count;
} KeyState;

static KeyState s_keys[KEY_COUNT];

void Key_Init(void)
{
    for (u8 i = 0; i < KEY_COUNT; ++i)
    {
        s_keys[i].pressed = 0;
        s_keys[i].count = 0;
    }
}

/* 每 10 ms 采样一次，低电平表示按下。以原来松开的按键为例：
 * 引脚电平    低  低  高  低  低  低  低
 * 连续计数     1   2   0   1   2   0   0
 * 第六次采样确认按下并清零计数。只在这一轮将 changed 中对应的位设为 1。 */
u8 Key_Scan(void)
{
    u8 changed = 0;

    for (u8 i = 0; i < KEY_COUNT; ++i)
    {
        KeyState *key = &s_keys[i];
        u8 pressed = Reg_RD(s_pins[i].port->IDR, s_pins[i].pin) == 0;

        if (pressed == key->pressed)
        {
            key->count = 0;
            continue;
        }
        if (++key->count < KEY_DEBOUNCE_SAMPLES)
            continue;

        key->count = 0;
        key->pressed = pressed;
        changed |= 1U << i;
    }
    return changed;
}

u8 Key_Pressed(KeyId key)
{
    return (unsigned)key < KEY_COUNT ? s_keys[key].pressed : 0;
}
