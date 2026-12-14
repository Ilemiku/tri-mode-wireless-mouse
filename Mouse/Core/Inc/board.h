#ifndef BOARD_H
#define BOARD_H

#include "reg32f1.h"

void Board_Init(void);
void Board_IrqInit(void);

/* EXTI5/6 共用 IMR。调度开始后，任务侧修改须放在临界区内。 */
u8 Board_MotionLow(void);
u8 Board_MotionTakeIrq(void);
u8 Board_MotionArm(u8 enable);
u8 Board_RadioTakeIrq(void);
void Board_RadioArm(u8 enable);

#endif
