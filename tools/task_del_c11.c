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
    if (!fp) { perror("fopen"); return NULL; }
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz = ftell(fp);
    if (sz < 0) { fclose(fp); return NULL; }
    rewind(fp);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = '\0';
    fclose(fp);
    if (out_len) *out_len = n;
    return buf;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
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

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <شماره_تسک_از_۱>\n", argv[0]);
        return 1;
    }
    const char *path = argv[1];
    char *endptr = NULL;
    long target_long = strtol(argv[2], &endptr, 10);
    if (endptr == argv[2] || *endptr != '\0' || target_long <= 0) {
        fprintf(stderr, "خطا: شماره تسک باید بزرگ‌تر از صفر باشد.\n");
        return 1;
    }
    int target_idx = (int)target_long;

    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) return 1;

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطا: ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    char *out = malloc(len + 32);
    if (!out) { free(json); return 1; }

    size_t pos = 0;
    out[pos++] = '[';
    out[pos++] = '\n';

    int current_idx = 0;
    int emitted = 0;
    int found_target = 0;
    const char *cur = p + 1;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') { cur++; continue; }
        if (*cur != '{') {
            fprintf(stderr, "خطا: ساختار آبجکت نامعتبر است.\n");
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

        current_idx++;
        if (current_idx == target_idx) {
            found_target = 1;
        } else {
            size_t obj_len = (size_t)(s - obj_start + 1);
            if (emitted > 0) {
                out[pos++] = ',';
                out[pos++] = '\n';
            }
            out[pos++] = ' ';
            out[pos++] = ' ';
            memcpy(out + pos, obj_start, obj_len);
            pos += obj_len;
            emitted++;
        }
        cur = s + 1;
    }

    if (!found_target) {
        fprintf(stderr, "خطا: تسک شماره %d وجود ندارد (کل: %d).\n", target_idx, current_idx);
        free(out);
        free(json);
        return 1;
    }

    out[pos++] = '\n';
    out[pos++] = ']';
    out[pos++] = '\n';
    out[pos] = '\0';

    int ok = write_file_atomic(path, out, pos);
    free(out);
    free(json);
    if (!ok) return 1;
    printf("تسک شماره %d با موفقیت حذف شد.\n", target_idx);
    return 0;
}
