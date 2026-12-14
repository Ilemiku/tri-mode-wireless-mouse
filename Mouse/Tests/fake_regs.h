// 仅用于主机测试。将驱动访问的寄存器替换为内存对象。
#include "reg32f1.h"
extern GPIO_TypeDef pc, pe, pf;
extern EXTI_TypeDef exti;
extern AFIO_TypeDef afio;
extern RCC_TypeDef rcc;
extern NVIC_TypeDef nvic;
extern SCB_TypeDef scb;
#undef GPIOC
#undef GPIOE
#undef GPIOF
#undef EXTI
#undef AFIO
#undef RCC
#undef NVIC
#undef SCB
#define GPIOC (&pc)
#define GPIOE (&pe)
#define GPIOF (&pf)
#define EXTI (&exti)
#define AFIO (&afio)
#define RCC (&rcc)
#define NVIC (&nvic)
#define SCB (&scb)
