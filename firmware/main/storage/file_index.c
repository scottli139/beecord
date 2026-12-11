// 录音文件索引与元数据实现。硬件无关；仅非实时索引重建经注入分配器扩容，
// 单实例。解析规则与容错约定见 file_index.h 头注释。
#include "file_index.h"

#if defined(ESP_PLATFORM) && !defined(BEECORD_FILE_INDEX_CRC_BUF_INTERNAL)
#include "esp_attr.h"
#define FILE_INDEX_EXT_RAM EXT_RAM_BSS_ATTR
#else
#define FILE_INDEX_EXT_RAM
#endif

#include <stdlib.h>
#include <string.h>
#include <strings.h> // strcasecmp

#include "crc16.h"

// ---------- 静态状态（单实例；索引数组在服务任务中扩容，其余缓冲静态） ----------

static buzz_file_io_t s_io;
static bool s_ready;

// 索引在非实时服务任务中按需扩容；目标侧经注入分配器落 PSRAM。
static buzz_file_entry_t *s_ids;
static uint32_t s_ids_cap;

static void *index_realloc(void *ptr, size_t size)
{
    if (s_io.realloc != NULL) {
        return s_io.realloc(s_io.ctx, ptr, size);
    }
    return realloc(ptr, size);
}

static void index_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    if (s_io.free != NULL) {
        s_io.free(s_io.ctx, ptr);
    } else {
        free(ptr);
    }
}

static bool ensure_capacity(uint32_t need)
{
    if (need <= s_ids_cap) {
        return true;
    }
    uint32_t cap = s_ids_cap == 0u ? 64u : s_ids_cap;
    while (cap < need) {
        if (cap > UINT32_MAX / 2u) {
            return false;
        }
        cap *= 2u;
    }
    const size_t bytes = (size_t)cap * sizeof(*s_ids);
    if (bytes / (size_t)cap != sizeof(*s_ids)) {
        return false;
    }
    void *grown = index_realloc(s_ids, bytes);
    if (grown == NULL) {
        return false;
    }
    s_ids = grown;
    s_ids_cap = cap;
    return true;
}

// 解析复用缓冲（静态避免占调用栈；服务任务单上下文串行使用）。
// 窗口宏先于缓冲定义，供其定长。
#define BUZZ_WAV_SCAN_CAP 1024u  // WAV fmt/data chunk 扫描窗口（M3 头固定 44B，余量为容错）
#define BUZZ_OGG_SCAN_MAX 65536u // OGG 尾扫窗口上限（读文件尾 64 KB）
#define BUZZ_OGG_GRANULE_HZ 48000u // RFC 7845：Opus granule 为 48 kHz 域采样数

static uint8_t s_chunk[4096];           // OGG 尾扫块
static uint8_t s_page_hdr[27u + 255u]; // OGG 候选页头 + 段表

// 流式 CRC 读缓冲：16 KB 大块读摊薄 FAT/SD 每簇开销（512B 实测 ~4 MB/s）。
// 兼作 WAV 头扫描窗口（BUZZ_WAV_SCAN_CAP 仅取前 1 KB）。
// 2.06 为保留内部 RAM 落 PSRAM；2.16 保持内部 RAM，可直接 DMA 多块读，
// 避免 IDF 5.5 的 PSRAM 非对齐兼容路径退化为逐扇区读取。
#define BUZZ_CRC_IO_BUF_LEN 16384u
static FILE_INDEX_EXT_RAM uint8_t s_io_buf[BUZZ_CRC_IO_BUF_LEN];

// ---------- 小端读取 ----------

static uint16_t rd16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint64_t rd64le(const uint8_t *p)
{
    return (uint64_t)rd32le(p) | ((uint64_t)rd32le(p + 4) << 32);
}

// ---------- id 过滤 ----------

static bool has_ext(const char *name, const char *ext)
{
    const size_t nlen = strlen(name);
    const size_t elen = strlen(ext);
    if (nlen < 4u + elen || nlen > BUZZ_FILE_ID_MAX_LEN) {
        return false;
    }
    // 扩展名比较大小写不敏感（FAT 文件名大小写不保证一致）
    return strcasecmp(name + nlen - elen, ext) == 0;
}

bool buzz_file_index_id_match(const char *name)
{
    if (name == NULL) {
        return false;
    }
    return strncmp(name, "REC_", 4u) == 0 &&
           (has_ext(name, ".WAV") || has_ext(name, ".OGG"));
}

static bool is_ogg_name(const char *name)
{
    return has_ext(name, ".OGG");
}

// ---------- WAV（RIFF）解析 ----------

// 解析 fmt/data chunk：byteRate 缺省 0（durationMs 归 0）；sampleRate/channels
// 取自 fmt chunk（缺省 0）。RIFF/WAVE 魔数缺失或 chunk 走不完时按损坏处理，
// 返回仍"成功"（duration 0）——crc16/size 不受影响，容错不报错。
static void wav_parse(const uint8_t *buf, uint32_t len, uint32_t *byte_rate,
                      uint32_t *data_size, uint32_t *rate, uint32_t *ch)
{
    *byte_rate = 0;
    *data_size = 0;
    *rate = 0;
    *ch = 0;
    if (len < 12u || memcmp(buf, "RIFF", 4u) != 0 || memcmp(buf + 8, "WAVE", 4u) != 0) {
        return;
    }
    uint32_t off = 12u;
    bool have_fmt = false;
    bool have_data = false;
    while (off + 8u <= len && !(have_fmt && have_data)) {
        const uint8_t *cid = buf + off;
        const uint32_t csize = rd32le(buf + off + 4u);
        const uint32_t avail = len - off - 8u; // chunk 数据在本窗口内可读字节
        if (memcmp(cid, "fmt ", 4u) == 0 && csize >= 16u && avail >= 16u) {
            *ch = rd16le(buf + off + 8u + 2u);
            *rate = rd32le(buf + off + 8u + 4u);
            *byte_rate = rd32le(buf + off + 8u + 8u);
            have_fmt = true;
        } else if (memcmp(cid, "data", 4u) == 0) {
            *data_size = csize; // RIFF 声明值即可，不必读穿数据体
            have_data = true;
        }
        // 奇数长 chunk 有 1 字节填充；步进到下一 chunk（越界即走不完，容错退出）
        const uint64_t next = (uint64_t)off + 8u + csize + (csize & 1u);
        if (next > len || next <= off) {
            break;
        }
        off = (uint32_t)next;
    }
}

// 计算 WAV durationMs 并给出 fmt 字段；fh 位于文件头（read_at 无游标，传入仅为
// 读源）。fsize == 0 时全部输出 0。
static void wav_meta(void *fh, uint32_t fsize, uint32_t *rate, uint32_t *ch,
                     uint32_t *duration_ms)
{
    *rate = 0;
    *ch = 0;
    *duration_ms = 0;
    if (fsize == 0u) {
        return;
    }
    const uint32_t want = fsize < BUZZ_WAV_SCAN_CAP ? fsize : BUZZ_WAV_SCAN_CAP;
    const long n = s_io.read_at(s_io.ctx, fh, 0u, s_io_buf, want);
    if (n < (long)want) {
        return; // 头读不全：按损坏处理（duration 0）
    }
    uint32_t byte_rate;
    uint32_t data_size;
    wav_parse(s_io_buf, (uint32_t)n, &byte_rate, &data_size, rate, ch);
    if (byte_rate > 0u) {
        *duration_ms = (uint32_t)(((uint64_t)data_size * 1000u) / byte_rate);
    }
}

// ---------- OGG 尾扫解析 ----------

// 从文件尾向前按块扫描，找最后一个 OggS 页（version=0 且 页头+段表+段数据
// 恰好到 EOF —— 即"最后一页"强校验，可排除 Opus 负载里 "OggS\x00" 的假阳性）。
// 返回 granule（48 kHz 域采样数）；找不到合法页返回 0（duration 0 语义）。
static uint64_t ogg_last_granule(void *fh, uint32_t fsize)
{
    if (fsize < 27u + 1u) {
        return 0;
    }
    const uint32_t window = fsize < BUZZ_OGG_SCAN_MAX ? fsize : BUZZ_OGG_SCAN_MAX;
    uint32_t covered = 0;
    while (covered < window) {
        const uint32_t rlen =
            window - covered > sizeof(s_chunk) ? (uint32_t)sizeof(s_chunk) : window - covered;
        const uint32_t off = fsize - covered - rlen;
        const long n = s_io.read_at(s_io.ctx, fh, off, s_chunk, rlen);
        if (n < (long)rlen) {
            return 0; // 尾扫读失败：按无合法页处理（duration 0，crc 另行计算不受影响）
        }
        // 块内从后向前找候选页首
        for (uint32_t i = rlen - 4u;; i--) {
            if (s_chunk[i] == 'O' && s_chunk[i + 1] == 'g' && s_chunk[i + 2] == 'g' &&
                s_chunk[i + 3] == 'S' && s_chunk[i + 4] == 0u) {
                const uint32_t page_off = off + i;
                // 读页头 + 段表（27 + nsegs 字节）；短读（候选贴近 EOF 等）
                // 一律视为假阳性，继续向前找
                const long hn = s_io.read_at(s_io.ctx, fh, page_off, s_page_hdr,
                                             (uint32_t)sizeof(s_page_hdr));
                if (hn >= 27) {
                    const uint32_t nsegs = s_page_hdr[26];
                    if (nsegs <= (uint32_t)hn - 27u) {
                        uint32_t body = 0;
                        for (uint32_t k = 0; k < nsegs; k++) {
                            body += s_page_hdr[27u + k];
                        }
                        const uint64_t page_total = 27u + nsegs + body;
                        if ((uint64_t)page_off + page_total == (uint64_t)fsize) {
                            return rd64le(s_page_hdr + 6); // 强校验通过：确为最后一页
                        }
                    }
                }
                // 假阳性（负载内 "OggS\x00"）：继续向前找
            }
            if (i == 0u) {
                break;
            }
        }
        covered += rlen;
    }
    return 0;
}

static uint32_t ogg_duration_ms(void *fh, uint32_t fsize)
{
    const uint64_t granule = ogg_last_granule(fh, fsize);
    return (uint32_t)((granule * 1000u) / BUZZ_OGG_GRANULE_HZ);
}

// ---------- 流式全文件 CRC ----------

static int file_crc16(void *fh, uint32_t fsize, uint16_t *out)
{
    uint16_t crc = BUZZ_CRC16_INIT;
    uint32_t off = 0;
    while (off < fsize) {
        const uint32_t want =
            fsize - off > sizeof(s_io_buf) ? (uint32_t)sizeof(s_io_buf) : fsize - off;
        const long n = s_io.read_at(s_io.ctx, fh, off, s_io_buf, want);
        if (n < 0) {
            return BUZZ_INDEX_ERR_IO;
        }
        if (n == 0) {
            break; // 短文件（声明 size 与实际不符）：按已读部分结算
        }
        crc = buzz_crc16_update(crc, s_io_buf, (size_t)n);
        off += (uint32_t)n;
    }
    *out = crc;
    return BUZZ_OK;
}

// ---------- RAM CRC 缓存（FILE_INFO 与 DL_BEGIN 共享） ----------
//
// 依据：录音文件写一次不改——recorder 只新建递增名文件、从不改写已有文件，
// 同名同 size 即同内容，故 (id, size) 作 key 安全。容量 32 项静态小表，线性
// 查找（N 小、调用低频）；写满后顺序覆盖最旧槽。删除路径在音频提交后按 ID
// 失效全部槽，避免同名同 size 重建误命中旧 CRC。

#define BUZZ_CRC_CACHE_CAP 32u

typedef struct {
    char id[BUZZ_FILE_ID_MAX_LEN + 1u];
    uint32_t size;
    uint16_t crc16;
} buzz_crc_cache_slot_t;

static buzz_crc_cache_slot_t s_crc_cache[BUZZ_CRC_CACHE_CAP];
static uint32_t s_crc_cache_len; // 已占用槽数（顺序填充，写满后由 next 覆盖）
static uint32_t s_crc_cache_next;

static bool crc_cache_lookup(const char *id, uint32_t size, uint16_t *out)
{
    for (uint32_t i = 0; i < s_crc_cache_len; i++) {
        if (s_crc_cache[i].size == size && strcmp(s_crc_cache[i].id, id) == 0) {
            *out = s_crc_cache[i].crc16;
            return true;
        }
    }
    return false;
}

static void crc_cache_store(const char *id, uint32_t size, uint16_t crc)
{
    uint32_t slot;
    if (s_crc_cache_len < BUZZ_CRC_CACHE_CAP) {
        slot = s_crc_cache_len++;
    } else {
        slot = s_crc_cache_next;
        s_crc_cache_next = (s_crc_cache_next + 1u) % BUZZ_CRC_CACHE_CAP;
    }
    memset(&s_crc_cache[slot], 0, sizeof(s_crc_cache[slot]));
    strncpy(s_crc_cache[slot].id, id, BUZZ_FILE_ID_MAX_LEN);
    s_crc_cache[slot].size = size;
    s_crc_cache[slot].crc16 = crc;
}

static void crc_cache_invalidate(const char *id)
{
    uint32_t kept = 0;
    for (uint32_t i = 0; i < s_crc_cache_len; i++) {
        if (strcmp(s_crc_cache[i].id, id) == 0) {
            continue;
        }
        if (kept != i) {
            s_crc_cache[kept] = s_crc_cache[i];
        }
        kept++;
    }
    for (uint32_t i = kept; i < s_crc_cache_len; i++) {
        memset(&s_crc_cache[i], 0, sizeof(s_crc_cache[i]));
    }
    s_crc_cache_len = kept;
    s_crc_cache_next = 0;
}

// ---------- 打开并解析（list 切片与 info 共用） ----------

static void *open_by_id(const char *id)
{
    return s_io.open(s_io.ctx, id);
}

// 填齐 entry 的 size/durationMs（按扩展名分派解析）；打开失败返回
// BUZZ_INDEX_ERR_NOT_FOUND，读失败返回 BUZZ_INDEX_ERR_IO。
static int fill_entry(buzz_file_entry_t *entry)
{
    void *fh = open_by_id(entry->id);
    if (fh == NULL) {
        return BUZZ_INDEX_ERR_NOT_FOUND;
    }
    const long fsize = s_io.size(s_io.ctx, fh);
    if (fsize < 0) {
        s_io.close(s_io.ctx, fh);
        return BUZZ_INDEX_ERR_IO;
    }
    entry->size = (uint32_t)fsize;
    if (is_ogg_name(entry->id)) {
        entry->durationMs = ogg_duration_ms(fh, (uint32_t)fsize);
    } else {
        uint32_t rate;
        uint32_t ch;
        wav_meta(fh, (uint32_t)fsize, &rate, &ch, &entry->durationMs);
    }
    s_io.close(s_io.ctx, fh);
    return BUZZ_OK;
}

// ---------- sidecar 元数据 ----------

static bool load_meta(const char *audio_name, rec_meta_t *out)
{
    char sidecar[REC_META_NAME_MAX + 1u];
    if (rec_meta_sidecar_name(audio_name, sidecar, sizeof(sidecar)) != 0) {
        return false;
    }
    void *fh = open_by_id(sidecar);
    if (fh == NULL) {
        return false;
    }
    const long size = s_io.size(s_io.ctx, fh);
    if (size <= 0 || size >= REC_META_JSON_CAP) {
        s_io.close(s_io.ctx, fh);
        return false;
    }
    char json[REC_META_JSON_CAP];
    const long n = s_io.read_at(s_io.ctx, fh, 0u, (uint8_t *)json, (uint32_t)size);
    s_io.close(s_io.ctx, fh);
    if (n != size) {
        return false;
    }
    json[size] = '\0';
    return rec_meta_decode(json, out) == 0;
}

static bool sidecar_crc16(const char *id, uint32_t size, uint16_t *out)
{
    rec_meta_t meta;
    if (!load_meta(id, &meta) || !meta.has_audio_crc || meta.audio_size != size) {
        return false;
    }
    *out = meta.audio_crc16;
    return true;
}

static void entry_apply_meta(buzz_file_entry_t *entry, const rec_meta_t *meta)
{
    strncpy(entry->recording_id, meta->recording_id, REC_META_ID_LEN);
    entry->recording_id[REC_META_ID_LEN] = '\0';
    entry->started_at_epoch_ms = meta->started_at_epoch_ms;
    entry->started_at_utc_offset_min = meta->started_at_utc_offset_min;
    entry->time_quality = meta->time_quality;
    entry->has_started_at = meta->has_started_at;
}

// ---------- 排序：可推导起录时间（本地挂钟域）新→旧 ----------
//
// 起录时间的两个可推导来源，同属"起录时设备 RTC 显示的本地日历时间"域，可直接比较：
//   1. sidecar 已对时（has_started_at）：utc + 原始 UTC 偏移精确还原起录本地挂钟
//      （rec_meta_capture_time 的逆运算），与文件名时间戳同域；
//   2. 文件名时间戳 REC_YYYYMMDD_HHMMSS[_后缀].EXT：RTC 有效但未对时、或 sidecar
//      缺失/损坏（旧格式降级）的条目仍保留秒级起录本地时间。
// 未对时条目没有偏移证据，无法可靠换算 UTC，故统一在本地挂钟域排序：与用户在
// 设备上看到的时间一致；仅当历史中途改过 UTC 偏移时才可能与真实 UTC 先后有出入。
// 无法推导时间的条目（RTC 无效期的无日期名、旧序号名、非法日历）排在全部可推导
// 条目之后；同键与无时间组内按文件名降序，保证全序、分页稳定。

static bool parse_fixed_digits(const char *p, size_t n, uint32_t *out)
{
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (p[i] < '0' || p[i] > '9') {
            return false;
        }
        v = v * 10u + (uint32_t)(p[i] - '0');
    }
    *out = v;
    return true;
}

// 文件名 REC_YYYYMMDD_HHMMSS 后接 '_' 或 '.' 时解析本地日历；非法日历不采信。
static bool name_local_epoch_s(const char *id, int64_t *out)
{
    if (strlen(id) < 20u || memcmp(id, "REC_", 4u) != 0 || id[12] != '_' ||
        (id[19] != '_' && id[19] != '.')) {
        return false;
    }
    uint32_t year;
    uint32_t month;
    uint32_t day;
    uint32_t hour;
    uint32_t minute;
    uint32_t second;
    if (!parse_fixed_digits(id + 4, 4u, &year) || !parse_fixed_digits(id + 8, 2u, &month) ||
        !parse_fixed_digits(id + 10, 2u, &day) || !parse_fixed_digits(id + 13, 2u, &hour) ||
        !parse_fixed_digits(id + 15, 2u, &minute) ||
        !parse_fixed_digits(id + 17, 2u, &second)) {
        return false;
    }
    const rtc_datetime_t dt = {
        .year = (uint16_t)year,
        .month = (uint8_t)month,
        .day = (uint8_t)day,
        .hour = (uint8_t)hour,
        .minute = (uint8_t)minute,
        .second = (uint8_t)second,
    };
    if (!rtc_datetime_valid(&dt)) {
        return false;
    }
    const int64_t epoch = rtc_datetime_to_epoch(&dt);
    if (epoch < 0) {
        return false;
    }
    *out = epoch;
    return true;
}

static bool entry_sort_key(const buzz_file_entry_t *entry, int64_t *out)
{
    if (entry->has_started_at) {
        *out = entry->started_at_epoch_ms / 1000 +
               (int64_t)entry->started_at_utc_offset_min * 60;
        return true;
    }
    return name_local_epoch_s(entry->id, out);
}

static int cmp_entry_desc(const void *a, const void *b)
{
    const buzz_file_entry_t *ea = a;
    const buzz_file_entry_t *eb = b;
    int64_t key_a = 0;
    int64_t key_b = 0;
    const bool has_a = entry_sort_key(ea, &key_a);
    const bool has_b = entry_sort_key(eb, &key_b);
    if (has_a != has_b) {
        return has_a ? -1 : 1;
    }
    if (has_a && key_a != key_b) {
        return key_a > key_b ? -1 : 1;
    }
    return -strcmp(ea->id, eb->id);
}

// ---------- 索引重建 ----------

typedef struct {
    uint32_t count;
    uint32_t total;
    bool io_error;
    bool memory_error;
} collect_ctx_t;

static void collect_cb(void *cb_ctx, const char *name)
{
    collect_ctx_t *c = cb_ctx;
    if (!buzz_file_index_id_match(name)) {
        return;
    }
    void *fh = open_by_id(name);
    if (fh == NULL) {
        c->io_error = true;
        return;
    }
    const long size = s_io.size(s_io.ctx, fh);
    s_io.close(s_io.ctx, fh);
    if (size < 0) {
        c->io_error = true;
        return;
    }
    if (size == 0) {
        return;
    }
    c->total++;
    if (!ensure_capacity(c->count + 1u)) {
        c->memory_error = true;
        return;
    }
    buzz_file_entry_t *entry = &s_ids[c->count];
    memset(entry, 0, sizeof(*entry));
    strncpy(entry->id, name, BUZZ_FILE_ID_MAX_LEN);
    entry->id[BUZZ_FILE_ID_MAX_LEN] = '\0';
    rec_meta_t meta;
    if (load_meta(name, &meta)) {
        entry_apply_meta(entry, &meta);
    }
    c->count++;
}

bool buzz_file_orphan_candidate(const char *name, uint32_t size, bool is_regular)
{
    return is_regular && size == 0u && buzz_file_index_id_match(name);
}

static int index_list(uint32_t offset, uint32_t limit, buzz_file_entry_t *entries,
                      uint32_t entries_cap, uint32_t *out_total, uint32_t *out_count)
{
    if (!s_ready || entries == NULL || out_total == NULL || out_count == NULL) {
        return BUZZ_ERR_NULL;
    }
    if (limit == 0u || entries_cap < limit) {
        return BUZZ_ERR_ARG;
    }

    collect_ctx_t collector = {0};
    const long n_list = s_io.listdir(s_io.ctx, collect_cb, &collector);
    if (n_list < 0 || collector.io_error) {
        return BUZZ_INDEX_ERR_IO;
    }
    if (collector.memory_error) {
        return BUZZ_INDEX_ERR_MEMORY;
    }
    const uint32_t stored = collector.count;
    if (stored > 1u) {
        qsort(s_ids, stored, sizeof(s_ids[0]), cmp_entry_desc);
    }

    uint32_t count = 0;
    if (offset < stored) {
        count = stored - offset;
        if (count > limit) {
            count = limit;
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        entries[i] = s_ids[offset + i];
        (void)fill_entry(&entries[i]);
    }
    *out_total = collector.total;
    *out_count = count;
    return BUZZ_OK;
}

// ---------- 公开 API ----------

int buzz_file_index_init(const buzz_file_io_t *io)
{
    if (io == NULL || io->open == NULL || io->read_at == NULL || io->size == NULL ||
        io->close == NULL || io->listdir == NULL) {
        return BUZZ_ERR_NULL;
    }
    if (s_ready) {
        index_free(s_ids);
    }
    s_ids = NULL;
    s_ids_cap = 0;
    s_io = *io;
    s_crc_cache_len = 0; // init 复位缓存（启动期一次绑定；测试可确定性重放）
    s_crc_cache_next = 0;
    s_ready = true;
    return BUZZ_OK;
}

int buzz_file_index_list(uint32_t offset, uint32_t limit, buzz_file_entry_t *entries,
                         uint32_t entries_cap, uint32_t *out_total, uint32_t *out_count)
{
    if (limit == 0u) {
        limit = BUZZ_INDEX_PAGE_MAX;
    }
    if (limit > BUZZ_INDEX_PAGE_MAX) {
        limit = BUZZ_INDEX_PAGE_MAX;
    }
    return index_list(offset, limit, entries, entries_cap, out_total, out_count);
}

int buzz_file_index_list_all(buzz_file_entry_t *entries, uint32_t entries_cap,
                             uint32_t *out_total, uint32_t *out_count)
{
    return index_list(0u, entries_cap, entries, entries_cap, out_total, out_count);
}

int buzz_file_index_info(const char *id, buzz_file_info_t *out)
{
    if (!s_ready || id == NULL || out == NULL) {
        return BUZZ_ERR_NULL;
    }
    if (strchr(id, '/') != NULL || strchr(id, '\\') != NULL) {
        return BUZZ_ERR_ARG; // 路径穿越防线：id 只应是裸文件名
    }
    memset(out, 0, sizeof(*out));
    rec_meta_t meta = { 0 };
    if (load_meta(id, &meta)) {
        strncpy(out->recording_id, meta.recording_id, REC_META_ID_LEN);
        out->started_at_epoch_ms = meta.started_at_epoch_ms;
        out->started_at_utc_offset_min = meta.started_at_utc_offset_min;
        out->time_quality = meta.time_quality;
        out->has_started_at = meta.has_started_at;
    }

    void *fh = open_by_id(id);
    if (fh == NULL) {
        return BUZZ_INDEX_ERR_NOT_FOUND;
    }
    int ret = BUZZ_OK;
    const long fsize = s_io.size(s_io.ctx, fh);
    if (fsize < 0) {
        ret = BUZZ_INDEX_ERR_IO;
        goto done;
    }
    out->size = (uint32_t)fsize;
    if (!crc_cache_lookup(id, out->size, &out->crc16)) {
        if (meta.has_audio_crc && meta.audio_size == out->size) {
            out->crc16 = meta.audio_crc16;
            crc_cache_store(id, out->size, out->crc16);
        } else {
            ret = file_crc16(fh, (uint32_t)fsize, &out->crc16);
            if (ret != BUZZ_OK) {
                goto done;
            }
            crc_cache_store(id, out->size, out->crc16);
        }
    }
    if (is_ogg_name(id)) {
        strcpy(out->format, "ogg-opus"); // Opus in Ogg（RFC 7845）
        out->sampleRate = 16000u;        // M3 封装固定参数（OpusHead 不解析）
        out->channels = 1u;
        out->durationMs = ogg_duration_ms(fh, (uint32_t)fsize);
    } else {
        strcpy(out->format, "wav-pcm"); // 16 kHz/16 bit 单声道 PCM in RIFF
        wav_meta(fh, (uint32_t)fsize, &out->sampleRate, &out->channels, &out->durationMs);
    }
done:
    s_io.close(s_io.ctx, fh);
    return ret;
}

int buzz_file_index_delete(const char *id, buzz_file_delete_result_t *result)
{
    if (result != NULL) {
        memset(result, 0, sizeof(*result));
    }
    if (id == NULL || !buzz_file_index_id_match(id) || strchr(id, '/') != NULL ||
        strchr(id, '\\') != NULL) {
        return BUZZ_ERR_ARG;
    }
    if (!s_ready) {
        return BUZZ_ERR_NULL;
    }
    if (s_io.unlink == NULL) {
        return BUZZ_INDEX_ERR_IO;
    }

    void *fh = open_by_id(id);
    if (fh != NULL) {
        const long size = s_io.size(s_io.ctx, fh);
        s_io.close(s_io.ctx, fh);
        if (size < 0) {
            return BUZZ_INDEX_ERR_IO;
        }
        if (result != NULL) {
            result->audio_size = (uint32_t)size;
        }
    }
    const int audio_rc = s_io.unlink(s_io.ctx, id);
    if (audio_rc == -2) {
        return BUZZ_INDEX_ERR_BUSY;
    }
    if (audio_rc < 0) {
        return BUZZ_INDEX_ERR_IO;
    }
    if (result != NULL) {
        result->audio_existed = audio_rc == 0;
    }
    crc_cache_invalidate(id);

    char sidecar[REC_META_NAME_MAX + 1u];
    if (rec_meta_sidecar_name(id, sidecar, sizeof(sidecar)) != 0) {
        if (result != NULL) {
            result->cleanup_failed = true;
        }
        return BUZZ_OK;
    }
    if (s_io.unlink(s_io.ctx, sidecar) < 0 && result != NULL) {
        result->cleanup_failed = true;
    }
    return BUZZ_OK;
}

const buzz_file_io_t *buzz_file_index_io(void)
{
    return s_ready ? &s_io : NULL;
}

int buzz_file_index_crc16(const char *id, uint32_t size, uint16_t *out)
{
    if (!s_ready || id == NULL || out == NULL) {
        return BUZZ_ERR_NULL;
    }
    if (strchr(id, '/') != NULL || strchr(id, '\\') != NULL) {
        return BUZZ_ERR_ARG;
    }
    if (crc_cache_lookup(id, size, out)) {
        return BUZZ_OK;
    }
    if (sidecar_crc16(id, size, out)) {
        crc_cache_store(id, size, *out);
        return BUZZ_OK;
    }
    void *fh = open_by_id(id);
    if (fh == NULL) {
        return BUZZ_INDEX_ERR_NOT_FOUND;
    }
    int ret = BUZZ_OK;
    const long fsize = s_io.size(s_io.ctx, fh);
    if (fsize < 0) {
        ret = BUZZ_INDEX_ERR_IO;
    } else if ((uint32_t)fsize != size) {
        ret = BUZZ_INDEX_ERR_NOT_FOUND; // size 与实不符：视为该 key 不存在
    } else {
        ret = file_crc16(fh, (uint32_t)fsize, out);
        if (ret == BUZZ_OK) {
            crc_cache_store(id, size, *out);
        }
    }
    s_io.close(s_io.ctx, fh);
    return ret;
}
