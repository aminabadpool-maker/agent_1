#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int write_file_atomic(const char *path, const char *data, size_t len) {
    size_t plen = strlen(path);
    char *tmp_path = malloc(plen + 48);
    if (!tmp_path) return 0;

    snprintf(tmp_path, plen + 48, "%s.tmp.%ld.%d", path, (long)getpid(), rand());

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        perror("fopen tmp");
        free(tmp_path);
        return 0;
    }

    size_t n = (len > 0) ? fwrite(data, 1, len, fp) : 0;
    int flushed = (fflush(fp) == 0);
    int closed = (fclose(fp) == 0);

    if (n != len || !flushed || !closed) {
        unlink(tmp_path);
        free(tmp_path);
        return 0;
    }

    if (rename(tmp_path, path) != 0) {
        perror("rename");
        unlink(tmp_path);
        free(tmp_path);
        return 0;
    }

    free(tmp_path);
    return 1;
}

static char *read_file_all(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror("fopen");
        return NULL;
    }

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
    buf[n] = '\0';
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

/* شمارش بک‌اسلش‌های متوالی بلافاصله قبل از موقعیت فعلی */
static int has_odd_backslashes(const char *start, const char *pos) {
    int count = 0;
    while (pos > start && *(pos - 1) == '\\') {
        count++;
        pos--;
    }
    return (count % 2) != 0;
}

static char *read_entire_file(const char *path, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        perror("fopen");
        return NULL;
    }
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
    size_t len = (size_t)sz;
    char *buf = malloc(len + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t n = (len > 0) ? fread(buf, 1, len, fp) : 0;
    fclose(fp);
    if (n != len) {
        free(buf);
        return NULL;
    }
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

static const char *skip_ws_c(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

static const char *skip_json_string(const char *p, const char *end) {
    if (p >= end || *p != '"') return NULL;
    p++;
    while (p < end) {
        char c = *p++;
        if (c == '\\') {
            if (p >= end) return NULL;
            p++;
        } else if (c == '"') {
            return p;
        }
    }
    return NULL;
}

static const char *skip_json_value(const char *p, const char *end) {
    p = skip_ws_c(p, end);
    if (p >= end) return NULL;
    if (*p == '"') return skip_json_string(p, end);
    if (*p == '{' || *p == '[') {
        char open_c = *p++;
        char close_c = (open_c == '{') ? '}' : ']';
        int depth = 1;
        int in_str = 0;
        while (p < end && depth > 0) {
            char c = *p++;
            if (in_str) {
                if (c == '\\' && p < end) {
                    p++;
                } else if (c == '"') {
                    in_str = 0;
                }
            } else {
                if (c == '"') in_str = 1;
                else if (c == open_c) depth++;
                else if (c == close_c) depth--;
            }
        }
        return (depth == 0) ? p : NULL;
    }
    while (p < end && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

static int apply_toggle_on_json(char **buf_ptr, size_t *len_ptr, int target_idx, int force_mode) {
    char *buf = *buf_ptr;
    size_t len = *len_ptr;
    const char *p = skip_ws_c(buf, buf + len);
    const char *end = buf + len;
    if (p >= end || *p != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        return -1;
    }
    p = skip_ws_c(p + 1, end);
    int cur_idx = 0;

    while (p < end && *p != ']') {
        if (*p != '{') {
            fprintf(stderr, "خطا: انتظار آبجکت '{' می‌رفت.\n");
            return -1;
        }
        cur_idx++;
        const char *obj_start = p;
        p = skip_ws_c(p + 1, end);
        int found_target = (cur_idx == target_idx);
        int updated = 0;

        while (p < end && *p != '}') {
            if (*p != '"') {
                const char *after = skip_json_value(p, end);
                if (!after || after == p) return -1;
                p = skip_ws_c(after, end);
                if (p < end && *p == ',') p = skip_ws_c(p + 1, end);
                continue;
            }
            const char *key_start = p + 1;
            const char *key_end = skip_json_string(p, end);
            if (!key_end) {
                fprintf(stderr, "خطا: کلید JSON بسته نشده است.\n");
                return -1;
            }
            size_t klen = (size_t)((key_end - 1) - key_start);
            p = skip_ws_c(key_end, end);
            if (p >= end || *p != ':') return -1;
            p = skip_ws_c(p + 1, end);

            if (found_target && klen == 4 && strncmp(key_start, "done", 4) == 0) {
                int cur_bool = -1;
                size_t tok_len = 0;
                if ((size_t)(end - p) >= 4 && strncmp(p, "true", 4) == 0) {
                    cur_bool = 1;
                    tok_len = 4;
                } else if ((size_t)(end - p) >= 5 && strncmp(p, "false", 5) == 0) {
                    cur_bool = 0;
                    tok_len = 5;
                } else {
                    fprintf(stderr, "خطا: تسک شماره %d کلید 'done' معتبر نداشت.\n", target_idx);
                    return -1;
                }
                int next_bool = (force_mode == -1) ? (cur_bool ? 0 : 1) : force_mode;
                const char *next_tok = next_bool ? "true" : "false";
                size_t next_len = next_bool ? 4 : 5;
                size_t off = (size_t)(p - buf);

                if (next_len != tok_len) {
                    size_t new_len = len - tok_len + next_len;
                    char *new_buf = realloc(buf, new_len + 1);
                    if (!new_buf) return -1;
                    buf = new_buf;
                    *buf_ptr = buf;
                    end = buf + new_len;
                    memmove(buf + off + next_len, buf + off + tok_len, len - (off + tok_len) + 1);
                    len = new_len;
                    *len_ptr = len;
                    p = buf + off;
                }
                memcpy(buf + off, next_tok, next_len);
                p += next_len;
                updated = 1;
                break;
            } else {
                const char *val_end = skip_json_value(p, end);
                if (!val_end) return -1;
                p = skip_ws_c(val_end, end);
            }
            if (p < end && *p == ',') {
                p = skip_ws_c(p + 1, end);
            }
        }

        if (found_target) {
            if (!updated) {
                fprintf(stderr, "خطا: تسک شماره %d کلید 'done' پیدا نشد.\n", target_idx);
                return -1;
            }
            return 0;
        }

        /* رد شدن از بقیه آبجکت فعلی تا '}' */
        int depth = 1;
        int in_str = 0;
        const char *q = (p > obj_start) ? p : obj_start + 1;
        while (q < end && depth > 0) {
            char c = *q++;
            if (in_str) {
                if (c == '\\' && q < end) q++;
                else if (c == '"') in_str = 0;
            } else {
                if (c == '"') in_str = 1;
                else if (c == '{') depth++;
                else if (c == '}') depth--;
            }
        }
        p = skip_ws_c(q, end);
        if (p < end && *p == ',') {
            p = skip_ws_c(p + 1, end);
        }
    }

    fprintf(stderr, "خطا: تسک شماره %d پیدا نشد.\n", target_idx);
    return -1;
}

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    AGENT1_CTX_ARRAY = 0,
    AGENT1_CTX_OBJECT_KEY = 1,
    AGENT1_CTX_OBJECT_VAL = 2
} agent1_ctx_kind_t;

static bool agent1_is_valid_literal_token(const char *buf, size_t len, size_t *pos) {
    size_t i = *pos;
    if (i + 4 <= len && memcmp(buf + i, "true", 4) == 0)  { *pos = i + 4; return true; }
    if (i + 4 <= len && memcmp(buf + i, "null", 4) == 0)  { *pos = i + 4; return true; }
    if (i + 5 <= len && memcmp(buf + i, "false", 5) == 0) { *pos = i + 5; return true; }

    size_t start = i;
    if (buf[i] == '-') i++;
    if (i >= len || !isdigit((unsigned char)buf[i])) return false;
    if (buf[i] == '0') {
        i++;
    } else {
        while (i < len && isdigit((unsigned char)buf[i])) i++;
    }
    if (i < len && buf[i] == '.') {
        i++;
        if (i >= len || !isdigit((unsigned char)buf[i])) return false;
        while (i < len && isdigit((unsigned char)buf[i])) i++;
    }
    if (i < len && (buf[i] == 'e' || buf[i] == 'E')) {
        i++;
        if (i < len && (buf[i] == '+' || buf[i] == '-')) i++;
        if (i >= len || !isdigit((unsigned char)buf[i])) return false;
        while (i < len && isdigit((unsigned char)buf[i])) i++;
    }
    if (i == start) return false;
    *pos = i;
    return true;
}

static bool json_array_is_strict_valid(const char *buf, size_t len, int max_depth) {
    if (max_depth < 1 || !buf) return false;

    size_t i = 0;
    while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
    if (i >= len || buf[i] != '[') return false;

    agent1_ctx_kind_t *stack = (agent1_ctx_kind_t *)malloc((size_t)max_depth * sizeof(agent1_ctx_kind_t));
    if (!stack) return false;

    int depth = 0;
    stack[depth++] = AGENT1_CTX_ARRAY;
    i++;

    bool in_str = false;
    bool expect_elem = true;
    bool after_comma = false;
    bool saw_colon = false;

    for (; i < len; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c == 0) { free(stack); return false; }

        if (in_str) {
            if (c == '\\') {
                i++;
                if (i >= len) { free(stack); return false; }
                unsigned char esc = (unsigned char)buf[i];
                if (esc == 'u') {
                    if (i + 4 >= len) { free(stack); return false; }
                    for (int h = 1; h <= 4; h++) {
                        unsigned char x = (unsigned char)buf[i + (size_t)h];
                        bool hex = (x >= '0' && x <= '9') ||
                                   (x >= 'a' && x <= 'f') ||
                                   (x >= 'A' && x <= 'F');
                        if (!hex) { free(stack); return false; }
                    }
                    i += 4;
                } else if (!(esc == '"' || esc == '\\' || esc == '/' ||
                             esc == 'b' || esc == 'f' || esc == 'n' ||
                             esc == 'r' || esc == 't')) {
                    free(stack);
                    return false;
                }
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;

        agent1_ctx_kind_t top = stack[depth - 1];

        if (c == ':') {
            if (top != AGENT1_CTX_OBJECT_KEY || expect_elem || saw_colon) { free(stack); return false; }
            stack[depth - 1] = AGENT1_CTX_OBJECT_VAL;
            expect_elem = true;
            saw_colon = true;
            continue;
        }
        if (c == ',') {
            if (expect_elem || after_comma) { free(stack); return false; }
            after_comma = true;
            expect_elem = true;
            saw_colon = false;
            if (top == AGENT1_CTX_OBJECT_VAL) stack[depth - 1] = AGENT1_CTX_OBJECT_KEY;
            continue;
        }
        if (c == '"') {
            if (!expect_elem) { free(stack); return false; }
            in_str = true;
            expect_elem = false;
            after_comma = false;
            continue;
        }
        if (c == '{') {
            if (!expect_elem) { free(stack); return false; }
            if (depth >= max_depth) { free(stack); return false; }
            stack[depth++] = AGENT1_CTX_OBJECT_KEY;
            expect_elem = true;
            after_comma = false;
            saw_colon = false;
            continue;
        }
        if (c == '[') {
            if (!expect_elem) { free(stack); return false; }
            if (depth >= max_depth) { free(stack); return false; }
            stack[depth++] = AGENT1_CTX_ARRAY;
            expect_elem = true;
            after_comma = false;
            saw_colon = false;
            continue;
        }
        if (c == '}') {
            if (top != AGENT1_CTX_OBJECT_KEY && top != AGENT1_CTX_OBJECT_VAL) { free(stack); return false; }
            if (after_comma) { free(stack); return false; }
            depth--;
            expect_elem = false;
            after_comma = false;
            saw_colon = false;
            continue;
        }
        if (c == ']') {
            if (top != AGENT1_CTX_ARRAY || after_comma) { free(stack); return false; }
            depth--;
            expect_elem = false;
            after_comma = false;
            saw_colon = false;
            if (depth == 0) {
                i++;
                while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
                free(stack);
                return i == len;
            }
            continue;
        }
        if (top == AGENT1_CTX_OBJECT_KEY || !expect_elem) { free(stack); return false; }
        size_t next_i = i;
        if (!agent1_is_valid_literal_token(buf, len, &next_i)) { free(stack); return false; }
        i = next_i - 1;
        expect_elem = false;
        after_comma = false;
    }

    free(stack);
    return false;
}

static int batch_toggle_json_buf(const char *path) {
    size_t len = 0;
    char *buf = read_entire_file(path, &len);
    if (!buf) return 1;

    char line[512];
    size_t applied = 0;
    int rc = 0;

    while (fgets(line, sizeof(line), stdin) != NULL) {
        char *s = line;
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        if (*s == '\0' || *s == '#') continue;

        char *endptr = NULL;
        long idx_long = strtol(s, &endptr, 10);
        if (endptr == s || idx_long <= 0) {
            fprintf(stderr, "خطا در خط batch (شماره تسک نامعتبر): %s", line);
            rc = 1;
            break;
        }
        int force_mode = -1;
        char *rest = endptr;
        while (*rest == ' ' || *rest == '\t') rest++;
        if (*rest != '\0' && *rest != '\r' && *rest != '\n') {
            char tok[32] = {0};
            size_t i = 0;
            while (rest[i] && rest[i] != ' ' && rest[i] != '\t' &&
                   rest[i] != '\r' && rest[i] != '\n' && i + 1 < sizeof(tok)) {
                tok[i] = rest[i];
                i++;
            }
            if (strcmp(tok, "true") == 0) force_mode = 1;
            else if (strcmp(tok, "false") == 0) force_mode = 0;
            else {
                fprintf(stderr, "خطا در خط batch (مقدار نامعتبر): %s", line);
                rc = 1;
                break;
            }
        }

        if (apply_toggle_on_json(&buf, &len, (int)idx_long, force_mode) != 0) {
            rc = 1;
            break;
        }
        applied++;
    }

    if (rc == 0 && applied > 0) {
        if (!json_array_is_strict_valid(buf, len, 64)) {
            fprintf(stderr, "خطا: ساختار JSON خروجی نامعتبر یا ناقص است.\n");
            rc = 1;
        } else         if (!write_file_atomic(path, buf, len)) {
            rc = 1;
        }
    }

    free(buf);
    return rc;
}

#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>

typedef struct {
    int fd;
} agent1_lock_t;

static int agent1_lock_acquire_EX(const char *target_path, agent1_lock_t *lk) {
    if (!target_path || !lk) return -1;
    lk->fd = -1;

    char lock_path[4096];
    int n = snprintf(lock_path, sizeof(lock_path), "%s.lock", target_path);
    if (n <= 0 || (size_t)n >= sizeof(lock_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }

    int fd = -1;
    do {
        fd = open(lock_path, O_CREAT | O_RDWR, 0666);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0) return -1;

    int rc;
    do {
        rc = flock(fd, LOCK_EX);
    } while (rc != 0 && errno == EINTR);

    if (rc != 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }

    lk->fd = fd;
    return 0;
}

static void agent1_lock_release(agent1_lock_t *lk) {
    if (!lk || lk->fd < 0) return;
    int rc;
    do {
        rc = flock(lk->fd, LOCK_UN);
    } while (rc != 0 && errno == EINTR);
    close(lk->fd);
    lk->fd = -1;
}

static agent1_lock_t *g_agent1_lock_ptr = NULL;
static void agent1_lock_release_atexit(void) {
    if (g_agent1_lock_ptr) {
        agent1_lock_release(g_agent1_lock_ptr);
        g_agent1_lock_ptr = NULL;
    }
}


int main(int argc, char **argv) {
    agent1_lock_t g_agent1_lock = { -1 };
    if (argc >= 2 && agent1_lock_acquire_EX(argv[1], &g_agent1_lock) != 0) {
        perror("flock");
        return 1;
    }
    g_agent1_lock_ptr = &g_agent1_lock;
    atexit(agent1_lock_release_atexit);

        if (argc == 3 && strcmp(argv[1], "--batch") == 0) {
        return batch_toggle_json_buf(argv[2]);
    }

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "استفاده: %s <مسیر_فایل_json> <شماره_تسک_از_۱> [true|false]\n", argv[0]);
        return 1;
    }

    const char *path = argv[1];
    char *endptr = NULL;
    long target_long = strtol(argv[2], &endptr, 10);
    if (endptr == argv[2] || *endptr != '\0' || target_long <= 0) {
        fprintf(stderr, "خطا: شماره تسک باید عددی بزرگ‌تر از صفر باشد.\n");
        return 1;
    }
    int target_idx = (int)target_long;

    int force_mode = -1; /* -1: toggle, 1: true, 0: false */
    if (argc == 4) {
        if (strcmp(argv[3], "true") == 0) {
            force_mode = 1;
        } else if (strcmp(argv[3], "false") == 0) {
            force_mode = 0;
        } else {
            fprintf(stderr, "خطا: مقدار سوم فقط می‌تواند true یا false باشد.\n");
            return 1;
        }
    }

    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) {
        return 1;
    }

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    int current_idx = 0;
    const char *cur = p + 1;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') {
            cur++;
            continue;
        }
        if (*cur != '{') {
            fprintf(stderr, "خطا: انتظار آبجکت '{' می‌رفت.\n");
            free(json);
            return 1;
        }

        const char *obj_start = cur;
        int depth = 0;
        int in_str = 0;
        const char *scan = obj_start;

        while (*scan != '\0') {
            if (*scan == '"' && !has_odd_backslashes(obj_start, scan)) {
                in_str = !in_str;
            } else if (!in_str) {
                if (*scan == '{') depth++;
                else if (*scan == '}') {
                    depth--;
                    if (depth == 0) break;
                }
            }
            scan++;
        }

        if (*scan != '}' || depth != 0) {
            fprintf(stderr, "خطا: آبجکت JSON به‌درستی بسته نشده است.\n");
            free(json);
            return 1;
        }

        current_idx++;
        if (current_idx == target_idx) {
            const char *k = strstr(obj_start, "\"done\"");
            while (k && k < scan) {
                if (!has_odd_backslashes(obj_start, k)) {
                    const char *colon = strchr(k + 6, ':');
                    if (!colon || colon >= scan) break;
                    const char *val = skip_ws(colon + 1);

                    int old_done = -1;
                    size_t old_len = 0;
                    if ((size_t)(scan - val) >= 4 && strncmp(val, "true", 4) == 0) {
                        old_done = 1;
                        old_len = 4;
                    } else if ((size_t)(scan - val) >= 5 && strncmp(val, "false", 5) == 0) {
                        old_done = 0;
                        old_len = 5;
                    }

                    if (old_done != -1) {
                        int new_done = (force_mode != -1) ? force_mode : !old_done;
                        const char *new_str = new_done ? "true" : "false";
                        size_t new_len = new_done ? 4 : 5;

                        size_t prefix_len = (size_t)(val - json);
                        size_t suffix_len = len - (prefix_len + old_len);
                        size_t out_len = prefix_len + new_len + suffix_len;

                        char *out = malloc(out_len + 1);
                        if (!out) {
                            free(json);
                            return 1;
                        }

                        memcpy(out, json, prefix_len);
                        memcpy(out + prefix_len, new_str, new_len);
                        memcpy(out + prefix_len + new_len, val + old_len, suffix_len);
                        out[out_len] = '\0';

                        if (!json_array_is_strict_valid(out, out_len, 64)) {
                            fprintf(stderr, "خطا: ساختار JSON خروجی نامعتبر یا ناقص است.\n");
                            free(out);
                            free(json);
                            return 1;
                        }
                        int ok = write_file_atomic(path, out, out_len);
                        free(out);
                        free(json);

                        if (!ok) return 1;
                        printf("تسک #%d از %s به %s تغییر یافت.\n",
                               target_idx,
                               old_done ? "true" : "false",
                               new_str);
                        return 0;
                    }
                }
                k = strstr(k + 6, "\"done\"");
            }
        }

        cur = scan + 1;
    }

    fprintf(stderr, "خطا: تسک شماره %d پیدا نشد یا کلید 'done' معتبر نداشت.\n", target_idx);
    free(json);
    return 1;
}
