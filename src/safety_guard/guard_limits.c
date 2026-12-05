#include "guard_limits.h"
#include <string.h>

int ag1_has_parent_traversal(const char *path) {
    if (!path) {
        return 1;
    }
    const char *p = path;
    while (*p != '\0') {
        if (p[0] == '.' && p[1] == '.') {
            if ((p == path || p[-1] == '/') && (p[2] == '\0' || p[2] == '/')) {
                return 1;
            }
        }
        p++;
    }
    return 0;
}

int ag1_valid_bounded_str(const char *str, size_t max_len) {
    if (!str || max_len == 0U) {
        return 0;
    }
    size_t len = strnlen(str, max_len);
    if (len == 0U || len >= max_len) {
        return 0;
    }
    return 1;
}

int ag1_valid_u32_range(uint32_t val, uint32_t min_val, uint32_t max_val) {
    if (min_val > max_val) {
        return 0;
    }
    return (val >= min_val && val <= max_val) ? 1 : 0;
}
