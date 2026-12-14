#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "app_input_policy.h"

/* 直接测试固件所用的策略头文件，而不是在测试里重写另一份算法。
 * 这里不模拟GPIO电平、真实中断延迟、USB或传感器电流；这些必须上板验证。
 * 例：cc -std=c99 -Wall -Wextra -Werror -I Mouse/Core/Inc
 *         Mouse/Tests/input_policy_test.c -o /tmp/mouse-input-policy-test
 */
static void test_boot_reads_immediately(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 25U);
    assert(p.active == 1);
    assert(InputPolicy_ReadReason(&p, 25U, 0) == INPUT_READ_PERIODIC);
    assert(InputPolicy_WaitMs(&p, 25U) == 0);
}

static void test_active_cadence_is_not_irq_count(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_AfterRead(&p, 0, 1);
    assert(InputPolicy_ReadReason(&p, 1U, 1) == INPUT_READ_NONE);
    assert(InputPolicy_ReadReason(&p, 9U, 1) == INPUT_READ_NONE);
    assert(InputPolicy_WaitMs(&p, 9U) == 1U);
    assert(InputPolicy_ReadReason(&p, 10U, 1) == INPUT_READ_PERIODIC);
}

static void test_short_pause_does_not_enter_idle(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_Update(&p, 100U);
    assert(p.active);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS - 1U);
    assert(p.active);
    InputPolicy_NoteActivity(&p, INPUT_ACTIVE_HOLD_MS - 1U);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    assert(p.active);
    InputPolicy_Update(&p, 2U * INPUT_ACTIVE_HOLD_MS - 2U);
    assert(p.active);
    InputPolicy_Update(&p, 2U * INPUT_ACTIVE_HOLD_MS - 1U);
    assert(!p.active);
}

static void test_zero_samples_do_not_refresh_activity(void)
{
    InputPolicy p;
    uint32_t now;
    InputPolicy_Init(&p, 0);
    for (now = 0; now < INPUT_ACTIVE_HOLD_MS; now += INPUT_SAMPLE_MS)
    {
        InputPolicy_AfterRead(&p, now, 0);
        InputPolicy_Update(&p, now);
        assert(p.active);
    }
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    assert(!p.active);
    assert(p.last_activity_ms == 0);
}

static void test_idle_motion_reads_first_sample_immediately(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_AfterRead(&p, INPUT_ACTIVE_HOLD_MS - INPUT_SAMPLE_MS, 0);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    assert(!p.active);
    assert(InputPolicy_ReadReason(&p, INPUT_ACTIVE_HOLD_MS + 1U, 1) == INPUT_READ_MOTION);
    InputPolicy_AfterRead(&p, INPUT_ACTIVE_HOLD_MS + 1U, 1);
    assert(p.active);
    assert(p.last_activity_ms == INPUT_ACTIVE_HOLD_MS + 1U);
    assert(InputPolicy_WaitMs(&p, INPUT_ACTIVE_HOLD_MS + 1U) == INPUT_SAMPLE_MS);
}

static void test_guard_limits_fallback_wait(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    InputPolicy_AfterRead(&p, INPUT_ACTIVE_HOLD_MS, 0);
    assert(InputPolicy_ReadReason(&p, INPUT_ACTIVE_HOLD_MS + INPUT_IDLE_GUARD_MS - 1U, 0) ==
           INPUT_READ_NONE);
    assert(InputPolicy_WaitMs(&p, INPUT_ACTIVE_HOLD_MS + INPUT_IDLE_GUARD_MS - 1U) == 1U);
    assert(InputPolicy_ReadReason(&p, INPUT_ACTIVE_HOLD_MS + INPUT_IDLE_GUARD_MS, 0) ==
           INPUT_READ_GUARD);
    InputPolicy_AfterRead(&p, INPUT_ACTIVE_HOLD_MS + INPUT_IDLE_GUARD_MS, 1);
    assert(p.active); /* MOT异常时保底读取发现位移，也会回到正常周期采集。 */
}

static void test_spurious_motion_does_not_extend_active_window(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    assert(InputPolicy_ReadReason(&p, INPUT_ACTIVE_HOLD_MS + 1U, 1) == INPUT_READ_MOTION);
    InputPolicy_AfterRead(&p, INPUT_ACTIVE_HOLD_MS + 1U, 0);
    assert(!p.active);
    assert(p.last_activity_ms == 0);
    assert(InputPolicy_WaitMs(&p, INPUT_ACTIVE_HOLD_MS + 1U) == INPUT_IDLE_GUARD_MS);
}

static void test_button_hold_keeps_active(void)
{
    InputPolicy p;
    uint32_t now;
    const uint32_t held_until = INPUT_ACTIVE_HOLD_MS + 5000U;
    InputPolicy_Init(&p, 0);
    for (now = 0; now <= held_until; now += INPUT_SAMPLE_MS)
    {
        InputPolicy_NoteActivity(&p, now); /* Input对按住的按键执行同样的刷新。 */
        InputPolicy_Update(&p, now);
        assert(p.active);
    }
    InputPolicy_Update(&p, held_until + INPUT_ACTIVE_HOLD_MS - 1U);
    assert(p.active);
    InputPolicy_Update(&p, held_until + INPUT_ACTIVE_HOLD_MS);
    assert(!p.active);
}

static void test_activity_reactivates_idle_without_motion(void)
{
    InputPolicy p;
    InputPolicy_Init(&p, 0);
    InputPolicy_Update(&p, INPUT_ACTIVE_HOLD_MS);
    InputPolicy_NoteActivity(&p, INPUT_ACTIVE_HOLD_MS + 500U); /* 按键、模式、DPI变化。 */
    assert(p.active);
    assert(InputPolicy_ReadReason(&p, INPUT_ACTIVE_HOLD_MS + 500U, 0) == INPUT_READ_PERIODIC);
}

static void test_millisecond_wraparound(void)
{
    InputPolicy p;
    uint32_t start = UINT32_MAX - 100U;
    InputPolicy_Init(&p, start);
    InputPolicy_Update(&p, start + INPUT_ACTIVE_HOLD_MS - 1U);
    assert(p.active);
    InputPolicy_Update(&p, start + INPUT_ACTIVE_HOLD_MS);
    assert(!p.active);
    InputPolicy_AfterRead(&p, UINT32_MAX - 5U, 0);
    assert(InputPolicy_ReadReason(&p, 93U, 0) == INPUT_READ_NONE);
    assert(InputPolicy_ReadReason(&p, 94U, 0) == INPUT_READ_GUARD);
    InputPolicy_NoteActivity(&p, UINT32_MAX - 5U);
    assert(InputPolicy_ReadReason(&p, 3U, 0) == INPUT_READ_NONE);
    assert(InputPolicy_ReadReason(&p, 4U, 0) == INPUT_READ_PERIODIC);
}

static void test_return_after_twenty_minutes(void)
{
    InputPolicy p;
    const uint32_t returned = INPUT_ACTIVE_HOLD_MS + 20U * 60U * 1000U;
    InputPolicy_Init(&p, 0);
    InputPolicy_Update(&p, returned);
    assert(!p.active);
    /* 模拟刚做过保底读取，仍应响应MOT，不能再等保底周期或活跃保持门槛。 */
    InputPolicy_AfterRead(&p, returned - 1U, 0);
    assert(InputPolicy_ReadReason(&p, returned, 0) == INPUT_READ_NONE);
    assert(InputPolicy_ReadReason(&p, returned, 1) == INPUT_READ_MOTION);
    InputPolicy_AfterRead(&p, returned, 1);
    assert(p.active);
    assert(p.last_activity_ms == returned);
}

int main(void)
{
    test_boot_reads_immediately();
    test_active_cadence_is_not_irq_count();
    test_short_pause_does_not_enter_idle();
    test_zero_samples_do_not_refresh_activity();
    test_idle_motion_reads_first_sample_immediately();
    test_guard_limits_fallback_wait();
    test_spurious_motion_does_not_extend_active_window();
    test_button_hold_keeps_active();
    test_activity_reactivates_idle_without_motion();
    test_millisecond_wraparound();
    test_return_after_twenty_minutes();
    puts("PASS: 11 input-policy cases (boot/cadence/hold/idle/guard/keys/wrap/long-absence)");
    return 0;
}
