#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static int write_file_all(const char *path, const char *data, size_t len) {
    int _atomic_ok = write_file_atomic(path, data, len);
    size_t w = _atomic_ok ? (size_t)(len) : 0;
    return w == len;
}

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <شماره_تسک_از_۱>\n", argv[0]);
        return 1;
    }
    const char *path = argv[1];
    int target_idx = atoi(argv[2]);
    if (target_idx <= 0) {
        fprintf(stderr, "خطا: شماره تسک باید بزرگ‌تر از صفر باشد.\n");
        return 1;
    }

    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) return 1;

    const char *p = skip_ws(json);
    if (*p != '[') {
        fprintf(stderr, "خطا: ریشه JSON باید آرایه '[' باشد.\n");
        free(json);
        return 1;
    }

    int total_items = 0;
    const char *scan_arr = p + 1;
    while (*scan_arr != '\0') {
        scan_arr = skip_ws(scan_arr);
        if (*scan_arr == ']') break;
        if (*scan_arr == ',') { scan_arr++; continue; }
        if (*scan_arr != '{') {
            fprintf(stderr, "خطا: ساختار آبجکت نامعتبر است.\n");
            free(json);
            return 1;
        }
        int depth = 0, in_str = 0;
        const char *s = scan_arr;
        while (*s != '\0') {
            if (*s == '"' && (s == scan_arr || *(s - 1) != '\\')) in_str = !in_str;
            else if (!in_str) {
                if (*s == '{') depth++;
                else if (*s == '}') { depth--; if (depth == 0) break; }
            }
            s++;
        }
        if (*s != '}' || depth != 0) {
            fprintf(stderr, "خطا: آبجکت JSON بسته نشده است.\n");
            free(json);
            return 1;
        }
        total_items++;
        scan_arr = s + 1;
    }

    if (target_idx > total_items) {
        fprintf(stderr, "خطا: تسک شماره %d وجود ندارد (کل: %d).\n", target_idx, total_items);
        free(json);
        return 1;
    }

    char *out = malloc(len + 32);
    if (!out) { free(json); return 1; }

    size_t pos = 0;
    out[pos++] = '[';
    out[pos++] = '\n';

    int current_idx = 0, emitted = 0;
    const char *cur = p + 1;
    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') { cur++; continue; }
        if (*cur == '{') {
            const char *obj_start = cur;
            int depth = 0, in_str = 0;
            const char *s = obj_start;
            while (*s != '\0') {
                if (*s == '"' && (s == obj_start || *(s - 1) != '\\')) in_str = !in_str;
                else if (!in_str) {
                    if (*s == '{') depth++;
                    else if (*s == '}') { depth--; if (depth == 0) break; }
                }
                s++;
            }
            current_idx++;
            if (current_idx != target_idx) {
                size_t obj_len = (size_t)(s - obj_start + 1);
                if (emitted > 0) { out[pos++] = ','; out[pos++] = '\n'; }
                out[pos++] = ' '; out[pos++] = ' ';
                memcpy(out + pos, obj_start, obj_len);
                pos += obj_len;
                emitted++;
            }
            cur = s + 1;
        } else {
            cur++;
        }
    }

    out[pos++] = '\n';
    out[pos++] = ']';
    out[pos++] = '\n';
    out[pos] = '\0';

    int ok = write_file_all(path, out, pos);
    free(out);
    free(json);
    if (!ok) return 1;
    printf("تسک شماره %d با موفقیت حذف شد.\n", target_idx);
    return 0;
}
