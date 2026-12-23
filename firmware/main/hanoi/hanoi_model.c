#include "hanoi_model.h"

#include <string.h>

_Static_assert(sizeof(hanoi_model_t) < 300u, "hanoi model state must stay under 300 bytes");

bool hanoi_init(hanoi_model_t *h, uint8_t n)
{
    if (h == NULL || n < HANOI_MODEL_MIN_DISKS || n > HANOI_MODEL_MAX_DISKS) {
        return false;
    }
    memset(h, 0, sizeof(*h));
    h->n = n;
    h->peg_h[0] = n;
    for (uint8_t i = 0; i < n; i++) {
        h->pegs[0][i] = (uint8_t)(n - i);
    }
    return true;
}

void hanoi_reset(hanoi_model_t *h)
{
    if (h == NULL) {
        return;
    }
    uint8_t n = h->n;
    if (n < HANOI_MODEL_MIN_DISKS || n > HANOI_MODEL_MAX_DISKS) {
        n = 4u;
    }
    (void)hanoi_init(h, n);
}

uint32_t hanoi_min_moves(uint8_t n)
{
    if (n >= 32u) {
        return UINT32_MAX;
    }
    return (1u << n) - 1u;
}

bool hanoi_is_won(const hanoi_model_t *h)
{
    return h != NULL && h->n > 0u && h->peg_h[2] == h->n;
}

bool hanoi_can_change_level(const hanoi_model_t *h)
{
    return h != NULL && (h->moves == 0u || hanoi_is_won(h));
}

hanoi_move_result_t hanoi_try_move(hanoi_model_t *h, uint8_t from, uint8_t to)
{
    if (h == NULL || from >= HANOI_PEGS || to >= HANOI_PEGS) {
        return HANOI_MOVE_OOB;
    }
    if (from == to) {
        return HANOI_MOVE_SAME;
    }
    const uint8_t sh = h->peg_h[from];
    const uint8_t th = h->peg_h[to];
    if (sh == 0u) {
        return HANOI_MOVE_EMPTY;
    }
    const uint8_t d = h->pegs[from][sh - 1u];
    if (th > 0u && h->pegs[to][th - 1u] <= d) {
        return HANOI_MOVE_ORDER;
    }

    h->pegs[from][sh - 1u] = 0u;
    h->pegs[to][th] = d;
    h->peg_h[from] = (uint8_t)(sh - 1u);
    h->peg_h[to] = (uint8_t)(th + 1u);

    h->history[h->hist_head] = (uint8_t)(from * HANOI_PEGS + to);
    h->hist_head = (uint8_t)((h->hist_head + 1u) % HANOI_HISTORY_CAP);
    if (h->hist_count < HANOI_HISTORY_CAP) {
        h->hist_count++;
    }
    h->moves++;
    return HANOI_MOVE_OK;
}

bool hanoi_undo(hanoi_model_t *h)
{
    if (h == NULL || h->hist_count == 0u) {
        return false;
    }
    const uint8_t prev = (uint8_t)((h->hist_head + HANOI_HISTORY_CAP - 1u) % HANOI_HISTORY_CAP);
    const uint8_t code = h->history[prev];
    const uint8_t f = (uint8_t)(code / HANOI_PEGS);
    const uint8_t t = (uint8_t)(code % HANOI_PEGS);
    if (f >= HANOI_PEGS || t >= HANOI_PEGS || f == t ||
        h->peg_h[t] == 0u || h->peg_h[f] >= h->n) {
        return false;
    }

    const uint8_t th = h->peg_h[t];
    const uint8_t fh = h->peg_h[f];
    const uint8_t d = h->pegs[t][th - 1u];
    h->pegs[t][th - 1u] = 0u;
    h->pegs[f][fh] = d;
    h->peg_h[t] = (uint8_t)(th - 1u);
    h->peg_h[f] = (uint8_t)(fh + 1u);

    h->history[prev] = 0u;
    h->hist_head = prev;
    h->hist_count = (uint8_t)(h->hist_count - 1u);
    if (h->moves > 0u) {
        h->moves--;
    }
    return true;
}
