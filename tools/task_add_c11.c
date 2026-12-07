#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
    FILE *fp = fopen(path, "wb");
    if (!fp) { perror("fopen(write)"); return 0; }
    size_t w = fwrite(data, 1, len, fp);
    fclose(fp);
    return w == len;
}

static void print_json_escaped(FILE *out, const char *s) {
    for (const char *p = s; *p != '\0'; p++) {
        if (*p == '"' || *p == '\\') { fputc('\\', out); fputc(*p, out); }
        else if (*p == '\n') fputs("\\n", out);
        else if (*p == '\r') fputs("\\r", out);
        else if (*p == '\t') fputs("\\t", out);
        else fputc(*p, out);
    }
}

int main(int argc, char **argv) {
    if (argc < 3 || argc > 4) {
        fprintf(stderr, "استفاده: %s <مسیر_json> <عنوان> [true|false]\n", argv[0]);
        return 1;
    }
    const char *path = argv[1], *title = argv[2], *done_str = "false";
    if (title[0] == '\0') { fprintf(stderr, "خطا: عنوان خالی است.\n"); return 1; }
    if (argc == 4) {
        if (strcmp(argv[3], "true") == 0) done_str = "true";
        else if (strcmp(argv[3], "false") == 0) done_str = "false";
        else { fprintf(stderr, "خطا: مقدار سوم true یا false باشد.\n"); return 1; }
    }
    size_t len = 0;
    char *json = read_file_all(path, &len);
    if (!json) return 1;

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
        if (!json) return 1;
        strcpy(json, "[]");
        len = 2;
    }

    const char *last_bracket = strrchr(json, ']');
    if (!last_bracket) { fprintf(stderr, "خطا: ']' پیدا نشد.\n"); free(json); return 1; }
    int has_items = 0;
    for (const char *p = json; p < last_bracket; p++) {
        if (*p == '{') { has_items = 1; break; }
    }
    size_t prefix_len = (size_t)(last_bracket - json);
    FILE *mem = tmpfile();
    if (!mem) { perror("tmpfile"); free(json); return 1; }
    fwrite(json, 1, prefix_len, mem);
    fputs(has_items ? ",\n  {\"title\": \"" : "\n  {\"title\": \"", mem);
    print_json_escaped(mem, title);
    fprintf(mem, "\", \"done\": %s}\n]\n", done_str);
    long out_sz_l = ftell(mem);
    if (out_sz_l <= 0) { fclose(mem); free(json); return 1; }
    size_t out_sz = (size_t)out_sz_l;
    rewind(mem);
    char *out_buf = malloc(out_sz);
    if (!out_buf || fread(out_buf, 1, out_sz, mem) != out_sz) {
        free(out_buf); fclose(mem); free(json); return 1;
    }
    int ok = write_file_all(path, out_buf, out_sz);
    free(out_buf); fclose(mem); free(json);
    if (!ok) return 1;
    printf("تسک جدید اضافه شد: %s (done=%s)\n", title, done_str);
    return 0;
}
