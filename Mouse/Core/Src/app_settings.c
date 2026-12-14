#include "esp32_link.h"
#include "app_settings.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "mouse.h"
#include "systick.h"

/* ZE设置入口与UART管理协议。
 * Input拥有传感器；UI/网络只投递请求；Transfer统一发送结果。
 * 阅读顺序：Init -> Request/LocalRequest -> InputPoll -> TxPoll。
 * 本地快照与远端回执都来自寄存器读回，不靠界面选中值推断成功。
 */
typedef struct
{
    u32 id;   /* 请求序号；本地来源和网络来源分别关联 */
    u16 dpi;  /* set_dpi的目标值 */
    u8 op;    /* 1=读状态，2=设置DPI */
    u8 local; /* 1=触摸界面，0=网络或周期查询 */
} SettingRequest;
static QueueHandle_t s_requests, s_results;
static MouseSettingsState s_settings_state;

void Mouse_SettingsInit(void)
{
    s_requests = xQueueCreate(4, sizeof(SettingRequest));
    s_results = xQueueCreate(8, sizeof(EspResult));
    configASSERT(s_requests && s_results);
    ESP32_Link_Init();
}

static u8 Settings_Enqueue(u32 id, u8 operation, u16 dpi, u8 local)
{
    SettingRequest request = {id, dpi, operation, local};
    return s_requests && xQueueSend(s_requests, &request, 0) == pdPASS;
}

u8 Mouse_SettingsRequest(u32 id, u8 operation, u16 dpi)
{
    return Settings_Enqueue(id, operation, dpi, 0);
}

u8 Mouse_SettingsLocalRequest(u32 id, u8 operation, u16 dpi)
{
    return Settings_Enqueue(id, operation, dpi, 1);
}

void Mouse_SettingsGetState(MouseSettingsState *state)
{
    taskENTER_CRITICAL();
    *state = s_settings_state;
    taskEXIT_CRITICAL();
}

/* 触屏和网页都从这里设置 DPI。只有 Input 任务操作传感器，避免两个任务交错使用 SPI。
 * 触屏通过 local_id 找到自己的结果，网页通过串口回执中的 id 匹配请求。 */
static void Settings_Execute(SettingRequest request)
{
    static EspResult cached;
    static u8 have_cached;
    static SettingRequest previous;
    EspResult result = {0};

    // 仅重放同一来源的非零序号请求，避免重复写 Config1。
    if (have_cached && request.id && request.id == previous.id && request.op == previous.op &&
        request.dpi == previous.dpi && request.local == previous.local)
    {
        (void)xQueueSend(s_results, &cached, 0);
        return;
    }

    result.id = request.local ? 0 : request.id;
    result.op = request.op;
    if (request.op == 2)
        result.status = Mouse_ApplyDPI(request.dpi);
    else if (request.op != 1)
        result.status = 1;

    result.dpi = Mouse_ReadActualDPI(&result.raw);
    result.mode = (u8)Mouse_ModeGet();

    /* UI和网络共享Input拥有者，但本地请求ID不冒充网络请求ID。
     * 本地结果通过快照确认；送ESP的对应消息用ID=0作为主动状态。 */
    taskENTER_CRITICAL();
    s_settings_state.updated_ms = g_ms_tick;
    s_settings_state.dpi = result.dpi;
    s_settings_state.reg = result.raw;
    s_settings_state.mode = result.mode;
    if (request.local)
    {
        s_settings_state.local_id = request.id;
        s_settings_state.local_status = result.status;
    }
    taskEXIT_CRITICAL();
    if (request.id)
    {
        cached = result;
        previous = request;
        have_cached = 1;
    }
    (void)xQueueSend(s_results, &result, 0);
}

void Mouse_SettingsInputPoll(void)
{
    static u32 last_state;
    SettingRequest request;
    EspCommand cmd;
    u8 budget = 96;

    while (ESP32_Link_Read(&cmd, &budget))
        (void)Mouse_SettingsRequest(cmd.id, cmd.op, cmd.dpi);

    // 每轮最多执行一项设置，限制传感器 SPI 占用。
    if (xQueueReceive(s_requests, &request, 0) == pdPASS)
        Settings_Execute(request);

    /* 模式不需读SPI，Input每轮更新；DPI仍以实际寄存器读回为准。 */
    taskENTER_CRITICAL();
    s_settings_state.mode = (u8)Mouse_ModeGet();
    taskEXIT_CRITICAL();
    /* 主动状态快照：本地物理键/UI修改也能反映给网页，所有模式都能管理。 */
    if ((u32)(g_ms_tick - last_state) >= 1000 && uxQueueSpacesAvailable(s_requests))
    {
        last_state = g_ms_tick;
        (void)Mouse_SettingsRequest(0, 1, 0);
    }
}

/* Transfer 每轮最多取一条回执，与 BLE 报告依次发送，避免两帧字节混在一起。 */
void Mouse_SettingsTxPoll(void)
{
    EspResult result;
    if (xQueueReceive(s_results, &result, 0) == pdPASS)
        ESP32_Link_SendResult(&result);
}
