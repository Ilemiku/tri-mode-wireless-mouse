#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "board.h"
#include "key.h"
#include "Led.h"
#include "mouse.h"
#include "pwm3360.h"
#include "transport.h"
#include "usb_core.h"
#include "esp32_link.h"
#include "si24r1_app.h"
#include "uart.h"

GPIO_TypeDef pc, pe, pf;
EXTI_TypeDef exti;
AFIO_TypeDef afio;
RCC_TypeDef rcc;
NVIC_TypeDef nvic;
SCB_TypeDef scb;
vu8 usb_config_value;
vu32 g_ms_tick;
static u8 raw, fail_read, leds, usb_calls, rf_dpi, frame[16];
static u16 frame_len;

void Led_Set(u8 red, u8 green)
{
    leds = red | (green << 1);
}

void PWM3360_SetCPI(PWM3360_CPI_t value)
{
    raw = (u8)value;
}

u8 PWM3360_ReadReg(u8 addr)
{
    assert(addr == PWM3360_REG_Config1);
    return fail_read ? 0 : raw;
}

void PWM3360_ReadMotion(PWM3360_MotionData_t *motion)
{
    motion->delta_x = -2;
    motion->delta_y = 0x1234;
}

u8 USB_HW_EpTryTx(u8 ep, const u8 *buf, u16 len)
{
    assert(ep == 1 && len == 6 && buf[0] == 1);
    ++usb_calls;
    return 1;
}

u8 SI24R1_App_Transmit(const u8 report[6], u8 dpi)
{
    assert(report[0] == 1);
    rf_dpi = dpi;
    return 0;
}

void UART3_SendBuf(const u8 *data, u16 len)
{
    assert(len <= sizeof(frame));
    memcpy(frame, data, len);
    frame_len = len;
}

static void scan(unsigned count)
{
    while (count--)
        Mouse_ScanKeys();
}

static void test_input(void)
{
    u8 report[6];
    const u8 moving[] = {15, 0xFE, 0xFF, 0x34, 0x12, 0};
    const u8 idle[] = {15, 0, 0, 0, 0, 0};

    pe.IDR = pf.IDR = 0xFFFF;
    Key_Init();
    Mouse_Init();
    assert(leds == 1 && raw == 31 && Mouse_GetDPILevel() == 2);
    pe.IDR &= ~GPIO_PIN_0;
    scan(2);
    pe.IDR |= GPIO_PIN_0;
    scan(1);
    pe.IDR &= ~(GPIO_PIN_0 | GPIO_PIN_6 | GPIO_PIN_3 | GPIO_PIN_4);
    pf.IDR &= ~(GPIO_PIN_3 | GPIO_PIN_4);
    scan(2);
    Mouse_ReportButtons(report);
    assert(!report[0] && leds == 1 && raw == 31);
    scan(8);
    assert(Mouse_ModeGet() == MOUSE_MODE_2_4G && leds == 2 && raw == 63);
    Mouse_Report(report);
    assert(!memcmp(report, moving, sizeof(report)));
    Mouse_ReportButtons(report);
    assert(!memcmp(report, idle, sizeof(report)));
    pe.IDR = pf.IDR = 0xFFFF;
    scan(3);
    Mouse_ReportButtons(report);
    assert(!report[0] && leds == 2 && raw == 63);
    Mouse_ModeCycle();
    assert(leds == 3);
    Mouse_ModeCycle();
    assert(leds == 1);
    Mouse_DPICycle();
    assert(raw == 7 && Mouse_GetDPILevel() == 0);
    assert(Mouse_ApplyDPI(999) == 1 && raw == 7);
    fail_read = 1;
    assert(Mouse_ApplyDPI(1600) == 2 && Mouse_GetDPILevel() == 0);
    fail_read = 0;
    assert(Mouse_ApplyDPI(1600) == 0 && Mouse_GetDPILevel() == 1);
}

static void test_irq(void)
{
    const u32 mot = 1U << 5, rf = 1U << 6;
    afio.EXTICR[1] = 0xFFFF;
    exti.IMR = 0xFFFF;
    Board_IrqInit();
    assert(afio.EXTICR[1] == 0xF62F && exti.IMR == 0xFF9F);
    assert(nvic.IPR[23] == 0x60 && nvic.IPR[20] == 0x40);
    Board_RadioArm(1);
    assert(!Board_MotionArm(1) && (exti.IMR & rf));
    pc.IDR = mot;
    assert(Board_MotionArm(1));
    // 普通内存不模拟写 1 清除，检查写入值后手动设置下一次挂起。
    exti.PR = mot | rf;
    assert(Board_MotionTakeIrq() && exti.PR == mot && (exti.IMR & rf));
    exti.PR = rf;
    assert(Board_RadioTakeIrq() && exti.PR == rf);
    Board_RadioArm(0);
    exti.PR = mot | rf;
    assert(!Board_MotionTakeIrq() && !Board_RadioTakeIrq());
}

static u8 checksum(const u8 *bytes, unsigned count)
{
    u8 sum = 0;
    while (count--)
        sum += *bytes++;
    return sum;
}

static void test_transport(void)
{
    const u8 report[] = {1, 2, 3, 4, 5, 255};
    const u8 expected[] = {0xAA, 0x55, 6, 1, 2, 3, 4, 5, 255, 14};
    const EspResult result = {0x87654321U, 3200, 2, 0, 31, 1};
    const u8 reply[] = {0xAA, 0x55, 12, 0xC2, 2, 0x21, 0x43, 0x65, 0x87, 0x80, 12, 0, 31, 1, 1};
    EspCommand cmd;

    assert(!Transport_Send(MOUSE_MODE_USB, report, 0) && !usb_calls);
    usb_config_value = 1;
    assert(Transport_Send(MOUSE_MODE_USB, report, 0) && usb_calls == 1);
    assert(!Transport_Send(MOUSE_MODE_2_4G, report, 3) && rf_dpi == 3);
    assert(Transport_Send(MOUSE_MODE_BLE, report, 2));
    assert(frame_len == sizeof(expected) && !memcmp(frame, expected, frame_len));
    assert(!Transport_Send(99, report, 0));
    ESP32_Link_SendResult(&result);
    assert(frame_len == 16 && !memcmp(frame, reply, sizeof(reply)));
    assert(frame[15] == checksum(frame + 3, 12));

    frame[3] = 0xC1;
    for (unsigned i = 0; i < 16; ++i)
        assert(!ESP32_Link_Parse(frame[i], i, &cmd)); // 校验和错误
    frame[15] = checksum(frame + 3, 12);
    for (unsigned i = 0; i < 16; ++i)
        assert(!ESP32_Link_Parse(frame[i], i + (i < 8 ? 20 : 200), &cmd)); // 超时
    for (unsigned i = 0; i < 16; ++i)
        assert(ESP32_Link_Parse(frame[i], 0xFFFFFFF8U + i, &cmd) == (i == 15));
    assert(cmd.id == result.id && cmd.dpi == 3200 && cmd.op == 2);
}

int main(void)
{
    test_input();
    test_irq();
    test_transport();
    puts("layers: PASS");
    return 0;
}
