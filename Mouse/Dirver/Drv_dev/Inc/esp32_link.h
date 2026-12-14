#ifndef ESP32_LINK_H
#define ESP32_LINK_H

#include "reg32f1.h"

typedef struct
{
    u32 id;
    u16 dpi;
    u8 op;
} EspCommand;

typedef struct
{
    u32 id;
    u16 dpi;
    u8 op, status, raw, mode;
} EspResult;

void ESP32_Link_Init(void);
u8 ESP32_Link_Parse(u8 byte, u32 now, EspCommand *cmd);
u8 ESP32_Link_Read(EspCommand *cmd, u8 *budget);
void ESP32_Link_SendResult(const EspResult *result);
void ESP32_Link_Send_Report(const u8 report[6]);

#endif
