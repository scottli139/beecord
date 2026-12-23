// 汉诺塔纯模型宿主单测：规则分支、128 步环形撤销、最少步数与 n=1..6 全空间状态图穷举。
#include <string.h>

#include "../main/hanoi/hanoi_model.h"
#include "test.h"

static bool board_same(const hanoi_model_t *a, const hanoi_model_t *b)
{
    return a->n == b->n && a->moves == b->moves &&
           memcmp(a->peg_h, b->peg_h, sizeof(a->peg_h)) == 0 &&
           memcmp(a->pegs, b->pegs, sizeof(a->pegs)) == 0;
}

static bool valid_board(const hanoi_model_t *h, uint8_t expected_n)
{
    if (h->n != expected_n || h->peg_h[0] + h->peg_h[1] + h->peg_h[2] != expected_n) {
        return false;
    }
    bool seen[HANOI_MAX_DISKS + 1] = { false };
    for (uint8_t p = 0; p < HANOI_PEGS; p++) {
        for (uint8_t i = 0; i < h->peg_h[p]; i++) {
            const uint8_t d = h->pegs[p][i];
            if (d < 1u || d > expected_n || seen[d]) {
                return false;
            }
            seen[d] = true;
            if (i > 0u && h->pegs[p][i - 1u] <= d) {
                return false; // 底盘必须大于顶盘
            }
        }
    }
    return true;
}

static void test_init_and_move_rules(void)
{
    hanoi_model_t h;
    CHECK(!hanoi_init(NULL, 4u));
    CHECK(!hanoi_init(&h, 0u));
    CHECK(!hanoi_init(&h, 7u));
    for (uint8_t n = 3u; n <= 6u; n++) {
        CHECK(hanoi_init(&h, n));
        CHECK_EQ_INT(h.peg_h[0], n);
        CHECK_EQ_INT(h.peg_h[1], 0);
        CHECK_EQ_INT(h.peg_h[2], 0);
        CHECK_EQ_INT(h.moves, 0);
        CHECK(!hanoi_is_won(&h));
        CHECK(hanoi_can_change_level(&h));
        CHECK(valid_board(&h, n));
    }
    CHECK_EQ_INT(hanoi_min_moves(3u), 7u);
    CHECK_EQ_INT(hanoi_min_moves(4u), 15u);
    CHECK_EQ_INT(hanoi_min_moves(5u), 31u);
    CHECK_EQ_INT(hanoi_min_moves(6u), 63u);

    CHECK(hanoi_init(&h, 4u));
    hanoi_model_t orig = h;
    CHECK_EQ_INT(hanoi_try_move(&h, 0u, 0u), HANOI_MOVE_SAME);
    CHECK(memcmp(&h, &orig, sizeof(h)) == 0);
    CHECK_EQ_INT(hanoi_try_move(&h, 0u, 3u), HANOI_MOVE_OOB);
    CHECK_EQ_INT(hanoi_try_move(&h, 3u, 0u), HANOI_MOVE_OOB);
    CHECK(memcmp(&h, &orig, sizeof(h)) == 0);
    CHECK_EQ_INT(hanoi_try_move(&h, 1u, 0u), HANOI_MOVE_EMPTY);
    CHECK(memcmp(&h, &orig, sizeof(h)) == 0);

    // 合法 A→B，然后尝试 A 顶盘 4 压 B 顶盘 1（大盘压小盘拦截）
    CHECK_EQ_INT(hanoi_try_move(&h, 0u, 2u), HANOI_MOVE_OK); // disk1 A->C
    CHECK_EQ_INT(h.moves, 1);
    hanoi_model_t before_invalid = h;
    CHECK_EQ_INT(hanoi_try_move(&h, 0u, 2u), HANOI_MOVE_ORDER); // disk2 不能压 disk1
    CHECK(memcmp(&h, &before_invalid, sizeof(h)) == 0);
    CHECK_EQ_INT(hanoi_try_move(&h, 0u, 1u), HANOI_MOVE_OK); // disk2 -> B 空柱合法
    CHECK_EQ_INT(h.moves, 2);
    CHECK(!hanoi_can_change_level(&h));
    CHECK(valid_board(&h, 4u));

    // 连续撤销回到初始，模型字节完全恢复
    CHECK(hanoi_undo(&h));
    CHECK(hanoi_undo(&h));
    CHECK(memcmp(&h, &orig, sizeof(h)) == 0);
    CHECK(!hanoi_undo(&h));
    CHECK(memcmp(&h, &orig, sizeof(h)) == 0);
}

static void canonical_moves(uint8_t n, uint8_t f, uint8_t t, uint8_t a, uint8_t *seq, uint32_t *len)
{
    if (n == 0u) {
        return;
    }
    canonical_moves((uint8_t)(n - 1u), f, a, t, seq, len);
    seq[(*len) * 2u] = f;
    seq[(*len) * 2u + 1u] = t;
    (*len)++;
    canonical_moves((uint8_t)(n - 1u), a, t, f, seq, len);
}

static void test_win_undo_and_nonoptimal(void)
{
    hanoi_model_t h;
    CHECK(hanoi_init(&h, 3u));
    uint8_t seq[126];
    uint32_t len = 0;
    canonical_moves(3u, 0u, 2u, 1u, seq, &len);
    CHECK_EQ_INT(len, 7u);
    for (uint32_t i = 0; i < len; i++) {
        CHECK_EQ_INT(hanoi_try_move(&h, seq[i * 2u], seq[i * 2u + 1u]), HANOI_MOVE_OK);
        CHECK(valid_board(&h, 3u));
    }
    CHECK(hanoi_is_won(&h));
    CHECK(hanoi_can_change_level(&h));
    CHECK_EQ_INT(h.moves, 7u);

    // 通关后撤销一步回未通关，再移回 C 重新通关
    CHECK(hanoi_undo(&h));
    CHECK(!hanoi_is_won(&h));
    CHECK_EQ_INT(h.moves, 6u);
    CHECK(!hanoi_can_change_level(&h));
    CHECK_EQ_INT(hanoi_try_move(&h, seq[(len - 1u) * 2u], seq[(len - 1u) * 2u + 1u]), HANOI_MOVE_OK);
    CHECK(hanoi_is_won(&h));

    // 4 层非最短 17 步通关（前 8 步 + 真实 B→A→B 往返 + canonical 8..13 + 最后一手 B→C）
    hanoi_model_t h4;
    CHECK(hanoi_init(&h4, 4u));
    uint8_t seq4[60];
    uint32_t len4 = 0;
    canonical_moves(4u, 0u, 2u, 1u, seq4, &len4);
    for (uint32_t i = 0; i < 8u; i++) {
        CHECK_EQ_INT(hanoi_try_move(&h4, seq4[i * 2u], seq4[i * 2u + 1u]), HANOI_MOVE_OK);
    }
    CHECK_EQ_INT(hanoi_try_move(&h4, 1u, 0u), HANOI_MOVE_OK);
    CHECK_EQ_INT(hanoi_try_move(&h4, 0u, 1u), HANOI_MOVE_OK);
    for (uint32_t i = 8u; i < 14u; i++) {
        CHECK_EQ_INT(hanoi_try_move(&h4, seq4[i * 2u], seq4[i * 2u + 1u]), HANOI_MOVE_OK);
    }
    CHECK_EQ_INT(h4.moves, 16u);
    CHECK(!hanoi_is_won(&h4));
    CHECK_EQ_INT(hanoi_try_move(&h4, 1u, 2u), HANOI_MOVE_OK);
    CHECK(hanoi_is_won(&h4));
    CHECK_EQ_INT(h4.moves, 17u);
    CHECK(h4.moves > hanoi_min_moves(h4.n));
    CHECK(hanoi_can_change_level(&h4));

    hanoi_reset(&h4);
    CHECK_EQ_INT(h4.moves, 0u);
    CHECK_EQ_INT(h4.n, 4u);
    CHECK(h4.hist_count == 0u);
}

static hanoi_model_t s_snaps[251];

static void test_ring_128_undo_cap(void)
{
    for (uint32_t seed = 1u; seed <= 20u; seed++) {
        uint32_t state = seed * 2654435761u + 12345u;
        hanoi_model_t h;
        CHECK(hanoi_init(&h, 6u));
        for (uint32_t i = 0; i < 250u; i++) {
            s_snaps[i] = h;
            uint8_t pairs[6][2];
            uint8_t nopt = 0;
            for (uint8_t f = 0; f < 3u; f++) {
                for (uint8_t t = 0; t < 3u; t++) {
                    if (f == t) continue;
                    hanoi_model_t probe = h;
                    if (hanoi_try_move(&probe, f, t) == HANOI_MOVE_OK) {
                        pairs[nopt][0] = f;
                        pairs[nopt][1] = t;
                        nopt++;
                    }
                }
            }
            CHECK(nopt > 0u);
            state = state * 1664525u + 1013904223u;
            const uint8_t pick = (uint8_t)((state >> 16) % nopt);
            CHECK_EQ_INT(hanoi_try_move(&h, pairs[pick][0], pairs[pick][1]), HANOI_MOVE_OK);
            CHECK(valid_board(&h, 6u));
        }
        CHECK_EQ_INT(h.moves, 250u);
        CHECK_EQ_INT(h.hist_count, HANOI_HISTORY_CAP);

        for (uint32_t k = 0; k < 128u; k++) {
            CHECK(hanoi_undo(&h));
            CHECK_EQ_INT(h.moves, 249u - k);
            CHECK(board_same(&h, &s_snaps[249u - k]));
            CHECK(valid_board(&h, 6u));
        }
        CHECK_EQ_INT(h.hist_count, 0u);
        CHECK_EQ_INT(h.moves, 122u);
        hanoi_model_t stopped = h;
        CHECK(!hanoi_undo(&h));
        CHECK(memcmp(&h, &stopped, sizeof(h)) == 0);

        // 撤销完全部有效历史后继续走新分支，环形指针仍正常覆盖与弹出
        for (uint32_t i = 0; i < 200u; i++) {
            for (uint8_t f = 0, done = 0u; f < 3u && !done; f++) {
                for (uint8_t t = 0; t < 3u; t++) {
                    if (f == t) continue;
                    if (hanoi_try_move(&h, f, t) == HANOI_MOVE_OK) { done = 1u; break; }
                }
            }
            CHECK(h.hist_count <= HANOI_HISTORY_CAP);
            CHECK(valid_board(&h, 6u));
        }
    }
}

// 将模型状态编码为 base-3 整数（每个盘所在柱号作为一位），该编码唯一确定合法棋盘形状。
static uint16_t encode_assignment(const hanoi_model_t *h)
{
    static const uint16_t pow3[6] = { 1u, 3u, 9u, 27u, 81u, 243u };
    uint8_t peg_of[HANOI_MAX_DISKS + 1] = { 0 };
    for (uint8_t p = 0; p < HANOI_PEGS; p++) {
        for (uint8_t i = 0; i < h->peg_h[p]; i++) {
            const uint8_t d = h->pegs[p][i];
            if (d >= 1u && d <= 6u) peg_of[d] = p;
        }
    }
    uint16_t key = 0;
    for (uint8_t d = 1u; d <= h->n; d++) {
        key = (uint16_t)(key + peg_of[d] * pow3[d - 1u]);
    }
    return key;
}

static void decode_assignment(uint16_t key, uint8_t n, hanoi_model_t *out)
{
    uint8_t peg_of[HANOI_MAX_DISKS + 1] = { 0 };
    uint16_t k = key;
    for (uint8_t d = 1u; d <= n; d++) {
        peg_of[d] = (uint8_t)(k % 3u);
        k = (uint16_t)(k / 3u);
    }
    memset(out, 0, sizeof(*out));
    out->n = n;
    // 按 size 从大到小放即为底→顶
    for (uint8_t size = n; size >= 1u; size--) {
        const uint8_t p = peg_of[size];
        out->pegs[p][out->peg_h[p]++] = size;
    }
}

static hanoi_model_t s_queue[729];
static uint8_t s_visited[729];

static uint32_t bfs_count_states(uint8_t n)
{
    uint16_t total_space = 1u;
    for (uint8_t i = 0; i < n; i++) total_space = (uint16_t)(total_space * 3u);
    memset(s_visited, 0, sizeof(s_visited));
    uint16_t head = 0, tail = 0;
    CHECK(hanoi_init(&s_queue[0], n));
    s_visited[0] = 1u;
    tail = 1u;

    while (head < tail) {
        const hanoi_model_t cur = s_queue[head++];
        for (uint8_t f = 0; f < 3u; f++) {
            for (uint8_t t = 0; t < 3u; t++) {
                if (f == t) continue;
                hanoi_model_t next = cur;
                if (hanoi_try_move(&next, f, t) != HANOI_MOVE_OK) {
                    continue;
                }
                CHECK(valid_board(&next, n));
                // 单步可逆性：刚移到 t 顶的盘可立即合法移回 f 顶并复原棋盘
                hanoi_model_t back = next;
                CHECK_EQ_INT(hanoi_try_move(&back, t, f), HANOI_MOVE_OK);
                CHECK(back.moves == cur.moves + 2u &&
                      memcmp(back.pegs, cur.pegs, sizeof(cur.pegs)) == 0 &&
                      memcmp(back.peg_h, cur.peg_h, sizeof(cur.peg_h)) == 0);
                const uint16_t key = encode_assignment(&next);
                CHECK(key < total_space);
                if (!s_visited[key]) {
                    s_visited[key] = 1u;
                    CHECK(tail < total_space);
                    s_queue[tail++] = next;
                }
            }
        }
    }
    uint32_t cnt = 0;
    for (uint16_t i = 0; i < total_space; i++) cnt += s_visited[i];
    return cnt;
}

static void test_full_state_graph_bfs(void)
{
    static const uint32_t expected[7] = { 0u, 3u, 9u, 27u, 81u, 243u, 729u };
    uint32_t sum = 0;
    for (uint8_t n = 1u; n <= 6u; n++) {
        const uint32_t c = bfs_count_states(n);
        CHECK_EQ_INT(c, expected[n]);
        sum += c;
    }
    CHECK_EQ_INT(sum, 1092u);
}

static void test_decode_canonical_matches_key(void)
{
    for (uint8_t n = 1u; n <= 6u; n++) {
        uint16_t total = 1u;
        for (uint8_t i = 0; i < n; i++) total = (uint16_t)(total * 3u);
        for (uint16_t key = 0; key < total; key++) {
            hanoi_model_t h;
            decode_assignment(key, n, &h);
            CHECK(valid_board(&h, n));
            CHECK_EQ_INT(encode_assignment(&h), key);
        }
    }
}

int main(void)
{
    RUN_TEST(test_init_and_move_rules);
    RUN_TEST(test_win_undo_and_nonoptimal);
    RUN_TEST(test_ring_128_undo_cap);
    RUN_TEST(test_decode_canonical_matches_key);
    RUN_TEST(test_full_state_graph_bfs);
    CHECK(sizeof(hanoi_model_t) < 300u);
    return test_report();
}
