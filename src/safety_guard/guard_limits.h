#ifndef AGENT1_GUARD_LIMITS_H
#define AGENT1_GUARD_LIMITS_H

#include <stddef.h>
#include <stdint.h>

#define AGENT1_MAX_PATH_LEN 4096U
#define AGENT1_MAX_DIM      65536U

int ag1_has_parent_traversal(const char *path);
int ag1_valid_bounded_str(const char *str, size_t max_len);
int ag1_valid_u32_range(uint32_t val, uint32_t min_val, uint32_t max_val);

#endif
