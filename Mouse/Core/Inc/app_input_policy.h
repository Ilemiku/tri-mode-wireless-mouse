#ifndef APP_INPUT_POLICY_H
#define APP_INPUT_POLICY_H

#include <stdint.h>

/* 采集策略不访问GPIO/SPI，也不知道FreeRTOS任务是什么，方便在电脑上做边界测试。
 * 毫秒时间来自仍在运行的1ms节拍；这里没有启用Tickless或Stop。
 */
#define INPUT_SAMPLE_MS 10U
#define INPUT_ACTIVE_HOLD_MS (5U * 60U * 1000U) /* 调试期：连续5分钟无有效输入才退回空闲。 */
#define INPUT_IDLE_GUARD_MS 100U

typedef enum
{
    INPUT_READ_NONE = 0,
    INPUT_READ_PERIODIC,
    INPUT_READ_MOTION,
    INPUT_READ_GUARD
} InputReadReason;

typedef struct
{
    uint32_t last_activity_ms;
    uint32_t last_read_ms;
    uint8_t active;
} InputPolicy;

static inline void InputPolicy_Init(InputPolicy *policy, uint32_t now)
{
    policy->last_activity_ms = now;
    policy->last_read_ms = now - INPUT_SAMPLE_MS; /* 启动后立即读第一份，不等10ms。 */
    policy->active = 1;
}

static inline void InputPolicy_NoteActivity(InputPolicy *policy, uint32_t now)
{
    policy->last_activity_ms = now;
    policy->active = 1;
}

static inline void InputPolicy_Update(InputPolicy *policy, uint32_t now)
{
    /* 无符号差值允许毫秒计数器回绕；这些短超时不会跨越整个32位周期。 */
    if (policy->active && (uint32_t)(now - policy->last_activity_ms) >= INPUT_ACTIVE_HOLD_MS)
        policy->active = 0;
}

static inline InputReadReason InputPolicy_ReadReason(const InputPolicy *policy, uint32_t now,
                                                     uint8_t motion_pending)
{
    if (policy->active)
        return (uint32_t)(now - policy->last_read_ms) >= INPUT_SAMPLE_MS ? INPUT_READ_PERIODIC
                                                                         : INPUT_READ_NONE;
    if (motion_pending)
        return INPUT_READ_MOTION; /* 空闲第一次运动立即读，不额外延迟一个采样周期。 */
    if ((uint32_t)(now - policy->last_read_ms) >= INPUT_IDLE_GUARD_MS)
        return INPUT_READ_GUARD; /* 接线/电平/中断异常时的保底，不靠MOT永久卡住。 */
    return INPUT_READ_NONE;
}

static inline void InputPolicy_AfterRead(InputPolicy *policy, uint32_t now, uint8_t has_motion)
{
    policy->last_read_ms = now;
    if (has_motion)
        InputPolicy_NoteActivity(policy, now);
}

static inline uint32_t InputPolicy_WaitMs(const InputPolicy *policy, uint32_t now)
{
    uint32_t period = policy->active ? INPUT_SAMPLE_MS : INPUT_IDLE_GUARD_MS;
    uint32_t elapsed = (uint32_t)(now - policy->last_read_ms);
    return elapsed >= period ? 0U : period - elapsed;
}

#endif
