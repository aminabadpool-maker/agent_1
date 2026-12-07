#ifndef SCULPT_HISTORY_STACK_H
#define SCULPT_HISTORY_STACK_H

#include <stddef.h>
#include "../toy_sculpt.h"

typedef struct {
    SculptTri *tris;
    size_t count;
} SculptSnapshot;

typedef struct {
    SculptSnapshot *entries;
    size_t depth;
    size_t max_depth;
    size_t used_bytes;
    size_t max_bytes;
} SculptHistoryStack;

int sc_hist_init(SculptHistoryStack *hist, size_t max_depth, size_t max_bytes);
void sc_hist_free(SculptHistoryStack *hist);
int sc_hist_push(SculptHistoryStack *hist, const SculptScene *scene);
int sc_hist_pop_undo(SculptHistoryStack *hist, SculptScene *scene);
size_t sc_hist_depth(const SculptHistoryStack *hist);
size_t sc_hist_bytes(const SculptHistoryStack *hist);

#endif /* SCULPT_HISTORY_STACK_H */
