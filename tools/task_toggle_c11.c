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

int main(int argc, char **argv) {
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
