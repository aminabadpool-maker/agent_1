#include "sculpt_history_stack.h"
#include <stdlib.h>
#include <string.h>

static void sc_hist_drop_oldest(SculptHistoryStack *hist) {
    if (!hist || hist->depth == 0) return;
    size_t bytes = hist->entries[0].count * sizeof(SculptTri);
    free(hist->entries[0].tris);
    if (hist->used_bytes >= bytes) {
        hist->used_bytes -= bytes;
    } else {
        hist->used_bytes = 0;
    }
    for (size_t i = 1; i < hist->depth; ++i) {
        hist->entries[i - 1] = hist->entries[i];
    }
    hist->depth--;
}

int sc_hist_init(SculptHistoryStack *hist, size_t max_depth, size_t max_bytes) {
    if (!hist || max_depth == 0 || max_bytes == 0) return -1;
    if (max_depth > ((size_t)-1) / sizeof(SculptSnapshot)) return -1;
    memset(hist, 0, sizeof(*hist));
    hist->entries = (SculptSnapshot *)calloc(max_depth, sizeof(SculptSnapshot));
    if (!hist->entries) return -1;
    hist->max_depth = max_depth;
    hist->max_bytes = max_bytes;
    return 0;
}

void sc_hist_free(SculptHistoryStack *hist) {
    if (!hist) return;
    if (hist->entries) {
        for (size_t i = 0; i < hist->depth; ++i) {
            free(hist->entries[i].tris);
        }
        free(hist->entries);
    }
    memset(hist, 0, sizeof(*hist));
}

int sc_hist_push(SculptHistoryStack *hist, const SculptScene *scene) {
    if (!hist || !hist->entries || !scene) return -1;
    if (scene->count > 0 && !scene->tris) return -1;
    if (scene->count > ((size_t)-1) / sizeof(SculptTri)) return -1;

    size_t snap_bytes = scene->count * sizeof(SculptTri);
    if (snap_bytes > hist->max_bytes) return -1;

    while (hist->depth >= hist->max_depth || (hist->used_bytes + snap_bytes > hist->max_bytes)) {
        if (hist->depth == 0) return -1;
        sc_hist_drop_oldest(hist);
    }

    SculptTri *copy = NULL;
    if (scene->count > 0) {
        copy = (SculptTri *)malloc(snap_bytes);
        if (!copy) return -1;
        memcpy(copy, scene->tris, snap_bytes);
    }

    hist->entries[hist->depth].tris = copy;
    hist->entries[hist->depth].count = scene->count;
    hist->depth++;
    hist->used_bytes += snap_bytes;
    return 0;
}

int sc_hist_pop_undo(SculptHistoryStack *hist, SculptScene *scene) {
    if (!hist || !hist->entries || !scene || hist->depth == 0) return -1;

    SculptSnapshot top = hist->entries[hist->depth - 1];
    if (top.count > ((size_t)-1) / sizeof(SculptTri)) return -1;

    if (top.count > scene->capacity) {
        size_t next_cap = (scene->capacity > 0) ? scene->capacity : 64;
        while (next_cap < top.count) {
            if (next_cap > ((size_t)-1) / 2) {
                next_cap = top.count;
                break;
            }
            next_cap *= 2;
        }
        SculptTri *grown = (SculptTri *)realloc(scene->tris, next_cap * sizeof(SculptTri));
        if (!grown) return -1;
        scene->tris = grown;
        scene->capacity = next_cap;
    }

    if (top.count > 0 && top.tris && scene->tris) {
        memcpy(scene->tris, top.tris, top.count * sizeof(SculptTri));
    }
    scene->count = top.count;

    size_t bytes = top.count * sizeof(SculptTri);
    free(top.tris);
    if (hist->used_bytes >= bytes) hist->used_bytes -= bytes;
    else hist->used_bytes = 0;
    hist->depth--;
    return 0;
}

size_t sc_hist_depth(const SculptHistoryStack *hist) {
    return hist ? hist->depth : 0;
}

size_t sc_hist_bytes(const SculptHistoryStack *hist) {
    return hist ? hist->used_bytes : 0;
}
