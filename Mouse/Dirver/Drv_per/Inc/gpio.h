#ifndef __GPIO_H
#define __GPIO_H
#include "reg32f1.h"
#include <stdint.h>
#include <stdio.h>

void GPIO_Set(GPIO_TypeDef *GPIOx, u32 GPIO_PIN);

void GPIO_Reset(GPIO_TypeDef *GPIOx, u32 GPIO_PIN);

void GPIO_Read(GPIO_TypeDef *GPIOx, u32 GPIO_PIN);

/* 单引脚配置：mode 取 GPIO_MODE_*，init_val 在输入模式下是上/下拉，输出模式下是初始电平。
 * 全工程唯一的引脚配置实现；各模块不要再自己写 CRL/CRH 移位。 */
void GPIO_ConfigPin(GPIO_TypeDef *port, u8 pin, u8 mode, u8 init_val);

void GPIO_Init(void);

#endif
