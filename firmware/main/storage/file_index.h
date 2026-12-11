// 录音文件索引与元数据：枚举 REC_*.*（.WAV/.OGG）、按可推导起录时间（本地挂钟域）
// 新→旧排序、分页（§5.2：limit 缺省 16、上限 16）、size/流式 CRC/时长及可选录音
// 身份与时间。
//
// 排序键（cmp_entry_desc）：sidecar 已对时条目由 started_at_epoch_ms + 原始 UTC
// 偏移还原起录本地挂钟；未对时/sidecar 缺失条目回退文件名内 REC_YYYYMMDD_HHMMSS
// 时间戳（非法日历不采信）；两者皆无的条目排在最后。同键按文件名降序，构成全序，
// 分页与容量截断结果稳定（截断保留最新条目）。
//
// 所有文件访问经回调注入；sidecar 缺失或损坏时按旧格式降级，不影响音频可见性。
// 索引仅在非实时服务任务重建，使用注入的 realloc/free 扩容；未注入时使用 libc。
// 分配失败显式返回 BUZZ_INDEX_ERR_MEMORY，不返回不完整列表。音频/BLE 回调不分配。
// 本模块硬件无关、单实例（buzz_file_index_init 绑定 io 表）。
//
// durationMs 解析规则：
//   WAV = 解析 RIFF fmt/data chunk：dataSize*1000/byteRate，sampleRate/channels
//         取自 fmt chunk；头损坏 → durationMs=0、sampleRate/channels=0（容错不报错）。
//   OGG = 读文件尾 64 KB（不足全读），从后向前找最后一个 OggS 页（version 字节
//         必须为 0，且 页头+段表+段数据恰好到 EOF 才认），granule（页头偏移 6，
//         8B LE）→ durationMs = granule*1000/48000（RFC 7845：Opus granule 为
//         48 kHz 域）；sampleRate/channels 固定 16000/1（M3 封装参数固定，
//         不解析 OpusHead）。找不到合法页 → durationMs=0。
// 0 字节文件：显式 info/CRC 查询仍保留 size=0、crc16=0xFFFF、durationMs=0 的
// 兼容语义；列表枚举与 total 则过滤 0 字节项（M5.5）。
//
#ifndef BUZZ_FILE_INDEX_H
#define BUZZ_FILE_INDEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "buzz_proto.h" // BUZZ_FILE_ID_MAX_LEN / BUZZ_OK 及错误码约定
#include "rec_meta.h"

#ifdef __cplusplus
extern "C" {
#endif

// 列表页大小上限（BUZZLINK.md §5.2：每页最多 16 条）
#define BUZZ_INDEX_PAGE_MAX 16u

// 索引容量已改为按需扩容；内存失败通过 BUZZ_INDEX_ERR_MEMORY 上报。
#define BUZZ_INDEX_ERR_MEMORY (-8)

// 本模块自有错误码（其余复用 buzz_proto.h 的 BUZZ_OK/BUZZ_ERR_NULL/BUZZ_ERR_ARG/
// BUZZ_ERR_SIZE）
#define BUZZ_INDEX_ERR_NOT_FOUND (-6) // 文件不存在（open 失败一律归此，含路径非法）
#define BUZZ_INDEX_ERR_IO (-7)        // 已打开文件的读/取大小或底层删除失败
#define BUZZ_INDEX_ERR_BUSY (-9)      // 删除时存储只读／写保护

// 目录枚举交付回调：name 为条目名（不含路径），仅在回调体内有效。
typedef void (*buzz_file_dirent_cb_t)(void *cb_ctx, const char *name);

// 文件 IO 注入表（基础五件套 + 可选 unlink）。ctx 为各回调共享的上下文（由实现方解释，可为 NULL）。
// 所有回调均在调用方（buzz 服务任务）上下文同步执行，实现方须保证其可重入安全
// （单文件句柄内串行使用即可）。
typedef struct {
    void *ctx;
    // 按路径只读打开（id 即文件名，路径拼接归实现方）。返回句柄或 NULL（失败）。
    void *(*open)(void *ctx, const char *path);
    // 从文件绝对偏移 off 处读 len 字节到 buf（pread 语义，句柄无游标状态）。
    // 返回实际读到的字节数（短读允许，0 = EOF）；<0 = 出错。
    long (*read_at)(void *ctx, void *fh, uint32_t off, uint8_t *buf, uint32_t len);
    // 文件大小（字节）；<0 = 出错。
    long (*size)(void *ctx, void *fh);
    // 关闭并释放句柄。
    void (*close)(void *ctx, void *fh);
    // 枚举目录全部条目，对每条调用 cb(cb_ctx, name)。返回交付条数；<0 = 出错。
    long (*listdir)(void *ctx, buzz_file_dirent_cb_t cb, void *cb_ctx);
    // 可选删除裸文件名对应的普通文件：0=删除成功，1=不存在，-2=只读／写保护，
    // 其他负值=底层 IO 错。
    // 实现方只能使用 unlink 语义，不得把目录删除暴露在通用 remove 路径中。
    int (*unlink)(void *ctx, const char *id);
    // 可选索引扩容分配器；仅服务任务重建索引时调用。NULL 使用 libc realloc/free。
    void *(*realloc)(void *ctx, void *ptr, size_t size);
    void (*free)(void *ctx, void *ptr);
} buzz_file_io_t;

// 列表页条目（BUZZLINK.md §8.2 files[] 元素）
typedef struct {
    char id[BUZZ_FILE_ID_MAX_LEN + 1u]; // 设备文件寻址 ID（当前为含扩展名文件名）
    char recording_id[REC_META_ID_LEN + 1u]; // 可选 UUIDv4；空串=旧格式
    int64_t started_at_epoch_ms;
    int32_t started_at_utc_offset_min;
    rec_meta_time_quality_t time_quality;
    bool has_started_at;
    uint32_t size;
    uint32_t durationMs;
} buzz_file_entry_t;

// 文件元数据（BUZZLINK.md §8.3）
typedef struct {
    char recording_id[REC_META_ID_LEN + 1u];
    int64_t started_at_epoch_ms;
    int32_t started_at_utc_offset_min;
    rec_meta_time_quality_t time_quality;
    bool has_started_at;
    uint32_t size;      // 文件字节数
    uint16_t crc16;     // 整文件流式 CRC-16/CCITT-FALSE（0 字节文件 = 0xFFFF）
    uint32_t durationMs;
    char format[12];    // "ogg-opus" / "wav-pcm"（容器-编码，见 buzz_cmds 决策注记）
    uint32_t sampleRate; // WAV 取自 fmt chunk（损坏为 0）；OGG 固定 16000
    uint32_t channels;  // WAV 取自 fmt chunk（损坏为 0）；OGG 固定 1
} buzz_file_info_t;

// 绑定 io 表（结构体拷贝）并复位模块状态；单实例，重复调用重新绑定。
// io 或其任一回调为 NULL 返回 BUZZ_ERR_NULL。
int buzz_file_index_init(const buzz_file_io_t *io);

// 重建索引（重新枚举 + 过滤 + 排序，排序键见文件头注释），取排序后
// [offset, offset+limit) 切片并填齐每个条目的 size/durationMs。limit 规则：0 = 缺省 16，>16 截为 16
// （§5.2）。entries/entries_cap 由调用方提供，entries_cap 不得小于有效 limit。
// 输出：*out_total = 匹配文件真实总数（可大于索引容量），*out_count = 切片条数
// （offset ≥ 可用条数时为 0，返回仍 BUZZ_OK）。
// 返回 BUZZ_OK；参数非法返回 BUZZ_ERR_NULL/BUZZ_ERR_ARG，容量不足返回
// BUZZ_ERR_SIZE，枚举 IO 出错返回 BUZZ_INDEX_ERR_IO。
int buzz_file_index_list(uint32_t offset, uint32_t limit, buzz_file_entry_t *entries,
                         uint32_t entries_cap, uint32_t *out_total, uint32_t *out_count);

// 本地 UI 快照用全量有效条目（最多 128 条），不改变协议 LIST 的 16 条分页上限。
int buzz_file_index_list_all(buzz_file_entry_t *entries, uint32_t entries_cap,
                             uint32_t *out_total, uint32_t *out_count);

// 查询单个文件元数据：open → size → 流式全文件 crc16 → 按扩展名解析
// durationMs/format/sampleRate/channels → close。
// id 含 '/' 或 '\\' 返回 BUZZ_ERR_ARG（路径穿越防线，调用方亦应先过滤）；
// 文件不存在返回 BUZZ_INDEX_ERR_NOT_FOUND；读失败返回 BUZZ_INDEX_ERR_IO。
int buzz_file_index_info(const char *id, buzz_file_info_t *out);

// id 合法性校验（file_index 内部与调用方共用）：以 "REC_" 前缀 + .WAV/.OGG
// 扩展名（扩展名大小写不敏感）且长度 ≤ BUZZ_FILE_ID_MAX_LEN。
bool buzz_file_index_id_match(const char *name);

typedef struct {
    bool audio_existed;   // 本次 unlink 命中音频；用于增量修正设备模型，不包括幂等重删
    bool cleanup_failed;  // 音频已删除／不存在后，sidecar 次要清理失败
    uint32_t audio_size;  // 删除前可读到的音频大小；0 字节文件不进入 LIST/设备总数
} buzz_file_delete_result_t;

// FILE_DELETE 的硬件无关主流程：校验裸录音 ID → 音频 unlink（主提交点）→
// 失效该 ID 的全部 CRC 缓存 → 删除同主名 sidecar。音频不存在与重复删除均成功；
// 音频删除失败返回 BUZZ_INDEX_ERR_IO，且不得继续清理 sidecar。音频已删除／不存在后，
// sidecar 删除失败仍返回 BUZZ_OK，经 result（可 NULL）报告实际命中与次要清理失败。
int buzz_file_index_delete(const char *id, buzz_file_delete_result_t *result);

// 启动孤儿清理的选择规则：仅普通文件、0 字节、合法录音文件名。
bool buzz_file_orphan_candidate(const char *name, uint32_t size, bool is_regular);

// 返回 init 时绑定的 io 表（指向模块静态存储）。buzz_dl 下载推流经此直接
// 读文件，保持"所有文件访问注入"的单一来源；未 init 返回 NULL。
const buzz_file_io_t *buzz_file_index_io(void);

// 整文件 CRC 计算/取缓存（FILE_INFO 与 DL_BEGIN 共享入口）：
// 先查 RAM 缓存（key = id + size），再读 sidecar 中成功封尾时写入的可选
// audioSize/audioCrc16（尺寸必须一致）；旧录音、恢复文件和 sidecar 缺失时回退
// 原文件流式扫描。命中 sidecar 后同样写入 RAM 缓存（容量 32 项，写满顺序覆盖）。
// 返回 BUZZ_OK / BUZZ_ERR_NULL / BUZZ_INDEX_ERR_NOT_FOUND / BUZZ_INDEX_ERR_IO。
int buzz_file_index_crc16(const char *id, uint32_t size, uint16_t *out);

#ifdef __cplusplus
}
#endif

#endif // BUZZ_FILE_INDEX_H
