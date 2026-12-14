#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "app_rtos.h"
#include "app_input_policy.h"
#include "mouse.h"
#include "board.h"
#include "usb_core.h"
#include "app_settings.h"
#include "transport.h"
#include "si24r1_app.h"
#include "si24r1_rtos.h"
#include "si24r1_link.h"
#include "uart.h"
#include "systick.h"
#include "app_ui.h"
#include "lcd_bus.h"
#include "touch_gt9xx.h"
#include <stdio.h>

/* Input 采集并入队，Transfer 独占发送，Service 读取统计。
 * 队列复制整份报告和模式快照，避免跨任务传递栈指针。
 */
typedef struct
{
    u8 report[6];    // 真正交给主机的6字节；里面没有RTOS句柄
    u8 mode;         // 采集这份报告时的模式：0=USB，1=2.4G，2=BLE
    u8 dpi;          // 当时的DPI档位，避免发送时读到后来已改变的值
    u32 generation;  // 模式切换代次；切出去又切回来，也算不同会话
    TickType_t time; // 入队前的内核时间，单位tick；本工程1tick=1ms
} ReportMessage;
volatile App_RtosStats g_rtos_stats;          // 只供调试观察；volatile不等于互斥锁
static QueueHandle_t s_reports;               // Input 写，Transfer 读
static TaskHandle_t s_input, s_tx, s_service; // 任务句柄，用于读取各自栈余量
static volatile u32 s_generation;             // 仅输入任务修改，传输任务读取

/* EXTI5(PC5/MOT)与EXTI6(PG6/RF IRQ)共享同一个NVIC通道。
 * 只保留一个EXTI9_5_IRQHandler，按各自的挂起位分发。
 */
void EXTI9_5_IRQHandler(void)
{
    BaseType_t woken = pdFALSE;
    if (Board_MotionTakeIrq())
    {
        g_rtos_stats.motion_irqs++;
        g_rtos_stats.motion_irq_armed = 0;
        if (s_input != NULL)
            vTaskNotifyGiveFromISR(s_input, &woken);
    }
    SI24R1_RtosIrqDispatch(&woken); // 两个来源同时挂起时，本次都处理，不能写成else if
    portYIELD_FROM_ISR(woken);
}

/* 运动通知可以提前唤醒 Input。按键和设置仍按 10 ms 周期维护。 */
static void InputTask(void *arg)
{
    const TickType_t service_period = pdMS_TO_TICKS(INPUT_SAMPLE_MS);
    TickType_t last_service = xTaskGetTickCount() - service_period;
    InputPolicy policy;
    mouse_mode_t previous = Mouse_ModeGet();
    u8 last_buttons = 0, last_dpi = Mouse_GetDPILevel(), motion_notice = 0;
    ReportMessage message; // 存在输入任务自己的栈中，入队时内核复制整个结构体
    (void)arg;
    InputPolicy_Init(&policy, g_ms_tick);
    for (;;)
    {
        TickType_t start = xTaskGetTickCount();
        TickType_t elapsed, wait, service_wait;
        u32 now, sensor_wait;
        u8 service_due = (TickType_t)(start - last_service) >= service_period;
        u8 mode_changed = 0, report_changed = 0, was_active;
        InputReadReason reason;

        if (service_due)
        {
            /* MOT可能让任务提前醒来，但按键不能因此多采几次、缩短原来的30ms消抖。 */
            last_service = start;
            Mouse_ScanKeys();
            Mouse_SettingsInputPoll(); // 网页/触摸设置仍由Input独占SPI执行，最多约10ms后服务
            if (Mouse_ModeGet() != previous)
            {
                previous = Mouse_ModeGet();
                s_generation++; // 模式代次与原版一致，旧报告不能串入新模式
                mode_changed = 1;
            }
        }

        now = g_ms_tick;
        Mouse_ReportButtons(message.report); // 先生成零位移；跳过SPI时绝不能复用旧的dx/dy
        if (service_due)
        {
            report_changed = message.report[0] != last_buttons || mode_changed ||
                             Mouse_GetDPILevel() != last_dpi;
            if (report_changed || message.report[0] != 0)
                InputPolicy_NoteActivity(&policy, now); // 按住拖拽时也保持活跃
            last_buttons = message.report[0];
            last_dpi = Mouse_GetDPILevel();
        }

        was_active = policy.active;
        InputPolicy_Update(&policy, now);
        if (was_active && !policy.active)
            g_rtos_stats.input_idle_entries++;
        g_rtos_stats.motion_pin_low = Board_MotionLow();
        reason = InputPolicy_ReadReason(&policy, now,
                                        (u8)(motion_notice || g_rtos_stats.motion_pin_low));
        if (reason != INPUT_READ_NONE)
        {
            /* 空闲第一次运动直接读取并投递，不把第一份位移仅用来唤醒或先延迟10ms。
             * 后续维持10ms周期直到活跃窗口到期；零运动和状态查询不会刷新活动时间。 */
            Mouse_Report(message.report);
            InputPolicy_AfterRead(&policy, g_ms_tick,
                                  (u8)((message.report[1] | message.report[2] | message.report[3] |
                                        message.report[4]) != 0));
            if (reason == INPUT_READ_MOTION)
                g_rtos_stats.motion_reads++;
            else if (reason == INPUT_READ_GUARD)
                g_rtos_stats.motion_guard_reads++;
        }
        else if (service_due)
            g_rtos_stats.motion_skips++;
        g_rtos_stats.input_active = policy.active;

        if (reason != INPUT_READ_NONE || (service_due && (!policy.active || report_changed)))
        {
            /* 空闲维护报告仍按10ms投递，保留按键松开重发和现有500ms RF超时语义。
             * 活跃时采样与按键维护可能错相；没有新采样/状态变化就不额外插入零位移。
             * 本次没有宣称已降低无线占空比；无线空闲过滤需另做可靠性策略。 */
            message.mode = (u8)previous;
            message.dpi = Mouse_GetDPILevel();
            message.generation = s_generation;
            message.time = xTaskGetTickCount();
            if (xQueueSend(s_reports, &message, 0) != pdPASS)
                g_rtos_stats.queue_full++; // 不阻塞采集，队列满仍计数；未实现位移补偿
            g_rtos_stats.input_cycles++;
        }
        if (xTaskGetTickCount() - start >= service_period)
            g_rtos_stats.input_overruns++;

        sensor_wait = InputPolicy_WaitMs(&policy, g_ms_tick);
        wait = pdMS_TO_TICKS(sensor_wait);
        elapsed = xTaskGetTickCount() - last_service;
        service_wait = elapsed >= service_period ? 0 : service_period - elapsed;
        if (wait > service_wait)
            wait = service_wait;

        /* 与射频任务互斥修改 IMR。卡低且本轮已读时，等下一次维护，避免忙循环。 */
        taskENTER_CRITICAL();
        g_rtos_stats.motion_irq_armed = Board_MotionArm(!policy.active);
        if (!policy.active && !g_rtos_stats.motion_irq_armed && reason == INPUT_READ_NONE)
            wait = 0;
        taskEXIT_CRITICAL();
        /* 通知会锁存：中断先于等待发生也不会丢；无通知最多等到按键维护时刻。
         * MOT低电平与100ms保底读取为后备路径，不能把此通知计数当位移数量。 */
        motion_notice = ulTaskNotifyTake(pdTRUE, wait) != 0;
    }
}

/* 传输任务：CPU调度上低于输入任务；三种出口共用它，没有三个发送任务互抢。
 * 同一时刻只处理一份消息。RF等待会阻塞，USB提交很短，UART3当前仍忙等。
 */
static void TransferTask(void *arg)
{
    ReportMessage message;
    u8 previous_mode = MOUSE_MODE_USB;
    u8 zero[6] = {0}; // 所有按键释放，位移/滚轮也为0
    (void)arg;
    for (;;)
    {
        /* 链路状态只由此任务写，后台任务仅取快照并打印。 */
        SI24R1_Link_Poll(g_ms_tick);
        Mouse_SettingsTxPoll(); // UART所有发送都由此任务完成，避免帧字节交错
        // 队列为空时最多等 10 ms，然后继续维护链路。
        /* 例如 USB → BLE → USB，虽然模式名称相同，代次已经改变，切换前的报告应丢弃。 */
        if (xQueueReceive(s_reports, &message, pdMS_TO_TICKS(10)) != pdPASS)
            continue;
        if (message.generation != s_generation)
        {
            g_rtos_stats.mode_discards++;
            continue;
        }
        /* 左键按住时从 USB 切到 BLE，要先给 USB 发一次全松开，避免旧主机一直拖动。 */
        if (message.mode != previous_mode)
        {
            /* 尝试给旧主机释放按键；失联时不能保证送达，也不能永久等。 */
            if (!Transport_Send(previous_mode, zero, message.dpi))
                g_rtos_stats.release_failed++;
            previous_mode = message.mode;
        }
        /* 给旧通道发释放报告期间，输入任务仍可能切模式，因此必须再检查一次。 */
        if (message.generation != s_generation)
            continue;
        if (xTaskGetTickCount() - message.time > pdMS_TO_TICKS(50))
        {
            g_rtos_stats.stale_reports++;
            continue; /* 不在断链恢复后回放过期运动。 */
        }
        /* 这里才做三选一。执行途中Input醒来可以抢占CPU，但不会撤销硬件传输。
         * 本版不是完整的切换握手：检查后仍可能发生切换，已有在途包可以完成。
         */
        if (Transport_Send(message.mode, message.report, message.dpi))
            g_rtos_stats.tx_reports++;
        else
            g_rtos_stats.tx_failed++;
    }
}

/* 后台服务任务：低优先级，负责日志，不抢占采集和传输。
 * 每10ms检查一次，但RF统计约每1秒、RTOS统计每2秒才打印。
 */
static void ServiceTask(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    u32 last_stats = g_ms_tick;
    u8 previous_dpi = Mouse_GetDPILevel();
    (void)arg;
    for (;;)
    {
        USB_EventPrint(); /* 调试字符串只从低优先级任务输出。 */
        SI24R1_App_Task();
        if (Mouse_GetDPILevel() != previous_dpi)
        {
            previous_dpi = Mouse_GetDPILevel();
            printf("DPI=%u\r\n", (unsigned int)Mouse_DPIValue(previous_dpi));
        }
        if ((u32)(g_ms_tick - last_stats) >= 2000U)
        {
            last_stats = g_ms_tick;
            /* 历史最小剩余堆和最小栈余量，用于判断预算够不够。
             * 栈水位是按填充值估算的余量，不是任务实时CPU占用。
             */
            g_rtos_stats.min_free_heap = xPortGetMinimumEverFreeHeapSize();
            g_rtos_stats.input_stack_free = uxTaskGetStackHighWaterMark(s_input);
            g_rtos_stats.tx_stack_free = uxTaskGetStackHighWaterMark(s_tx);
            g_rtos_stats.service_stack_free = uxTaskGetStackHighWaterMark(s_service);
            printf("RTOS: in=%lu tx=%lu full=%lu stale=%lu fail=%lu heap=%lu\r\n",
                   (unsigned long)g_rtos_stats.input_cycles, (unsigned long)g_rtos_stats.tx_reports,
                   (unsigned long)g_rtos_stats.queue_full,
                   (unsigned long)g_rtos_stats.stale_reports, (unsigned long)g_rtos_stats.tx_failed,
                   (unsigned long)g_rtos_stats.min_free_heap);
            printf("UI: stage=%u lcd=%04x touch=%s dma=%lu err=%lu/%lu stack=%lu\r\n",
                   (unsigned)g_ui_stats.stage, (unsigned)g_ui_stats.lcd_id,
                   g_ui_stats.touch_backend == 2 ? "XPT-ADC" : g_touch_product,
                   (unsigned long)g_lcd_dma_done, (unsigned long)g_ui_stats.dma_timeouts,
                   (unsigned long)g_lcd_dma_errors, (unsigned long)g_ui_stats.stack_free);
            printf("PWR: active=%u mot_low=%u armed=%u irq=%lu wake=%lu guard=%lu skip=%lu "
                   "wfi=%lu\r\n",
                   (unsigned)g_rtos_stats.input_active, (unsigned)g_rtos_stats.motion_pin_low,
                   (unsigned)g_rtos_stats.motion_irq_armed, (unsigned long)g_rtos_stats.motion_irqs,
                   (unsigned long)g_rtos_stats.motion_reads,
                   (unsigned long)g_rtos_stats.motion_guard_reads,
                   (unsigned long)g_rtos_stats.motion_skips,
                   (unsigned long)g_rtos_stats.cpu_sleep_entries);
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
    }
}

/* main只调用一次：先准备对象，再创建任务，最后交出CPU控制权给调度器。
 * xTaskCreate只是登记任务，调度器尚未启动时不会立即执行任务函数。
 */
void App_RtosStart(void)
{
    BaseType_t created;  // 任务创建结果：pdPASS=成功，pdFAIL=失败
    Board_IrqInit();
    Mouse_SettingsInit();
    s_reports = xQueueCreate(16, sizeof(ReportMessage)); // 16份消息，不是16字节
    configASSERT(s_reports != NULL); // 分配失败就记录并停住，不能用空句柄继续运行
    /* 参数：入口函数、调试名称、栈深度、入口参数、任务优先级、返回句柄的地址。
     * 此Cortex-M3端口1个栈单位=4字节，所以384字=1536字节，不是384字节。
     */
    created = xTaskCreate(InputTask, "Input", 384, NULL, 3, &s_input);
    configASSERT(created == pdPASS);
    created = xTaskCreate(TransferTask, "Transfer", 384, NULL, 2, &s_tx);
    configASSERT(created == pdPASS);
    created = xTaskCreate(ServiceTask, "Service", 768, NULL, 1, &s_service);
    configASSERT(created == pdPASS);
    App_UI_Start(); /* 独立低优先级UI，不把重绘塞进Input或Transfer。 */
    printf("FreeRTOS " tskKERNEL_VERSION_NUMBER " ready: Input/Transfer/Service/UI\r\n");
    printf("MOT PC5: hold=%ums guard=%ums; CPU Sleep only, sensor Rest/tickless unchanged\r\n",
           (unsigned)INPUT_ACTIVE_HOLD_MS, (unsigned)INPUT_IDLE_GUARD_MS);
    UART1_EnableAsync();              // 调度后的日志改成缓冲+中断搬运，避免等每个字节发完
    vTaskStartScheduler();            // 官方入口：创建空闲任务、配置节拍、切入首个任务
    App_AssertFailed("scheduler", 0); // 正常不会返回；常见返回原因是内核堆不足
}

void vApplicationIdleHook(void)
{
    /* 只暂停CPU，不切HSE/PLL、不关闭USB/UART/SPI/DMA，保留1ms SysTick。
     * WFI不是FreeRTOS阻塞API：Idle任务仍是运行中的空闲任务，不操作队列/打印。
     * PRIMASK短暂屏蔽ISR执行以封住“先处理唤醒事件、随后才睡”的竞态。
     * 新中断挂起可使WFI退出，恢复中断后立刻处理；不能把此写法套成Stop方案。
     */
    __disable_irq();
    if ((SCB->ICSR & (SCB_ICSR_PENDSVSET | SCB_ICSR_PENDSTSET)) == 0)
    {
        Reg_Clr(SCB->SCR, SCB_SCR_SLEEPDEEP); // SCB.SCR.SLEEPDEEP=0：仅Sleep
        g_rtos_stats.cpu_sleep_entries++;
        __dsb(portSY_FULL_READ_WRITE);
        __wfi();
        __isb(portSY_FULL_READ_WRITE);
    }
    __enable_irq();
}

/* 断言/堆不足/栈溢出统一落到这里。不要在这里printf：打印路径也可能已经损坏。 */
void App_AssertFailed(const char *file, u32 line)
{
    g_rtos_stats.fault_file = file;
    g_rtos_stats.fault_line = line;
    portDISABLE_INTERRUPTS(); // 本端口提升BASEPRI，并非屏蔽所有更高紧急程度的中断
    for (;;)
    {
    } /* 不依赖printf；在调试器查看故障文件和行号。 */
}
/* 以下函数名由官方约定；实现由项目提供，内核检测异常时会回调我们。 */
void vApplicationMallocFailedHook(void)
{
    App_AssertFailed("heap", 0);
}
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    App_AssertFailed(name, 0);
}
