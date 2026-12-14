#include "transport.h"
#include "mouse.h"
#include "usb_core.h"
#include "usb_hw.h"
#include "si24r1_app.h"
#include "esp32_link.h"

/* 成功分别表示 USB 提交、射频 ACK 或 UART 帧写出，均无法确认主机已处理。 */
/* 每次只走一个出口。USB 直接交给 EP1，2.4G 增加两个无线字段，BLE 经 UART3 送给 ESP32。
 * mode 取自这份报告。切换时还要向旧通道发松开报告，所以这里不能再查当前模式。 */
u8 Transport_Send(u8 mode, const u8 *report, u8 dpi)
{
    if (mode == MOUSE_MODE_USB)
        return usb_config_value == 1 && USB_HW_EpTryTx(1, report, 6); // &&短路：未配置不碰EP1
    if (mode == MOUSE_MODE_2_4G)
        return SI24R1_App_Transmit(report, dpi);
    if (mode == MOUSE_MODE_BLE)
    {
        ESP32_Link_Send_Report(report);
        return 1;
    }
    return 0;
}
