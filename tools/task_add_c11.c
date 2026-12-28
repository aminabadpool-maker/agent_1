#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static void print_json_escaped(FILE *out, const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out);  break;
            case '\r': fputs("\\r", out);  break;
            case '\t': fputs("\\t", out);  break;
            default:   fputc(*p, out);      break;
        }
    }
}

static char *escape_json_to_str(const char *s, size_t *out_len) {
    size_t slen = strlen(s);
    size_t cap = slen + 32;
    char *out = malloc(cap);
    if (!out) return NULL;
    size_t pos = 0;

    for (size_t i = 0; i < slen; i++) {
        unsigned char c = (unsigned char)s[i];
        const char *rep = NULL;
        size_t rlen = 0;
        switch (c) {
            case '"':  rep = "\\\""; rlen = 2; break;
            case '\\': rep = "\\\\"; rlen = 2; break;
            case '\n': rep = "\\n";  rlen = 2; break;
            case '\r': rep = "\\r";  rlen = 2; break;
            case '\t': rep = "\\t";  rlen = 2; break;
            default:   break;
        }
        if (rep) {
            if (!ensure_cap(&out, &cap, pos + rlen + 1)) {
                free(out);
                return NULL;
            }
            memcpy(out + pos, rep, rlen);
            pos += rlen;
        } else {
            if (!ensure_cap(&out, &cap, pos + 2)) {
                free(out);
                return NULL;
            }
            out[pos++] = (char)c;
        }
    }
    out[pos] = '\0';
    if (out_len) *out_len = pos;
    return out;
}

static int is_blank_title(const char *s) {
    if (!s) return 1;
    for (size_t i = 0; s[i] != '\0'; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return 0;
        }
    }
    return 1;
}

static int valid_priority(const char *p) {
    return p && (strcmp(p, "low") == 0 || strcmp(p, "normal") == 0 || strcmp(p, "high") == 0);
}

#include <ctype.h>
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    AGENT1_ADD_CTX_ARRAY = 0,
    AGENT1_ADD_CTX_OBJECT_KEY = 1,
    AGENT1_ADD_CTX_OBJECT_VAL = 2
} agent1_add_ctx_kind_t;

static bool agent1_add_is_valid_literal_token(const char *buf, size_t len, size_t *pos) {
    size_t i = *pos;
    if (i + 4 <= len && memcmp(buf + i, "true", 4) == 0)  { *pos = i + 4; return true; }
    if (i + 4 <= len && memcmp(buf + i, "null", 4) == 0)  { *pos = i + 4; return true; }
    if (i + 5 <= len && memcmp(buf + i, "false", 5) == 0) { *pos = i + 5; return true; }
    size_t start = i;
    if (buf[i] == '-') i++;
    if (i >= len || !isdigit((unsigned char)buf[i])) return false;
    if (buf[i] == '0') { i++; } else { while (i < len && isdigit((unsigned char)buf[i])) i++; }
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
    agent1_add_ctx_kind_t *stack = (agent1_add_ctx_kind_t *)malloc((size_t)max_depth * sizeof(agent1_add_ctx_kind_t));
    if (!stack) return false;
    int depth = 0;
    stack[depth++] = AGENT1_ADD_CTX_ARRAY;
    i++;
    bool in_str = false, expect_elem = true, after_comma = false, saw_colon = false;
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
                        bool hex = (x >= '0' && x <= '9') || (x >= 'a' && x <= 'f') || (x >= 'A' && x <= 'F');
                        if (!hex) { free(stack); return false; }
                    }
                    i += 4;
                } else if (!(esc == '"' || esc == '\\' || esc == '/' || esc == 'b' ||
                             esc == 'f' || esc == 'n' || esc == 'r' || esc == 't')) {
                    free(stack); return false;
                }
            } else if (c == '"') {
                in_str = false;
            }
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        agent1_add_ctx_kind_t top = stack[depth - 1];
        if (c == ':') {
            if (top != AGENT1_ADD_CTX_OBJECT_KEY || expect_elem || saw_colon) { free(stack); return false; }
            stack[depth - 1] = AGENT1_ADD_CTX_OBJECT_VAL; expect_elem = true; saw_colon = true; continue;
        }
        if (c == ',') {
            if (expect_elem || after_comma) { free(stack); return false; }
            after_comma = true; expect_elem = true; saw_colon = false;
            if (top == AGENT1_ADD_CTX_OBJECT_VAL) stack[depth - 1] = AGENT1_ADD_CTX_OBJECT_KEY; continue;
        }
        if (c == '"') {
            if (!expect_elem) { free(stack); return false; }
            in_str = true; expect_elem = false; after_comma = false; continue;
        }
        if (c == '{') {
            if (!expect_elem || depth >= max_depth) { free(stack); return false; }
            stack[depth++] = AGENT1_ADD_CTX_OBJECT_KEY; expect_elem = true; after_comma = false; saw_colon = false; continue;
        }
        if (c == '[') {
            if (!expect_elem || depth >= max_depth) { free(stack); return false; }
            stack[depth++] = AGENT1_ADD_CTX_ARRAY; expect_elem = true; after_comma = false; saw_colon = false; continue;
        }
        if (c == '}') {
            if ((top != AGENT1_ADD_CTX_OBJECT_KEY && top != AGENT1_ADD_CTX_OBJECT_VAL) || after_comma) { free(stack); return false; }
            depth--; expect_elem = false; after_comma = false; saw_colon = false; continue;
        }
        if (c == ']') {
            if (top != AGENT1_ADD_CTX_ARRAY || after_comma) { free(stack); return false; }
            depth--; expect_elem = false; after_comma = false; saw_colon = false;
            if (depth == 0) {
                i++;
                while (i < len && (buf[i] == ' ' || buf[i] == '\t' || buf[i] == '\r' || buf[i] == '\n')) i++;
                free(stack); return i == len;
            }
            continue;
        }
        if (top == AGENT1_ADD_CTX_OBJECT_KEY || !expect_elem) { free(stack); return false; }
        size_t next_i = i;
        if (!agent1_add_is_valid_literal_token(buf, len, &next_i)) { free(stack); return false; }
        i = next_i - 1; expect_elem = false; after_comma = false;
    }
    free(stack);
    return false;
}

static int append_tasks_to_json(const char *path, char **titles, const int *dones,
                                char *const *priorities, size_t count) {
    if (count == 0) return 1;

    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) return 0;
    if (!json_array_is_strict_valid(json, (size_t)(len), 64)) {
        fprintf(stderr, "خطا: ساختار JSON ورودی نامعتبر یا ناقص است.\n");
        free(json);
        return 0;
    }

    int only_ws = 1;
    for (size_t i = 0; i < len; i++) {
        if (json[i] != ' ' && json[i] != '\t' && json[i] != '\r' && json[i] != '\n') {
            only_ws = 0;
            break;
        }
    }
    if (len == 0 || only_ws) {
        free(json);
        json = malloc(3);
        if (!json) return 0;
        memcpy(json, "[]", sizeof("[]"));
        len = 2;
    }

    const char *last_bracket = strrchr(json, ']');
    if (!last_bracket) {
        fprintf(stderr, "خطا: ']' پیدا نشد.\n");
        free(json);
        return 0;
    }

    size_t prefix_len = (size_t)(last_bracket - json);
    size_t suffix_len = strlen(last_bracket);
    const char *scan = last_bracket;
    int has_existing_item = 0;
    while (scan > json) {
        scan--;
        if (*scan == ' ' || *scan == '\t' || *scan == '\r' || *scan == '\n') continue;
        if (*scan != '[') has_existing_item = 1;
        break;
    }

    size_t cap = prefix_len + suffix_len + count * 96 + 256;
    char *out = malloc(cap);
    if (!out) {
        free(json);
        return 0;
    }

    memcpy(out, json, prefix_len);
    size_t pos = prefix_len;
    out[pos] = '\0';

    for (size_t i = 0; i < count; i++) {
        size_t esc_len = 0;
        char *esc = escape_json_to_str(titles[i], &esc_len);
        if (!esc) {
            free(out);
            free(json);
            return 0;
        }

        const char *sep = (has_existing_item || i > 0) ? ",\n" : "\n";
        size_t sep_len = strlen(sep);
        const char *done_str = dones[i] ? "true" : "false";
        size_t done_len = dones[i] ? 4 : 5;
        const char *prio = (priorities && priorities[i] && priorities[i][0] != '\0') ? priorities[i] : NULL;
        size_t prio_len = prio ? strlen(prio) : 0;

        const char *lead = "  {\"title\": \"";
        size_t lead_len = 13;
        const char *mid = "\", \"done\": ";
        size_t mid_len = 11;
        const char *p_lead = ", \"priority\": \"";
        size_t p_lead_len = 15;

        size_t need = pos + sep_len + lead_len + esc_len + mid_len + done_len +
                      (prio ? (p_lead_len + prio_len + 2) : 2) + suffix_len + 8;

        if (!ensure_cap(&out, &cap, need)) {
            free(esc);
            free(out);
            free(json);
            return 0;
        }

        memcpy(out + pos, sep, sep_len); pos += sep_len;
        memcpy(out + pos, lead, lead_len); pos += lead_len;
        memcpy(out + pos, esc, esc_len); pos += esc_len;
        memcpy(out + pos, mid, mid_len); pos += mid_len;
        memcpy(out + pos, done_str, done_len); pos += done_len;
        if (prio) {
            memcpy(out + pos, p_lead, p_lead_len); pos += p_lead_len;
            memcpy(out + pos, prio, prio_len); pos += prio_len;
            out[pos++] = '"';
        }
        out[pos++] = '}';
        out[pos] = '\0';

        free(esc);
    }

    memcpy(out + pos, last_bracket, suffix_len + 1);
    pos += suffix_len;

    int ok = write_file_atomic(path, out, pos);
    free(out);
    free(json);
    return ok;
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

    if (argc >= 3 && strcmp(argv[1], "--batch") == 0) {
        const char *path = argv[2];
        size_t cap = 128, n = 0;
        char **titles = malloc(cap * sizeof(char *));
        int *dones = malloc(cap * sizeof(int));
        char **prios = malloc(cap * sizeof(char *));
        if (!titles || !dones || !prios) {
            free(titles);
            free(dones);
            free(prios);
            return 1;
        }

        char *line = NULL;
        size_t lcap = 0;
        ssize_t r;
        while ((r = getline(&line, &lcap, stdin)) != -1) {
            while (r > 0 && (line[r - 1] == '\n' || line[r - 1] == '\r')) {
                line[--r] = '\0';
            }
            if (r == 0) continue;

            int done_val = 0;
            char *cur_ptr = line;
            if (strncmp(cur_ptr, "true|", 5) == 0) {
                done_val = 1;
                cur_ptr += 5;
            } else if (strncmp(cur_ptr, "false|", 6) == 0) {
                done_val = 0;
                cur_ptr += 6;
            } else if (strncmp(cur_ptr, "1|", 2) == 0) {
                done_val = 1;
                cur_ptr += 2;
            } else if (strncmp(cur_ptr, "0|", 2) == 0) {
                done_val = 0;
                cur_ptr += 2;
            }

            char prio_copy[16] = {0};
            const char *prio_val = NULL;
            char *sep_pos = strchr(cur_ptr, '|');
            if (sep_pos) {
                size_t p_len = (size_t)(sep_pos - cur_ptr);
                if (p_len < sizeof(prio_copy)) {
                    memcpy(prio_copy, cur_ptr, p_len);
                    prio_copy[p_len] = '\0';
                    if (valid_priority(prio_copy)) {
                        prio_val = prio_copy;
                        cur_ptr = sep_pos + 1;
                    }
                }
            }

            if (n == cap) {
                size_t next_cap = cap + (cap >> 1) + 64;
                char **t_tmp = realloc(titles, next_cap * sizeof(char *));
                int *d_tmp = realloc(dones, next_cap * sizeof(int));
                char **p_tmp = realloc(prios, next_cap * sizeof(char *));
                if (!t_tmp || !d_tmp || !p_tmp) {
                    for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
                    free(titles); free(dones); free(prios); free(line);
                    return 1;
                }
                titles = t_tmp; dones = d_tmp; prios = p_tmp;
                cap = next_cap;
            }

            titles[n] = strdup(cur_ptr);
            dones[n] = done_val;
            prios[n] = prio_val ? strdup(prio_val) : NULL;
            if (!titles[n] || (prio_val && !prios[n])) {
                for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
                free(titles[n]); free(prios[n]);
                free(titles); free(dones); free(prios); free(line);
                return 1;
            }
            n++;
        }
        free(line);

        if (!append_tasks_to_json(path, titles, dones, (char *const *)prios, n)) {
            for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
            free(titles); free(dones); free(prios);
            return 1;
        }

        printf("%zu تسک به‌صورت دسته‌ای اضافه شد.\n", n);
        for (size_t j = 0; j < n; j++) { free(titles[j]); free(prios[j]); }
        free(titles); free(dones); free(prios);
        return 0;
    }

    if (argc < 3 || argc > 5) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <عنوان> [true|false] [low|normal|high]\n", argv[0]);
        return 1;
    }

    const char *path = argv[1];
    const char *title = argv[2];
    if (is_blank_title(title)) {
        fprintf(stderr, "خطا: عنوان تسک نمی‌تواند خالی باشد.\n");
        return 1;
    }
    int done_val = 0;
    const char *prio_val = NULL;

    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "true") == 0) {
            done_val = 1;
        } else if (strcmp(argv[i], "false") == 0) {
            done_val = 0;
        } else if (valid_priority(argv[i])) {
            prio_val = argv[i];
        } else {
            fprintf(stderr, "خطا: مقدار نامعتبر '%s' (مجاز: true/false یا low/normal/high).\n", argv[i]);
            return 1;
        }
    }

    char *single_title[1] = { (char *)title };
    int single_done[1] = { done_val };
    const char *single_prio[1] = { prio_val };
    if (!append_tasks_to_json(path, single_title, single_done, (char *const *)single_prio, 1)) {
        return 1;
    }

    printf("تسک جدید اضافه شد: ");
    print_json_escaped(stdout, title);
    if (prio_val) {
        printf(" (done=%s, priority=%s)\n", done_val ? "true" : "false", prio_val);
    } else {
        printf(" (done=%s)\n", done_val ? "true" : "false");
    }
    return 0;
}
