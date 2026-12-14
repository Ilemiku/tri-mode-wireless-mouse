#include "FreeRTOS.h"
#include "task.h"
#include "si24r1.h"
#include "si24r1_rtos.h"
#include "app_rtos.h"
#include "board.h"
#include "systick.h"

/* 本文件是项目自己写的RTOS适配层，不是官方射频驱动。
 * 下方调用SI24R1核心函数做硬件事务，向上利用FreeRTOS任务通知实现等待。
 * PG6 -> EXTI6，与PC5的运动唤醒共用EXTI9_5；统一入口位于app_rtos.c。
 */
static TaskHandle_t s_waiter;

void SI24R1_RtosIrqDispatch(BaseType_t *woken)
{
    /* 检查IMR，避免MOT触发共享入口时，把已经屏蔽的旧RF标志误当成新完成。 */
    if (Board_RadioTakeIrq())
    {
        /* 官方ISR专用API：给指定任务的通知计数加1。
         * 如唤醒的任务比被中断任务优先级高，内核会通过&woken写回pdTRUE。
         * 这里只发通知，不读SPI、不printf、不调用阻塞API。
         */
        if (s_waiter != NULL)
            vTaskNotifyGiveFromISR(s_waiter, woken);
    }
}

static void rf_irq_enable(u8 enable)
{
    /* PC5也会改同一个IMR，禁止任务之间的读改写相互覆盖。 */
    taskENTER_CRITICAL();
    Board_RadioArm(enable);
    taskEXIT_CRITICAL();
}

u8 SI24R1_RtosSend(u8 *packet)
{
    u8 result;
    s_waiter = xTaskGetCurrentTaskHandle(); /* 只有传输任务访问射频芯片。 */
    rf_irq_enable(0);
    SI24R1_TxPrepare();                /* CE低、清旧状态/FIFO；清通知必须在本次触发前。 */
    (void)ulTaskNotifyTake(pdTRUE, 0); // 清掉上次遗留通知；0表示不等待
    rf_irq_enable(1);       // 放行EXTI，必须先准备好通知路径再触发本次发送
    SI24R1_TxStart(packet); // 写TX FIFO并拉高CE，之后射频芯片自己发包和自动重试
    /* 保证触发所需的最小高脉宽，然后进入可调度的阻塞等待。 */
    Delay_us(15);
    /* IRQ已低：完成事件可能比我们进入等待更早，直接去读结果，不盲等新边沿。
     * IRQ仍高：通知计数非0就立即取走；否则本任务阻塞，最多等20tick。
     * pdTRUE表示取走时把通知计数清0；返回0表示没拿到通知，不能说发送一定失败。
     * 例如边沿丢失但硬件已完成，最后仍要读STATUS确认结果。
     * 通知不是ACK本身，它只表示“该检查芯片状态了”。
     */
    if (SI24R1_IRQ != 0 && ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20)) == 0)
        g_rtos_stats.rf_timeouts++;
    rf_irq_enable(0);           // 本次等待结束，收口后读取状态；不让旧事件继续通知
    result = SI24R1_TxFinish(); /* 即使超时也读状态并清理，防止永远卡住。 */
    return result;
}
