#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * موتور جستجو و فیلتر سریع C11 برای agent_1:
 * پشتیبانی از --search ، --todo ، --done ، --priority و --count
 * با نرمال‌سازی حروف فارسی/عربی و حروف بزرگ/کوچک لاتین.
 */

static int ensure_cap(char **buf, size_t *cap, size_t needed) {
    if (needed <= *cap) return 1;
    size_t next_cap = (*cap > 0) ? *cap : 256;
    while (next_cap < needed) {
        next_cap = next_cap + (next_cap >> 1) + 64;
    }
    char *tmp = realloc(*buf, next_cap);
    if (!tmp) return 0;
    *buf = tmp;
    *cap = next_cap;
    return 1;
}

static char *read_all(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz < 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return buf;
}

/* نرمال‌سازی متن با بافر قابل استفاده مجدد برای جلوگیری از تخصیص مکرر در حلقه */
static int normalize_into_buf(const char *s, size_t len, char **out_buf, size_t *out_cap) {
    size_t needed = len * 2 + 4;
    if (!ensure_cap(out_buf, out_cap, needed)) return 0;
    char *out = *out_buf;
    size_t o = 0;

    for (size_t i = 0; i < len; ) {
        unsigned char c0 = (unsigned char)s[i];

        if (c0 >= 'A' && c0 <= 'Z') {
            out[o++] = (char)tolower((int)c0);
            i++;
            continue;
        }

        /* ي عربی (0xD9 0x8A) -> ی فارسی (0xDB 0x8C) */
        if (c0 == 0xD9 && i + 1 < len && (unsigned char)s[i + 1] == 0x8A) {
            out[o++] = (char)0xDB;
            out[o++] = (char)0x8C;
            i += 2;
            continue;
        }
        /* ئ (0xD8 0xA6) -> ی فارسی (0xDB 0x8C) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA6) {
            out[o++] = (char)0xDB;
            out[o++] = (char)0x8C;
            i += 2;
            continue;
        }
        /* ك عربی (0xD9 0x83) -> ک فارسی (0xDA 0xA9) */
        if (c0 == 0xD9 && i + 1 < len && (unsigned char)s[i + 1] == 0x83) {
            out[o++] = (char)0xDA;
            out[o++] = (char)0xA9;
            i += 2;
            continue;
        }
        /* ؤ (0xD8 0xA4) -> و (0xD9 0x88) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA4) {
            out[o++] = (char)0xD9;
            out[o++] = (char)0x88;
            i += 2;
            continue;
        }
        /* أ (0xD8 0xA3)، إ (0xD8 0xA5)، آ (0xD8 0xA2) -> ا (0xD8 0xA7) */
        if (c0 == 0xD8 && i + 1 < len) {
            unsigned char c1 = (unsigned char)s[i + 1];
            if (c1 == 0xA3 || c1 == 0xA5 || c1 == 0xA2) {
                out[o++] = (char)0xD8;
                out[o++] = (char)0xA7;
                i += 2;
                continue;
            }
        }
        /* ة عربی (0xD8 0xA9) -> ه (0xD9 0x87) */
        if (c0 == 0xD8 && i + 1 < len && (unsigned char)s[i + 1] == 0xA9) {
            out[o++] = (char)0xD9;
            out[o++] = (char)0x87;
            i += 2;
            continue;
        }

        out[o++] = (char)c0;
        i++;
    }
    out[o] = '\0';
    return 1;
}

static char *normalize_new(const char *s) {
    size_t cap = 0;
    char *buf = NULL;
    if (!normalize_into_buf(s, strlen(s), &buf, &cap)) {
        free(buf);
        return NULL;
    }
    return buf;
}

/* استخراج مقدار رشته‌ای یک کلید ساده داخل محدوده [start, end) در بافر پویا */
static int extract_str_field_dyn(const char *buf, size_t start, size_t end,
                                  const char *key, char **dst, size_t *dst_cap,
                                  size_t *out_len) {
    if (*dst && *dst_cap > 0) (*dst)[0] = '\0';
    if (out_len) *out_len = 0;

    size_t klen = strlen(key);
    for (size_t i = start; i + klen + 2 < end; i++) {
        if (buf[i] == '"' && strncmp(buf + i + 1, key, klen) == 0 && buf[i + 1 + klen] == '"') {
            size_t p = i + 2 + klen;
            while (p < end && isspace((unsigned char)buf[p])) p++;
            if (p < end && buf[p] == ':') {
                p++;
                while (p < end && isspace((unsigned char)buf[p])) p++;
                if (p < end && buf[p] == '"') {
                    p++;
                    size_t o = 0;
                    if (!ensure_cap(dst, dst_cap, 64)) return 0;
                    while (p < end && buf[p] != '"') {
                        if (!ensure_cap(dst, dst_cap, o + 2)) return 0;
                        if (buf[p] == '\\' && p + 1 < end) {
                            p++;
                            if (buf[p] == 'n') (*dst)[o++] = '\n';
                            else if (buf[p] == 'r') (*dst)[o++] = '\r';
                            else if (buf[p] == 't') (*dst)[o++] = '\t';
                            else (*dst)[o++] = buf[p];
                        } else {
                            (*dst)[o++] = buf[p];
                        }
                        p++;
                    }
                    (*dst)[o] = '\0';
                    if (out_len) *out_len = o;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void extract_str_field_fixed(const char *buf, size_t start, size_t end,
                                    const char *key, char *dst, size_t dst_sz) {
    dst[0] = '\0';
    size_t klen = strlen(key);
    for (size_t i = start; i + klen + 2 < end; i++) {
        if (buf[i] == '"' && strncmp(buf + i + 1, key, klen) == 0 && buf[i + 1 + klen] == '"') {
            size_t p = i + 2 + klen;
            while (p < end && isspace((unsigned char)buf[p])) p++;
            if (p < end && buf[p] == ':') {
                p++;
                while (p < end && isspace((unsigned char)buf[p])) p++;
                if (p < end && buf[p] == '"') {
                    p++;
                    size_t o = 0;
                    while (p < end && buf[p] != '"' && o + 1 < dst_sz) {
                        if (buf[p] == '\\' && p + 1 < end) {
                            p++;
                            if (buf[p] == 'n') dst[o++] = '\n';
                            else if (buf[p] == 't') dst[o++] = '\t';
                            else dst[o++] = buf[p];
                        } else {
                            dst[o++] = buf[p];
                        }
                        p++;
                    }
                    dst[o] = '\0';
                    return;
                }
            }
        }
    }
}

static int extract_bool_field(const char *buf, size_t start, size_t end, const char *key, int *out_val) {
    size_t klen = strlen(key);
    for (size_t i = start; i + klen + 2 < end; i++) {
        if (buf[i] == '"' && strncmp(buf + i + 1, key, klen) == 0 && buf[i + 1 + klen] == '"') {
            size_t p = i + 2 + klen;
            while (p < end && isspace((unsigned char)buf[p])) p++;
            if (p < end && buf[p] == ':') {
                p++;
                while (p < end && isspace((unsigned char)buf[p])) p++;
                if (strncmp(buf + p, "true", 4) == 0) {
                    *out_val = 1;
                    return 1;
                }
                if (strncmp(buf + p, "false", 5) == 0) {
                    *out_val = 0;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int extract_int_field(const char *buf, size_t start, size_t end, const char *key, long *out_val) {
    size_t klen = strlen(key);
    for (size_t i = start; i + klen + 2 < end; i++) {
        if (buf[i] == '"' && strncmp(buf + i + 1, key, klen) == 0 && buf[i + 1 + klen] == '"') {
            size_t p = i + 2 + klen;
            while (p < end && isspace((unsigned char)buf[p])) p++;
            if (p < end && buf[p] == ':') {
                p++;
                while (p < end && isspace((unsigned char)buf[p])) p++;
                char *endp = NULL;
                long v = strtol(buf + p, &endp, 10);
                if (endp != buf + p) {
                    *out_val = v;
                    return 1;
                }
            }
        }
    }
    return 0;
}

#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>

static int agent1_stat_signature(const char *file_path, uint64_t *out_size, int64_t *out_mtime) {
    struct stat st;
    if (!file_path || !out_size || !out_mtime) return 0;
    if (stat(file_path, &st) != 0) return 0;
    *out_size = (uint64_t)st.st_size;
#if defined(__APPLE__)
    *out_mtime = (int64_t)st.st_mtimespec.tv_sec;
#else
    *out_mtime = (int64_t)st.st_mtim.tv_sec;
#endif
    return 1;
}

static bool agent1_idx_is_fresh(const char *json_path, const char *idx_path) {
    uint64_t j_size = 0, i_size = 0;
    int64_t j_mtime = 0, i_mtime = 0;
    if (!agent1_stat_signature(json_path, &j_size, &j_mtime)) return false;
    if (!agent1_stat_signature(idx_path,  &i_size, &i_mtime)) return false;

    FILE *fp = fopen(idx_path, "rb");
    if (!fp) return false;

    char hdr[256];
    size_t n = fread(hdr, 1, sizeof(hdr) - 1, fp);
    fclose(fp);
    hdr[n] = '\0';

    unsigned long long meta_size = 0;
    long long meta_mtime = 0;
    const char *p_sz = strstr(hdr, "size=");
    const char *p_mt = strstr(hdr, "mtime=");
    if (p_sz && p_mt) {
        if (sscanf(p_sz, "size=%llu", &meta_size) == 1 &&
            sscanf(p_mt, "mtime=%lld", &meta_mtime) == 1) {
            if (meta_size != (unsigned long long)j_size || meta_mtime != (long long)j_mtime) {
                return false;
            }
        }
    }

    if (i_mtime < j_mtime) return false;
    (void)i_size;
    return true;
}

static void agent1_check_sidecar_idx(const char *json_path) {
    struct stat st_idx;
    char idx_path[4096];
    int n = snprintf(idx_path, sizeof(idx_path), "%s.idx", json_path);
    if (n <= 0 || (size_t)n >= sizeof(idx_path)) return;
    if (stat(idx_path, &st_idx) != 0) return;
    if (!agent1_idx_is_fresh(json_path, idx_path)) {
        fprintf(stderr, "WARN: STALE_IDX_Q2 ignored sidecar index (%s); direct JSON scan active\n", idx_path);
    }
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <tasks.json> [--search q] [--todo|--done] [--priority p] [--count]\n", argv[0]);
        return 2;
    }

    const char *path = argv[1];
    agent1_check_sidecar_idx(path);
    const char *search_q = NULL;
    const char *prio_q = NULL;
    int filter_todo = 0;
    int filter_done = 0;
    int count_only = 0;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--search") == 0 && i + 1 < argc) {
            search_q = argv[++i];
        } else if (strcmp(argv[i], "--priority") == 0 && i + 1 < argc) {
            prio_q = argv[++i];
        } else if (strcmp(argv[i], "--todo") == 0) {
            filter_todo = 1;
        } else if (strcmp(argv[i], "--done") == 0) {
            filter_done = 1;
        } else if (strcmp(argv[i], "--count") == 0) {
            count_only = 1;
        }
    }

    size_t len = 0;
    char *buf = read_all(path, &len);
    if (!buf) {
        fprintf(stderr, "خطا در خواندن فایل تسک‌ها.\n");
        return 1;
    }

    size_t i_trim = 0;
    while (i_trim < len && (buf[i_trim] == ' ' || buf[i_trim] == '\n' || buf[i_trim] == '\r' || buf[i_trim] == '\t')) {
        i_trim++;
    }
    if (i_trim == len || (buf[i_trim] != '[' && buf[i_trim] != '{')) {
        fprintf(stderr, "خطا: ساختار فایل JSON نامعتبر یا خالی است.\n");
        free(buf);
        return 1;
    }

    char *norm_q = search_q ? normalize_new(search_q) : NULL;
    size_t matches = 0;

    size_t title_cap = 1024;
    char *title = malloc(title_cap);
    size_t norm_t_cap = 2048;
    char *norm_t = (norm_q && norm_q[0] != '\0') ? malloc(norm_t_cap) : NULL;

    if (!title || ((norm_q && norm_q[0] != '\0') && !norm_t)) {
        free(title);
        free(norm_t);
        free(norm_q);
        free(buf);
        return 1;
    }
    title[0] = '\0';

    int in_str = 0;
    int depth = 0;
    int task_depth = -1;
    size_t obj_start = 0;

    for (size_t i = 0; i < len; i++) {
        char c = buf[i];
        if (in_str) {
            if (c == '\\' && i + 1 < len) i++;
            else if (c == '"') in_str = 0;
            continue;
        }
        if (c == '"') {
            in_str = 1;
        } else if (c == '{') {
            if (task_depth == -1) {
                task_depth = (depth == 0) ? 0 : 1;
            }
            if (depth == task_depth) {
                obj_start = i;
            }
            depth++;
        } else if (c == '}') {
            if (depth > 0) depth--;
            if (task_depth != -1 && depth == task_depth) {
                size_t obj_end = i + 1;
                long id = 0;
                int done = 0;
                char prio[64];

                extract_int_field(buf, obj_start, obj_end, "id", &id);
                extract_bool_field(buf, obj_start, obj_end, "done", &done);
                extract_str_field_fixed(buf, obj_start, obj_end, "priority", prio, sizeof(prio));
                if (prio[0] == '\0') { memcpy(prio, "normal", sizeof("normal")); }

                if (filter_todo && done) continue;
                if (filter_done && !done) continue;
                if (prio_q && strcmp(prio, prio_q) != 0) continue;

                size_t title_len = 0;
                if (!extract_str_field_dyn(buf, obj_start, obj_end, "title",
                                           &title, &title_cap, &title_len)) {
                    free(title);
                    free(norm_t);
                    free(norm_q);
                    free(buf);
                    return 1;
                }

                if (norm_q && norm_q[0] != '\0') {
                    if (!normalize_into_buf(title, title_len, &norm_t, &norm_t_cap)) {
                        free(title);
                        free(norm_t);
                        free(norm_q);
                        free(buf);
                        return 1;
                    }
                    if (strstr(norm_t, norm_q) == NULL) continue;
                }

                matches++;
                if (!count_only) {
                    printf("#%ld [%s] (%s) %s\n", id, done ? "x" : " ", prio, title);
                }
            }
        }
    }

    if (count_only) {
        printf("%zu\n", matches);
    }

    free(title);
    free(norm_t);
    free(norm_q);
    free(buf);
    return 0;
}
