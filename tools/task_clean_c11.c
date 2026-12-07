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
    size_t tcap = plen + 64;
    char *tmp_path = malloc(tcap);
    if (!tmp_path) return 0;

    int wlen = snprintf(tmp_path, tcap, "%s.tmp.%ld.%d", path, (long)getpid(), rand());
    if (wlen <= 0 || (size_t)wlen >= tcap) {
        free(tmp_path);
        return 0;
    }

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

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

static int has_odd_backslashes(const char *start, const char *pos) {
    int count = 0;
    while (pos > start && *(pos - 1) == '\\') {
        count++;
        pos--;
    }
    return (count % 2) != 0;
}

static int task_is_done(const char *obj_start, const char *obj_end, int *found_done) {
    *found_done = 0;
    int in_str = 0;
    for (const char *p = obj_start; p < obj_end; p++) {
        if (in_str) {
            if (*p == '"' && !has_odd_backslashes(obj_start, p)) {
                in_str = 0;
            }
            continue;
        }
        if ((size_t)(obj_end - p) >= 6 && strncmp(p, "\"done\"", 6) == 0) {
            const char *q = skip_ws(p + 6);
            if (q < obj_end && *q == ':') {
                q = skip_ws(q + 1);
                if ((size_t)(obj_end - q) >= 4 && strncmp(q, "true", 4) == 0) {
                    *found_done = 1;
                    return 1;
                }
                if ((size_t)(obj_end - q) >= 5 && strncmp(q, "false", 5) == 0) {
                    *found_done = 1;
                    return 0;
                }
            }
            p += 5;
            continue;
        }
        if (*p == '"') {
            in_str = 1;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "استفاده: %s <مسیر_json>\n", argv[0]);
        return 1;
    }

    const char *path = argv[1];
    size_t json_len = 0;
    char *json = read_file_all(path, &json_len);
    if (!json) return 1;

    const char *arr_start = skip_ws(json);
    if (*arr_start != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    size_t cap = json_len + 128;
    char *out = malloc(cap);
    if (!out) {
        free(json);
        return 1;
    }

    size_t pos = 0;
    out[pos++] = '[';
    out[pos] = '\0';

    int removed_count = 0;
    int kept_count = 0;
    const char *cur = arr_start + 1;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') { cur++; continue; }
        if (*cur != '{') {
            fprintf(stderr, "خطا: آیتم نامعتبر در آرایه JSON.\n");
            free(out);
            free(json);
            return 1;
        }

        const char *obj_start = cur;
        int depth = 0;
        int in_str = 0;
        const char *s = obj_start;
        while (*s != '\0') {
            if (*s == '"' && !has_odd_backslashes(obj_start, s)) {
                in_str = !in_str;
            } else if (!in_str) {
                if (*s == '{') depth++;
                else if (*s == '}') {
                    depth--;
                    if (depth == 0) break;
                }
            }
            s++;
        }

        if (*s != '}' || depth != 0) {
            fprintf(stderr, "خطا: آبجکت JSON بسته نشده است.\n");
            free(out);
            free(json);
            return 1;
        }

        const char *obj_end = s + 1;
        int found_done = 0;
        int is_done = task_is_done(obj_start, obj_end, &found_done);
        if (!found_done) {
            fprintf(stderr, "خطا: تسک فاقد وضعیت done معتبر است.\n");
            free(out);
            free(json);
            return 1;
        }

        if (is_done) {
            removed_count++;
        } else {
            size_t obj_len = (size_t)(obj_end - obj_start);
            const char *sep = (kept_count > 0) ? ",\n  " : "\n  ";
            size_t sep_len = (kept_count > 0) ? 4 : 3;
            if (!ensure_cap(&out, &cap, pos + sep_len + obj_len + 6)) {
                free(out);
                free(json);
                return 1;
            }
            memcpy(out + pos, sep, sep_len);
            pos += sep_len;
            memcpy(out + pos, obj_start, obj_len);
            pos += obj_len;
            out[pos] = '\0';
            kept_count++;
        }

        cur = obj_end;
    }

    if (!ensure_cap(&out, &cap, pos + 4)) {
        free(out);
        free(json);
        return 1;
    }

    if (kept_count > 0) {
        out[pos++] = '\n';
    }
    out[pos++] = ']';
    out[pos++] = '\n';
    out[pos] = '\0';

    if (!write_file_atomic(path, out, pos)) {
        free(out);
        free(json);
        return 1;
    }

    printf("%d تسک انجام‌شده پاک‌سازی شد (%d تسک باقیمانده).\n", removed_count, kept_count);

    free(out);
    free(json);
    return 0;
}
