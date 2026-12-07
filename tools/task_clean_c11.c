#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file_all(const char *path) {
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
    return buf;
}

#include <unistd.h>

static int write_file_atomic(const char *path, const char *data, size_t len) {
    size_t plen = strlen(path);
    char *tmp_path = malloc(plen + 32);
    if (!tmp_path) return 0;

    snprintf(tmp_path, plen + 32, "%s.tmp.%ld.%d", path, (long)getpid(), rand());

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        perror("fopen tmp");
        free(tmp_path);
        return 0;
    }

    size_t n = fwrite(data, 1, len, fp);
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

static int task_is_done(const char *obj_start, const char *obj_end, int *found_done) {
    *found_done = 0;
    int in_str = 0;
    for (const char *p = obj_start; p < obj_end; p++) {
        if (*p == '\\' && in_str && p + 1 < obj_end) {
            p++;
            continue;
        }
        if (!in_str && (size_t)(obj_end - p) >= 6 && strncmp(p, "\"done\"", 6) == 0) {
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
            in_str = !in_str;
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
    char *json = read_file_all(path);
    if (!json) return 1;

    const char *arr_start = skip_ws(json);
    if (*arr_start != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    size_t cap = strlen(json) + 64;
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
            if (*s == '\\' && in_str && *(s + 1) != '\0') {
                s += 2;
                continue;
            }
            if (*s == '"') {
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
            size_t need = strlen(sep) + obj_len + 4;
            if (pos + need + 1 > cap) {
                cap = (pos + need + 1) * 2;
                char *tmp = realloc(out, cap);
                if (!tmp) {
                    free(out);
                    free(json);
                    return 1;
                }
                out = tmp;
            }
            memcpy(out + pos, sep, strlen(sep));
            pos += strlen(sep);
            memcpy(out + pos, obj_start, obj_len);
            pos += obj_len;
            kept_count++;
        }

        cur = obj_end;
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
