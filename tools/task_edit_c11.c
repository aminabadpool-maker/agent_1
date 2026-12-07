#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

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

static char *escape_json_to_str(const char *s, size_t *out_esc_len) {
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
    if (out_esc_len) *out_esc_len = pos;
    return out;
}

static int extract_done_value(const char *obj_start, const char *obj_end, int *done_out) {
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
                    *done_out = 1;
                    return 1;
                }
                if ((size_t)(obj_end - q) >= 5 && strncmp(q, "false", 5) == 0) {
                    *done_out = 0;
                    return 1;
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
    if (argc != 4) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <شماره_تسک> <عنوان_جدید>\n", argv[0]);
        return 1;
    }

    const char *path = argv[1];
    char *endptr = NULL;
    long target_idx = strtol(argv[2], &endptr, 10);
    if (endptr == argv[2] || *endptr != '\0' || target_idx <= 0) {
        fprintf(stderr, "خطا: شماره تسک باید عدد صحیح مثبت باشد.\n");
        return 1;
    }

    const char *new_title = argv[3];
    if (new_title[0] == '\0') {
        fprintf(stderr, "خطا: عنوان جدید نمی‌تواند خالی باشد.\n");
        return 1;
    }

    size_t esc_len = 0;
    char *esc_title = escape_json_to_str(new_title, &esc_len);
    if (!esc_title) return 1;

    size_t json_len = 0;
    char *json = read_file_all(path, &json_len);
    if (!json) {
        free(esc_title);
        return 1;
    }

    const char *arr_start = skip_ws(json);
    if (*arr_start != '[') {
        fprintf(stderr, "خطا: ساختار ریشه JSON باید آرایه '[' باشد.\n");
        free(esc_title);
        free(json);
        return 1;
    }

    size_t cap = json_len + esc_len + 256;
    char *out = malloc(cap);
    if (!out) {
        free(esc_title);
        free(json);
        return 1;
    }

    size_t pos = 0;
    out[pos++] = '[';
    out[pos] = '\0';

    long current_idx = 0;
    int found_target = 0;
    int edited_done = 0;
    const char *cur = arr_start + 1;

    while (*cur != '\0') {
        cur = skip_ws(cur);
        if (*cur == ']') break;
        if (*cur == ',') { cur++; continue; }
        if (*cur != '{') {
            fprintf(stderr, "خطا: آیتم نامعتبر در آرایه JSON.\n");
            free(out);
            free(esc_title);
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
            free(esc_title);
            free(json);
            return 1;
        }

        const char *obj_end = s + 1;
        current_idx++;

        const char *sep = (current_idx > 1) ? ",\n  " : "\n  ";
        size_t sep_len = (current_idx > 1) ? 4 : 3;

        if (current_idx == target_idx) {
            int done_val = 0;
            if (!extract_done_value(obj_start, obj_end, &done_val)) {
                fprintf(stderr, "خطا: تسک هدف فاقد وضعیت done معتبر است.\n");
                free(out);
                free(esc_title);
                free(json);
                return 1;
            }
            const char *done_str = done_val ? "true" : "false";
            size_t done_len = done_val ? 4 : 5;
            const char *p1 = "{\"title\": \"";
            const char *p2 = "\", \"done\": ";
            size_t p1_len = 11;
            size_t p2_len = 11;
            size_t need = pos + sep_len + p1_len + esc_len + p2_len + done_len + 2;

            if (!ensure_cap(&out, &cap, need)) {
                free(out);
                free(esc_title);
                free(json);
                return 1;
            }
            memcpy(out + pos, sep, sep_len); pos += sep_len;
            memcpy(out + pos, p1, p1_len); pos += p1_len;
            memcpy(out + pos, esc_title, esc_len); pos += esc_len;
            memcpy(out + pos, p2, p2_len); pos += p2_len;
            memcpy(out + pos, done_str, done_len); pos += done_len;
            out[pos++] = '}';
            out[pos] = '\0';
            found_target = 1;
            edited_done = done_val;
        } else {
            size_t obj_len = (size_t)(obj_end - obj_start);
            size_t need = pos + sep_len + obj_len + 4;
            if (!ensure_cap(&out, &cap, need)) {
                free(out);
                free(esc_title);
                free(json);
                return 1;
            }
            memcpy(out + pos, sep, sep_len);
            pos += sep_len;
            memcpy(out + pos, obj_start, obj_len);
            pos += obj_len;
            out[pos] = '\0';
        }

        cur = obj_end;
    }

    if (!found_target) {
        fprintf(stderr, "خطا: تسک شماره %ld پیدا نشد.\n", target_idx);
        free(out);
        free(esc_title);
        free(json);
        return 1;
    }

    if (!ensure_cap(&out, &cap, pos + 4)) {
        free(out);
        free(esc_title);
        free(json);
        return 1;
    }

    if (current_idx > 0) {
        out[pos++] = '\n';
    }
    out[pos++] = ']';
    out[pos++] = '\n';
    out[pos] = '\0';

    if (!write_file_atomic(path, out, pos)) {
        free(out);
        free(esc_title);
        free(json);
        return 1;
    }

    printf("تسک #%ld ویرایش شد: %s (done=%s)\n",
           target_idx, new_title, edited_done ? "true" : "false");

    free(out);
    free(esc_title);
    free(json);
    return 0;
}
