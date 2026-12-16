// 用药提醒 MED_* 命令 JSON 编解码（med_proto.h，W1 T1.4，BUZZLINK.md §8.8）。
// 硬件无关：解析/生成全部 MED_* 命令的请求与响应（含 in-payload 错误），
// 通过长度感知的 med_json 扫描器直接读取 (payload, length)，不经栈上拷贝。
#ifndef MED_PROTO_H
#define MED_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "med_model.h"
#include "med_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MED_ERR_CODE_BAD_REQUEST 4000
#define MED_ERR_CODE_BUSY 4009
#define MED_ERR_CODE_TOO_LARGE 4130
#define MED_ERR_CODE_STORAGE 4500
#define MED_ERR_CODE_PLAN_CONFLICT 4601
#define MED_ERR_CODE_EVENT_INVALID 4603
#define MED_ERR_CODE_INTERNAL 4999

#define MED_EVENTS_PAGE_MAX 12u // MED_EVENTS_RESP 单页上限（§8.8.6）

// 运行态快照（由 med_service 填入；proto 不读 RTC/NVS/录音状态）
typedef struct {
    bool time_valid;
    bool time_suspect;
    char local_date[MED_DATE_LEN + 1]; // "YYYY-MM-DD" 或 ""
    char local_time[6];                // "HH:MM" 或 ""
    bool write_busy;                   // OTA 接收/校验期间 → 写命令回 4009 busy
    uint32_t unsaved_count;            // 录音期未落盘条数
} med_proto_env_t;

// 处理一条已解码的 MED_* 请求（req_type 为 0x60/0x62/0x64/0x66/0x68/0x6A）。
// 把响应 JSON（含 in-payload 错误）写入 resp（容量 resp_cap，设备端为 BUZZ_SERVER_RESP_CAP=4096），
// 返回响应字节数（>0）；仅调用方参数错误（空指针等）返回 <0。
// 超缓冲/超协议层限制的请求由 buzz_server 层回 ERROR 帧 4130（不进入本函数）。
int med_proto_dispatch(med_store_t *st, const med_proto_env_t *env, uint8_t req_type,
                       const uint8_t *payload, uint32_t length, uint8_t *resp, size_t resp_cap);

// 解析并校验 MED_PLAN_SET_REQ 的规范 JSON（§8.8.2）；返回 0 成功，<0 失败。
// 只填充 out（成功时保证 med_plan_valid(out)）；不接触存储。
int med_proto_parse_plan_json(const uint8_t *json, uint32_t length, med_plan_t *out);

#ifdef __cplusplus
}
#endif

#endif // MED_PROTO_H
