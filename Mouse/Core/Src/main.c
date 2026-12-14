#include "app_rtos.h"
#include "board.h"
#include "mouse.h"
#include "pwm3360.h"
#include "si24r1_app.h"
#include "systick.h"
#include "usb_hw.h"
#include <stdio.h>

/* 上电后最多尝试 3 次。全部失败时仍会继续启动，排查无位移时先看串口日志。 */
static void Sensor_InitWithRetry(void)
{
    for (u8 attempt = 1; attempt <= 3; ++attempt)
    {
        if (PWM3360_Init() == 0)
            return;
        printf("PWM3360 init failed (%u/3)\r\n", (unsigned)attempt);
        Delay_ms(200);
    }
}

/* 先看这里的上电流程，再看 app_rtos.c 中的任务。
 * Input 读按键和传感器 → Transfer 发报告 → 电脑接收。
 * Service 打印统计，独立的 UI 任务负责刷新屏幕。 */
int main(void)
{
    /* 先有时钟和延时，才能按传感器要求控制上电时序。 */
    Board_Init();
    Sensor_InitWithRetry();
    Mouse_Init();
    USB_HW_Init();
    SI24R1_App_Init();
    /* 从这里开始由 FreeRTOS 调度，正常运行时不会回到下面的死循环。 */
    App_RtosStart();

    for (;;)
    {
    }
}
