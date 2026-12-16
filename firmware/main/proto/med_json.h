// 长度感知、零 malloc 的嵌套 JSON 扫描/写出（v0.6 MED_* 协议编解码）。
//
// 与 buzz_server.c 的扁平 NUL 结尾助手 buzz_json_get_* 并存、互不改动：
// med 入向消息可达 3600+ 字节，在 8 KB 的 buzz_cmds 任务栈上不得拷贝，
// 因此本模块全部按 (buf, len) 工作、不要求 NUL 结尾、不分配堆内存。
//
// 扫描器只接受标准 JSON 子集：对象/数组/字符串/整数/true/false/null；
// 不支持浮点数（MED_* 字段全部为整数），未知字段跳过时允许任意 JSON 数字。
// 字符串解码支持 \" \\ \/ \b \f \n \r \t 与 \uXXXX（含代理对 → UTF-8），
// 拒绝原始控制字符与孤立代理项。
#ifndef MED_JSON_H
#define MED_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MED_JSON_OK 0
#define MED_JSON_ERR_SYNTAX (-1) // 结构非法
#define MED_JSON_ERR_TYPE (-2)   // 值类型不符
#define MED_JSON_ERR_RANGE (-3)  // 数值越界 / 非法转义码点
#define MED_JSON_ERR_SIZE (-4)   // 输出缓冲不足
#define MED_JSON_MAX_DEPTH 16

typedef struct {
    const uint8_t *p;
    const uint8_t *end;
} med_json_t;

void med_json_init(med_json_t *j, const void *data, size_t len);

// 跳过空白；返回 MED_JSON_OK。
int med_json_ws(med_json_t *j);
// 窥视当前字符（已跳空白）；到结尾返回 0。
int med_json_peek(med_json_t *j, char *out);
// 期望并消费指定字符；不匹配返回 SYNTAX。
int med_json_expect(med_json_t *j, char c);
// 跳过空白后必须到达输入结尾（拒绝根值后的垃圾）。
int med_json_finish(med_json_t *j);

// 读取一个 JSON 字符串（含双引号）。
// out == NULL 时只校验并跳过；否则解码写入 out（NUL 结尾，cap 含 NUL）。
// decoded 可空，返回解码后的字节数（不含 NUL）。
int med_json_string(med_json_t *j, char *out, size_t cap, size_t *decoded);

// 严格整数解析：可选负号 + 十进制数字，拒绝前导零、小数、指数；后续必须是分隔符/结尾。
int med_json_i64(med_json_t *j, int64_t *out);
// 无符号 32 位（负数或超 0xFFFFFFFF → RANGE）。
int med_json_u32(med_json_t *j, uint32_t *out);
int med_json_bool(med_json_t *j, bool *out);
// 跳过任意 JSON 值（未知字段容错）；depth 为当前嵌套深度。
int med_json_skip_value(med_json_t *j, int depth);

// 对象/数组迭代器（拒绝尾逗号；结束后已消费 '}' / ']'）。
// 用法：
//   med_json_obj_begin(j, &it);
//   while ((rc = med_json_obj_next(&it, key, sizeof(key))) > 0) {
//       // 自行解析或 med_json_skip_value 跳过当前值
//   }
//   if (rc < 0) 结构非法
typedef struct {
    med_json_t *j;
    int state; // 0=刚进入 1=已有成员 2=已结束
} med_json_iter_t;

int med_json_obj_begin(med_json_t *j, med_json_iter_t *it);
// 返回 1=读到键（写入 key，cap 含 NUL）；0=对象结束（已消费 '}'）；<0 错误。
int med_json_obj_next(med_json_iter_t *it, char *key, size_t keycap);
int med_json_arr_begin(med_json_t *j, med_json_iter_t *it);
// 返回 1=有下一个元素（游标停在值首字符前）；0=数组结束（已消费 ']'）；<0 错误。
int med_json_arr_next(med_json_iter_t *it);

// ---------- 写出器（规范 JSON；支持仅计数模式） ----------

// buf == NULL 时进入仅计数模式：只累计 med_jw_bytes，不写内存、不置 overflow，
// 用于先算大小再决定动态截断页数（避免大栈缓冲）。
typedef struct {
    char *buf;
    size_t cap;
    size_t len; // 已写或将要写入的总字节数
    bool overflow;
} med_jw_t;

void med_jw_init(med_jw_t *w, char *buf, size_t cap);
void med_jw_putc(med_jw_t *w, char c);
void med_jw_raw(med_jw_t *w, const char *s); // 原样字面量（JSON 结构字符）
void med_jw_str(med_jw_t *w, const char *s, size_t len); // 带引号的 JSON 字符串
void med_jw_cstr(med_jw_t *w, const char *s);
void med_jw_u32(med_jw_t *w, uint32_t v);
void med_jw_i64(med_jw_t *w, int64_t v);
void med_jw_bool(med_jw_t *w, bool v);
// 32 位小写 hex 摘要（带引号，8 字符）
void med_jw_hex8(med_jw_t *w, uint32_t v);
// 16 字节 ID（带引号，32 位小写 hex）
void med_jw_id(med_jw_t *w, const uint8_t id[16]);

static inline size_t med_jw_bytes(const med_jw_t *w)
{
    return w->len;
}

static inline bool med_jw_ok(const med_jw_t *w)
{
    return !w->overflow;
}

#ifdef __cplusplus
}
#endif

#endif // MED_JSON_H
