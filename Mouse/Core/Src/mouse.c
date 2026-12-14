#include "mouse.h"
#include "pwm3360.h"
#include "key.h"
#include "Led.h"

static u8 mouse_buttons; // bit0~3 = 键1~4
static u8 dpi_level;     // 当前档位下标
static mouse_mode_t mouse_mode = MOUSE_MODE_USB;
/* 档位表：下标即 dpi_level，切档就是"下标+1取模"后写 Config1 */
static const PWM3360_CPI_t dpi_table[MOUSE_DPI_COUNT] = {
    PWM3360_CPI_800, PWM3360_CPI_1600, PWM3360_CPI_3200, PWM3360_CPI_6400
};

/* 三种模式共用这 6 字节，位置从 0 开始计数。
 * 下标    0       1    2    3    4    5
 * 内容   按键    X低  X高  Y低  Y高  滚轮
 * 例如 01 02 00 FF FF 00 表示按住左键，X 增加 2，Y 减少 1，滚轮不动。
 * X、Y 是本次位移，重复发送同一份非零位移会让光标再走一次。 */
static void Mouse_BuildReport(const PWM3360_MotionData_t *motion, u8 report[6])
{
    // 有符号位移按 16 位小端发送，先转无符号再移位。
    u16 x = (u16)motion->delta_x;
    u16 y = (u16)motion->delta_y;

    report[0] = mouse_buttons;
    report[1] = (u8)x;
    report[2] = (u8)(x >> 8);
    report[3] = (u8)y;
    report[4] = (u8)(y >> 8);
    report[5] = 0; // 暂无滚轮
}

static void Mouse_ModeShow(void)
{
    // USB 红，2.4G 绿，BLE 双灯。
    Led_Set(mouse_mode != MOUSE_MODE_2_4G, mouse_mode != MOUSE_MODE_USB);
}

/* 普通键要同时处理按下和松开。功能键只在按下时执行一次，长按不会连续切档。 */
void Mouse_ScanKeys(void)
{
    static const u8 buttons[KEY_COUNT] = {
        [KEY_LEFT] = MOUSE_BTN_LEFT,
        [KEY_RIGHT] = MOUSE_BTN_RIGHT,
        [KEY_SIDE1] = MOUSE_BTN_MIDDLE,
        [KEY_SIDE2] = MOUSE_BTN_BACK,
    };
    u8 changed = Key_Scan();

    for (u8 i = 0; i < KEY_COUNT; ++i)
    {
        if (!(changed & (1U << i)))
            continue;

        u8 pressed = Key_Pressed((KeyId)i);
        if (buttons[i])
            Mouse_SetButton(buttons[i], pressed);
        else if (pressed && i == KEY_DPI)
            Mouse_DPICycle();
        else if (pressed && i == KEY_MODE)
            Mouse_ModeCycle();
    }
}

void Mouse_ModeCycle(void)
{
    /* 加 1 取模循环；MOUSE_MODE_NUM 是枚举，取模前转 int 避免混合类型警告 */
    mouse_mode = (mouse_mode_t)((mouse_mode + 1) % (int)MOUSE_MODE_NUM);
    Mouse_ModeShow();
}

mouse_mode_t Mouse_ModeGet(void)
{
    return mouse_mode;
}

u16 Mouse_DPIValue(u8 level)
{
    if (level >= MOUSE_DPI_COUNT)
        return 0;
    return (u16)(((u16)dpi_table[level] + 1U) * 100U);
}

void Mouse_Report(u8 report[6])
{
    PWM3360_MotionData_t motion;
    PWM3360_ReadMotion(&motion);
    Mouse_BuildReport(&motion, report);
}

void Mouse_ReportButtons(u8 report[6])
{
    /* 空闲维护包仍可携带按键释放、维持现有RF链路计时。
     * 必须把位移清零，不能把上次非零报告再发送一次。 */
    PWM3360_MotionData_t motion = {0};
    Mouse_BuildReport(&motion, report);
}

void Mouse_Init(void)
{
    mouse_buttons = 0;
    dpi_level = 2;                        // 与 PWM3360_Init 的 3200 对齐
    PWM3360_SetCPI(dpi_table[dpi_level]); // 显式同步一次
    mouse_mode = MOUSE_MODE_USB;          // 上电默认有线模式
    Mouse_ModeShow();
}

void Mouse_SetButton(u8 btn, u8 pressed)
{
    if (btn < 1 || btn > 4)
        return;
    if (pressed)
        mouse_buttons |= (1U << (btn - 1));
    else
        mouse_buttons &= ~(1U << (btn - 1));
}

void Mouse_DPICycle(void)
{
    u8 next = (u8)((dpi_level + 1U) % MOUSE_DPI_COUNT);
    (void)Mouse_ApplyDPI(Mouse_DPIValue(next));
    /* 档位变化由低优先级服务任务输出，输入任务不再执行printf。 */
}

u16 Mouse_ReadActualDPI(u8 *raw)
{
    *raw = PWM3360_ReadReg(PWM3360_REG_Config1);
    return (u16)(((u16)*raw + 1U) * 100U);
}

/* 例如 1600 DPI 对应 Config1 = 15。写完再读，读回一致才更新档位。
 * 返回 0 表示一致，1 表示没有该档，2 表示实际读数与目标不符。 */
u8 Mouse_ApplyDPI(u16 dpi)
{
    u8 i, raw;
    for (i = 0; i < MOUSE_DPI_COUNT; ++i)
    {
        if (Mouse_DPIValue(i) != dpi)
            continue;
        PWM3360_SetCPI(dpi_table[i]);
        if (Mouse_ReadActualDPI(&raw) != dpi)
            return 2; /* 硬件读回不匹配 */
        dpi_level = i;
        return 0;
    }
    return 1; /* 不支持的档位 */
}

u8 Mouse_GetDPILevel(void)
{
    return dpi_level;
}
