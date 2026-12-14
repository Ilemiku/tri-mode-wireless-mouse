#ifndef KEY_H
#define KEY_H

#include "reg32f1.h"

typedef enum
{
    KEY_LEFT,
    KEY_RIGHT,
    KEY_SIDE1,
    KEY_DPI,
    KEY_SIDE2,
    KEY_MODE,
    KEY_COUNT
} KeyId;

void Key_Init(void);
u8 Key_Scan(void); // 每 10 ms 调用，返回发生变化的键位图
u8 Key_Pressed(KeyId key);

#endif
