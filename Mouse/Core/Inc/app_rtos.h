#ifndef APP_RTOS_H
#define APP_RTOS_H
#include "reg32f1.h"

/* 可在 Keil 中观察；统计不是性能测试结论。栈水位单位为32位字。 */
typedef struct
{
    u32 input_cycles;       // 输入任务完成了多少轮采集
    u32 tx_reports;         // 按各通道返回值判断，提交/发送成功多少份
    u32 queue_full;         // 报告队列满，拒绝了多少份新报告
    u32 stale_reports;      // 取出时已超过50ms，作废了多少份
    u32 mode_discards;      // 因模式代次不符而在第一次检查中丢弃的份数
    u32 tx_failed;          // 发送失败次数，包含USB未配置/忙、RF失败
    u32 release_failed;     // 切换模式时，向旧通道提交全释放报告失败次数
    u32 input_overruns;     // 单轮输入执行跨度达到或超过10tick的次数
    u32 rf_timeouts;        // RF等待通知到期且未收到通知的次数
    u32 min_free_heap;      // 自启动以来最少剩余的内核堆，单位字节
    u32 input_stack_free;   // 输入任务的历史最小剩余栈，单位32位字
    u32 tx_stack_free;      // 传输任务的历史最小剩余栈，单位32位字
    u32 service_stack_free; // 服务任务的历史最小剩余栈，单位32位字
    u32 motion_irqs;        // PC5下降沿实际进入共享中断的次数，不等于位移或采样次数
    u32 motion_reads;       // 空闲时由MOT通知/低电平触发的传感器读取次数
    u32 motion_guard_reads; // 空闲每100ms保底读取，防止MOT接线异常后完全失去移动
    u32 motion_skips;       // 维护轮次中跳过了多少次传感器SPI读取
    u32 input_idle_entries; // 无有效输入超过活跃保持门槛后进入采集空闲的次数
    u32 cpu_sleep_entries;  // 执行WFI次数，不是睡眠时长或电流测量结果
    u8 input_active;        // 1=活跃周期采集，0=空闲MOT+保底采集
    u8 motion_pin_low;      // 1=PC5当前读到低电平（MOT有效），供接线验证
    u8 motion_irq_armed;    // 1=EXTI5当前已放行；活跃时暂时屏蔽以避免中断风暴
    u32 fault_line;         // 断言失败时的行号；钩子故障可能记为0
    const char *fault_file; // 断言文件名或故障类型/任务名称
} App_RtosStats;
extern volatile App_RtosStats g_rtos_stats;
void App_RtosStart(void);
#endif
