#include "esp32_link.h"
#include "uart.h"
#include "systick.h"

#define ESP_SETTINGS_SIZE 12U

typedef enum
{
    WAIT_AA,
    WAIT_55,
    READ_LENGTH,
    READ_PAYLOAD,
    READ_SUM
} ParseState;

void ESP32_Link_Init(void)
{
    UART3_EnableRx();
}

/* AA 55 0C | C1 op id[4] dpi[2] ... version | sum，字段按小端排列。 */
u8 ESP32_Link_Parse(u8 byte, u32 now, EspCommand *cmd)
{
    static ParseState state;
    static u32 last_byte;
    static u8 payload[ESP_SETTINGS_SIZE], index, sum;

    if ((u32)(now - last_byte) > 100U)
        state = WAIT_AA;
    last_byte = now;

    switch (state)
    {
    case WAIT_AA:
        if (byte == 0xAA)
            state = WAIT_55;
        break;
    case WAIT_55:
        state = byte == 0x55 ? READ_LENGTH : (byte == 0xAA ? WAIT_55 : WAIT_AA);
        break;
    case READ_LENGTH:
        index = sum = 0;
        state = byte == ESP_SETTINGS_SIZE ? READ_PAYLOAD : WAIT_AA;
        break;
    case READ_PAYLOAD:
        payload[index++] = byte;
        sum = (u8)(sum + byte);
        if (index == ESP_SETTINGS_SIZE)
            state = READ_SUM;
        break;
    case READ_SUM:
        state = byte == 0xAA ? WAIT_55 : WAIT_AA;
        if (byte != sum || payload[0] != 0xC1 || payload[11] != 1)
            break;

        cmd->op = payload[1];
        cmd->id = (u32)payload[2] | ((u32)payload[3] << 8) |
                  ((u32)payload[4] << 16) | ((u32)payload[5] << 24);
        cmd->dpi = (u16)(payload[6] | ((u16)payload[7] << 8));
        return 1;
    default:
        state = WAIT_AA;
        break;
    }
    return 0;
}

/* 每消耗一个字节就扣除预算，避免持续串口流量占满输入任务。 */
u8 ESP32_Link_Read(EspCommand *cmd, u8 *budget)
{
    u8 byte;
    while (*budget && UART3_TryRead(&byte))
    {
        --*budget;
        if (ESP32_Link_Parse(byte, g_ms_tick, cmd))
            return 1;
    }
    return 0;
}

/* 发往 ESP32 的串口帧：AA 55 | 长度 | 数据 | 校验和。
 * 长度只计算数据部分，校验和取数据累加的低 8 位。鼠标报告 6 字节，设置回执 12 字节。 */
static void send_payload(const u8 *data, u8 len)
{
    u8 frame[ESP_SETTINGS_SIZE + 4U], i, sum = 0;
    frame[0] = 0xAA;
    frame[1] = 0x55;
    frame[2] = len;
    for (i = 0; i < len; ++i)
    {
        frame[i + 3] = data[i];
        sum = (u8)(sum + data[i]);
    }
    frame[len + 3] = sum;
    UART3_SendBuf(frame, (u16)(len + 4));
}

void ESP32_Link_SendResult(const EspResult *result)
{
    // 显式编码，避免把结构体的对齐填充写上串口。
    u8 payload[ESP_SETTINGS_SIZE] = {
        0xC2, result->op,
        (u8)result->id, (u8)(result->id >> 8), (u8)(result->id >> 16), (u8)(result->id >> 24),
        (u8)result->dpi, (u8)(result->dpi >> 8),
        result->status, result->raw, result->mode, 1
    };
    send_payload(payload, sizeof(payload));
}

void ESP32_Link_Send_Report(const u8 report[6])
{
    send_payload(report, 6);
}
