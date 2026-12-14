#ifndef SI24R1_RTOS_H
#define SI24R1_RTOS_H
#include "reg32f1.h"
#include "FreeRTOS.h"
void SI24R1_RtosIrqDispatch(BaseType_t *woken); // 共享EXTI9_5入口分发，只处理自己的EXTI6
u8 SI24R1_RtosSend(u8 *packet); // 仅传输任务调用；等待会阻塞本任务，返回TX_OK/MAX_TX/0xFF
#endif
