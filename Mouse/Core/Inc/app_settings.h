#ifndef APP_SETTINGS_H
#define APP_SETTINGS_H

#include "reg32f1.h"

/* UI和远程命令共用的设置入口：1=查询，2=设置DPI。返回1只代表已排队。 */
u8 Mouse_SettingsRequest(u32 id, u8 operation, u16 dpi);
typedef struct
{
    u32 updated_ms, local_id;
    u16 dpi;
    u8 reg, mode, local_status;
} MouseSettingsState;
u8 Mouse_SettingsLocalRequest(u32 id, u8 operation, u16 dpi);
void Mouse_SettingsGetState(MouseSettingsState *state); /* 读快照，不访问SPI */
void Mouse_SettingsInit(void);
void Mouse_SettingsInputPoll(void); /* Input任务：解析命令、独占传感器执行 */
void Mouse_SettingsTxPoll(void);    /* Transfer任务：独占UART发送结果 */

#endif
