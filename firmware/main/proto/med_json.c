// 长度感知、零 malloc 的嵌套 JSON 扫描/写出实现（med_json.c，v0.6 MED_*）。
#include "med_json.h"

#include <stdio.h>
#include <string.h>

static void jskip_ws(med_json_t *j)
{
    while (j->p < j->end) {
        const uint8_t c = *j->p;
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        j->p++;
    }
}

void med_json_init(med_json_t *j, const void *data, size_t len)
{
    if (j == NULL) {
        return;
    }
    j->p = (const uint8_t *)data;
    j->end = (const uint8_t *)data + (data != NULL ? len : 0u);
}

int med_json_ws(med_json_t *j)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    return MED_JSON_OK;
}

int med_json_peek(med_json_t *j, char *out)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        if (out != NULL) {
            *out = '\0';
        }
        return MED_JSON_ERR_SYNTAX;
    }
    if (out != NULL) {
        *out = (char)*j->p;
    }
    return MED_JSON_OK;
}

int med_json_expect(med_json_t *j, char c)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end || *j->p != (uint8_t)c) {
        return MED_JSON_ERR_SYNTAX;
    }
    j->p++;
    return MED_JSON_OK;
}

int med_json_finish(med_json_t *j)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    return j->p == j->end ? MED_JSON_OK : MED_JSON_ERR_SYNTAX;
}

static int hexval(uint8_t c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static int hex4(med_json_t *j, uint32_t *out)
{
    if ((size_t)(j->end - j->p) < 4u) {
        return MED_JSON_ERR_SYNTAX;
    }
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        const int h = hexval(j->p[i]);
        if (h < 0) {
            return MED_JSON_ERR_SYNTAX;
        }
        v = (v << 4) | (uint32_t)h;
    }
    j->p += 4;
    *out = v;
    return MED_JSON_OK;
}

int med_json_string(med_json_t *j, char *out, size_t cap, size_t *decoded)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end || *j->p != '"') {
        return MED_JSON_ERR_TYPE;
    }
    j->p++;
    size_t n = 0;
    while (j->p < j->end) {
        const uint8_t c = *j->p++;
        if (c == '"') {
            if (out != NULL) {
                if (n >= cap) {
                    return MED_JSON_ERR_SIZE;
                }
                out[n] = '\0';
            }
            if (decoded != NULL) {
                *decoded = n;
            }
            return MED_JSON_OK;
        }
        if (c < 0x20u) {
            return MED_JSON_ERR_SYNTAX; // 原始控制字符非法
        }
        uint8_t tmp[4];
        size_t tl = 1;
        if (c == '\\') {
            if (j->p >= j->end) {
                return MED_JSON_ERR_SYNTAX;
            }
            const uint8_t e = *j->p++;
            switch (e) {
            case '"':
                tmp[0] = '"';
                break;
            case '\\':
                tmp[0] = '\\';
                break;
            case '/':
                tmp[0] = '/';
                break;
            case 'b':
                tmp[0] = '\b';
                break;
            case 'f':
                tmp[0] = '\f';
                break;
            case 'n':
                tmp[0] = '\n';
                break;
            case 'r':
                tmp[0] = '\r';
                break;
            case 't':
                tmp[0] = '\t';
                break;
            case 'u': {
                uint32_t u1 = 0;
                int rc = hex4(j, &u1);
                if (rc != MED_JSON_OK) {
                    return rc;
                }
                uint32_t cp = u1;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                    if ((size_t)(j->end - j->p) < 2u || j->p[0] != '\\' || j->p[1] != 'u') {
                        return MED_JSON_ERR_RANGE; // 孤立高代理项
                    }
                    j->p += 2;
                    uint32_t u2 = 0;
                    rc = hex4(j, &u2);
                    if (rc != MED_JSON_OK) {
                        return rc;
                    }
                    if (u2 < 0xDC00u || u2 > 0xDFFFu) {
                        return MED_JSON_ERR_RANGE;
                    }
                    cp = 0x10000u + ((u1 - 0xD800u) << 10) + (u2 - 0xDC00u);
                } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) {
                    return MED_JSON_ERR_RANGE; // 孤立低代理项
                }
                if (cp == 0u) {
                    return MED_JSON_ERR_RANGE; // MED 字符串禁止 NUL
                }
                if (cp < 0x80u) {
                    tmp[0] = (uint8_t)cp;
                    tl = 1;
                } else if (cp < 0x800u) {
                    tmp[0] = (uint8_t)(0xC0u | (cp >> 6));
                    tmp[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
                    tl = 2;
                } else if (cp < 0x10000u) {
                    tmp[0] = (uint8_t)(0xE0u | (cp >> 12));
                    tmp[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
                    tmp[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
                    tl = 3;
                } else {
                    tmp[0] = (uint8_t)(0xF0u | (cp >> 18));
                    tmp[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
                    tmp[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
                    tmp[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
                    tl = 4;
                }
                break;
            }
            default:
                return MED_JSON_ERR_SYNTAX;
            }
        } else {
            tmp[0] = c;
        }
        if (out != NULL) {
            if (n + tl >= cap) {
                return MED_JSON_ERR_SIZE;
            }
            memcpy(out + n, tmp, tl);
        }
        n += tl;
    }
    return MED_JSON_ERR_SYNTAX; // 未闭合
}

static bool at_delimiter(const med_json_t *j)
{
    if (j->p >= j->end) {
        return true;
    }
    const uint8_t c = *j->p;
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '}' || c == ']';
}

int med_json_i64(med_json_t *j, int64_t *out)
{
    if (j == NULL || out == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        return MED_JSON_ERR_SYNTAX;
    }
    if (*j->p != '-' && (*j->p < '0' || *j->p > '9')) {
        return MED_JSON_ERR_TYPE;
    }
    bool neg = false;
    if (*j->p == '-') {
        neg = true;
        j->p++;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') {
            return MED_JSON_ERR_SYNTAX;
        }
    }
    uint64_t mag = 0;
    if (*j->p == '0') {
        j->p++;
        if (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            return MED_JSON_ERR_SYNTAX; // 前导零
        }
    } else {
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            const uint32_t d = (uint32_t)(*j->p - '0');
            if (mag > (UINT64_MAX - d) / 10u) {
                return MED_JSON_ERR_RANGE;
            }
            mag = mag * 10u + d;
            j->p++;
        }
    }
    if (!at_delimiter(j)) {
        return MED_JSON_ERR_SYNTAX; // 拒 3.14 / 12x / 1e3
    }
    if (neg) {
        if (mag > (uint64_t)INT64_MAX + 1u) {
            return MED_JSON_ERR_RANGE;
        }
        *out = (mag == (uint64_t)INT64_MAX + 1u) ? INT64_MIN : -(int64_t)mag;
    } else {
        if (mag > (uint64_t)INT64_MAX) {
            return MED_JSON_ERR_RANGE;
        }
        *out = (int64_t)mag;
    }
    return MED_JSON_OK;
}

int med_json_u32(med_json_t *j, uint32_t *out)
{
    if (out == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    int64_t v = 0;
    const int rc = med_json_i64(j, &v);
    if (rc != MED_JSON_OK) {
        return rc;
    }
    if (v < 0 || v > (int64_t)UINT32_MAX) {
        return MED_JSON_ERR_RANGE;
    }
    *out = (uint32_t)v;
    return MED_JSON_OK;
}

int med_json_bool(med_json_t *j, bool *out)
{
    if (j == NULL || out == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        return MED_JSON_ERR_SYNTAX;
    }
    const size_t rem = (size_t)(j->end - j->p);
    if (*j->p == 't') {
        if (rem < 4u || memcmp(j->p, "true", 4) != 0) {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p += 4;
        if (!at_delimiter(j)) {
            return MED_JSON_ERR_SYNTAX;
        }
        *out = true;
        return MED_JSON_OK;
    }
    if (*j->p == 'f') {
        if (rem < 5u || memcmp(j->p, "false", 5) != 0) {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p += 5;
        if (!at_delimiter(j)) {
            return MED_JSON_ERR_SYNTAX;
        }
        *out = false;
        return MED_JSON_OK;
    }
    return MED_JSON_ERR_TYPE;
}

// 跳过任意合法 JSON 数字（未知字段容错；允许小数与指数）
static int skip_number(med_json_t *j)
{
    if (j->p < j->end && *j->p == '-') {
        j->p++;
    }
    if (j->p >= j->end || *j->p < '0' || *j->p > '9') {
        return MED_JSON_ERR_SYNTAX;
    }
    if (*j->p == '0') {
        j->p++;
    } else {
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            j->p++;
        }
    }
    if (j->p < j->end && *j->p == '.') {
        j->p++;
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') {
            return MED_JSON_ERR_SYNTAX;
        }
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            j->p++;
        }
    }
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        j->p++;
        if (j->p < j->end && (*j->p == '+' || *j->p == '-')) {
            j->p++;
        }
        if (j->p >= j->end || *j->p < '0' || *j->p > '9') {
            return MED_JSON_ERR_SYNTAX;
        }
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            j->p++;
        }
    }
    return at_delimiter(j) ? MED_JSON_OK : MED_JSON_ERR_SYNTAX;
}

static int skip_object(med_json_t *j, int depth);
static int skip_array(med_json_t *j, int depth);

int med_json_skip_value(med_json_t *j, int depth)
{
    if (j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    if (depth > MED_JSON_MAX_DEPTH) {
        return MED_JSON_ERR_RANGE;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        return MED_JSON_ERR_SYNTAX;
    }
    const uint8_t c = *j->p;
    if (c == '"') {
        return med_json_string(j, NULL, 0, NULL);
    }
    if (c == '{') {
        return skip_object(j, depth);
    }
    if (c == '[') {
        return skip_array(j, depth);
    }
    if (c == 't' || c == 'f' || c == 'n') {
        static const char *const lits[] = {"true", "false", "null"};
        const char *lit = (c == 't') ? lits[0] : (c == 'f') ? lits[1] : lits[2];
        const size_t ll = strlen(lit);
        if ((size_t)(j->end - j->p) < ll || memcmp(j->p, lit, ll) != 0) {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p += ll;
        return at_delimiter(j) ? MED_JSON_OK : MED_JSON_ERR_SYNTAX;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        return skip_number(j);
    }
    return MED_JSON_ERR_SYNTAX;
}

static int skip_object(med_json_t *j, int depth)
{
    j->p++; // '{'
    jskip_ws(j);
    if (j->p < j->end && *j->p == '}') {
        j->p++;
        return MED_JSON_OK;
    }
    for (;;) {
        jskip_ws(j);
        int rc = med_json_string(j, NULL, 0, NULL);
        if (rc != MED_JSON_OK) {
            return rc;
        }
        jskip_ws(j);
        if (j->p >= j->end || *j->p != ':') {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p++;
        rc = med_json_skip_value(j, depth + 1);
        if (rc != MED_JSON_OK) {
            return rc;
        }
        jskip_ws(j);
        if (j->p >= j->end) {
            return MED_JSON_ERR_SYNTAX;
        }
        if (*j->p == ',') {
            j->p++;
            jskip_ws(j);
            if (j->p < j->end && *j->p == '}') {
                return MED_JSON_ERR_SYNTAX; // 尾逗号
            }
            continue;
        }
        if (*j->p == '}') {
            j->p++;
            return MED_JSON_OK;
        }
        return MED_JSON_ERR_SYNTAX;
    }
}

static int skip_array(med_json_t *j, int depth)
{
    j->p++; // '['
    jskip_ws(j);
    if (j->p < j->end && *j->p == ']') {
        j->p++;
        return MED_JSON_OK;
    }
    for (;;) {
        int rc = med_json_skip_value(j, depth + 1);
        if (rc != MED_JSON_OK) {
            return rc;
        }
        jskip_ws(j);
        if (j->p >= j->end) {
            return MED_JSON_ERR_SYNTAX;
        }
        if (*j->p == ',') {
            j->p++;
            jskip_ws(j);
            if (j->p < j->end && *j->p == ']') {
                return MED_JSON_ERR_SYNTAX; // 尾逗号
            }
            continue;
        }
        if (*j->p == ']') {
            j->p++;
            return MED_JSON_OK;
        }
        return MED_JSON_ERR_SYNTAX;
    }
}

int med_json_obj_begin(med_json_t *j, med_json_iter_t *it)
{
    if (j == NULL || it == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end || *j->p != '{') {
        return MED_JSON_ERR_TYPE;
    }
    j->p++;
    it->j = j;
    it->state = 0;
    return MED_JSON_OK;
}

int med_json_obj_next(med_json_iter_t *it, char *key, size_t keycap)
{
    if (it == NULL || it->j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    med_json_t *j = it->j;
    if (it->state == 2) {
        return 0;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        return MED_JSON_ERR_SYNTAX;
    }
    if (*j->p == '}') {
        j->p++;
        it->state = 2;
        return 0;
    }
    if (it->state == 1) {
        if (*j->p != ',') {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p++;
        jskip_ws(j);
        if (j->p < j->end && *j->p == '}') {
            return MED_JSON_ERR_SYNTAX; // 尾逗号
        }
    }
    const int rc = med_json_string(j, key, keycap, NULL);
    if (rc != MED_JSON_OK) {
        return rc;
    }
    jskip_ws(j);
    if (j->p >= j->end || *j->p != ':') {
        return MED_JSON_ERR_SYNTAX;
    }
    j->p++;
    it->state = 1;
    return 1;
}

int med_json_arr_begin(med_json_t *j, med_json_iter_t *it)
{
    if (j == NULL || it == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    jskip_ws(j);
    if (j->p >= j->end || *j->p != '[') {
        return MED_JSON_ERR_TYPE;
    }
    j->p++;
    it->j = j;
    it->state = 0;
    return MED_JSON_OK;
}

int med_json_arr_next(med_json_iter_t *it)
{
    if (it == NULL || it->j == NULL) {
        return MED_JSON_ERR_SYNTAX;
    }
    med_json_t *j = it->j;
    if (it->state == 2) {
        return 0;
    }
    jskip_ws(j);
    if (j->p >= j->end) {
        return MED_JSON_ERR_SYNTAX;
    }
    if (*j->p == ']') {
        j->p++;
        it->state = 2;
        return 0;
    }
    if (it->state == 1) {
        if (*j->p != ',') {
            return MED_JSON_ERR_SYNTAX;
        }
        j->p++;
        jskip_ws(j);
        if (j->p < j->end && *j->p == ']') {
            return MED_JSON_ERR_SYNTAX; // 尾逗号
        }
    }
    it->state = 1;
    return 1;
}

// ---------- 写出器 ----------

static void jw_put(med_jw_t *w, const char *s, size_t n)
{
    if (w->buf != NULL && !w->overflow) {
        if (w->len + n <= w->cap) {
            memcpy(w->buf + w->len, s, n);
        } else {
            w->overflow = true;
        }
    }
    w->len += n;
}

void med_jw_init(med_jw_t *w, char *buf, size_t cap)
{
    if (w == NULL) {
        return;
    }
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->overflow = false;
}

void med_jw_putc(med_jw_t *w, char c)
{
    if (w == NULL) {
        return;
    }
    jw_put(w, &c, 1u);
}

void med_jw_raw(med_jw_t *w, const char *s)
{
    if (w == NULL || s == NULL) {
        return;
    }
    jw_put(w, s, strlen(s));
}

void med_jw_str(med_jw_t *w, const char *s, size_t len)
{
    if (w == NULL) {
        return;
    }
    med_jw_putc(w, '"');
    for (size_t i = 0; i < len; i++) {
        const unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"':
            jw_put(w, "\\\"", 2u);
            break;
        case '\\':
            jw_put(w, "\\\\", 2u);
            break;
        case '\b':
            jw_put(w, "\\b", 2u);
            break;
        case '\f':
            jw_put(w, "\\f", 2u);
            break;
        case '\n':
            jw_put(w, "\\n", 2u);
            break;
        case '\r':
            jw_put(w, "\\r", 2u);
            break;
        case '\t':
            jw_put(w, "\\t", 2u);
            break;
        default:
            if (c < 0x20u) {
                char tmp[8];
                snprintf(tmp, sizeof(tmp), "\\u%04x", (unsigned)c);
                jw_put(w, tmp, 6u);
            } else {
                med_jw_putc(w, (char)c);
            }
            break;
        }
    }
    med_jw_putc(w, '"');
}

void med_jw_cstr(med_jw_t *w, const char *s)
{
    if (w == NULL || s == NULL) {
        return;
    }
    med_jw_str(w, s, strlen(s));
}

void med_jw_u32(med_jw_t *w, uint32_t v)
{
    char tmp[12];
    const int n = snprintf(tmp, sizeof(tmp), "%lu", (unsigned long)v);
    if (n > 0) {
        jw_put(w, tmp, (size_t)n);
    }
}

void med_jw_i64(med_jw_t *w, int64_t v)
{
    char tmp[24];
    const int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v);
    if (n > 0) {
        jw_put(w, tmp, (size_t)n);
    }
}

void med_jw_bool(med_jw_t *w, bool v)
{
    med_jw_raw(w, v ? "true" : "false");
}

void med_jw_hex8(med_jw_t *w, uint32_t v)
{
    char tmp[11];
    snprintf(tmp, sizeof(tmp), "\"%08lx\"", (unsigned long)v);
    med_jw_raw(w, tmp);
}

void med_jw_id(med_jw_t *w, const uint8_t id[16])
{
    static const char hex[] = "0123456789abcdef";
    char tmp[34];
    tmp[0] = '"';
    for (int i = 0; i < 16; i++) {
        tmp[1 + i * 2] = hex[id[i] >> 4];
        tmp[2 + i * 2] = hex[id[i] & 0x0Fu];
    }
    tmp[33] = '"';
    jw_put(w, tmp, 34u);
}
