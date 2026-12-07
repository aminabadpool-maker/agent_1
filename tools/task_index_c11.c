#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/*
 * ماژول ایندکس سریع برای agent_1:
 * از روی فایل JSON یک فایل ایندکس خطی سبک می‌سازد تا شمارش و بررسی سریع‌تر شود.
 * اگر فایل JSON نسبت به ایندکس تغییر کرده باشد، ایندکس را بازسازی می‌کند.
 */

static char *slurp_file(const char *path, size_t *out_len) {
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

static int atomic_write_str(const char *path, const char *data, size_t len) {
    size_t plen = strlen(path);
    char *tmp = malloc(plen + 32);
    if (!tmp) return 0;
    snprintf(tmp, plen + 32, "%s.idxtmp.%ld.%d", path, (long)getpid(), rand());

    FILE *fp = fopen(tmp, "wb");
    if (!fp) {
        free(tmp);
        return 0;
    }
    size_t w = fwrite(data, 1, len, fp);
    int ok = (w == len && fflush(fp) == 0 && fclose(fp) == 0);
    if (!ok) {
        unlink(tmp);
        free(tmp);
        return 0;
    }
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        free(tmp);
        return 0;
    }
    free(tmp);
    return 1;
}

/* شمارش سریع آبجکت‌های top-level با پیمایش یک‌باره بدون تخصیص اضافی */
static size_t count_json_tasks(const char *json) {
    size_t count = 0;
    int in_string = 0;
    int depth = 0;
    for (size_t i = 0; json[i] != '\0'; i++) {
        char c = json[i];
        if (in_string) {
            if (c == '\\' && json[i + 1] != '\0') {
                i++;
            } else if (c == '"') {
                in_string = 0;
            }
            continue;
        }
        if (c == '"') {
            in_string = 1;
        } else if (c == '{') {
            if (depth == 1) count++;
            depth++;
        } else if (c == '}') {
            if (depth > 0) depth--;
        }
    }
    return count;
}

static int build_index(const char *json_path, const char *idx_path) {
    struct stat st;
    if (stat(json_path, &st) != 0) return 0;

    size_t jlen = 0;
    char *json = slurp_file(json_path, &jlen);
    if (!json) return 0;

    size_t total = count_json_tasks(json);
    free(json);

    char meta[256];
    int mlen = snprintf(
        meta,
        sizeof(meta),
        "v=1\nsize=%lld\nmtime=%lld\ntotal=%zu\n",
        (long long)st.st_size,
        (long long)st.st_mtime,
        total
    );
    if (mlen <= 0 || (size_t)mlen >= sizeof(meta)) return 0;
    return atomic_write_str(idx_path, meta, (size_t)mlen);
}

static int index_is_fresh(const char *json_path, const char *idx_path, size_t *out_total) {
    struct stat jst, ist;
    if (stat(json_path, &jst) != 0 || stat(idx_path, &ist) != 0) return 0;

    FILE *fp = fopen(idx_path, "rb");
    if (!fp) return 0;

    long long r_size = -1, r_mtime = -1;
    size_t r_total = 0;
    int ok = (fscanf(fp, "v=1\nsize=%lld\nmtime=%lld\ntotal=%zu\n", &r_size, &r_mtime, &r_total) == 3);
    fclose(fp);

    if (!ok) return 0;
    if (r_size != (long long)jst.st_size || r_mtime != (long long)jst.st_mtime) return 0;
    if (out_total) *out_total = r_total;
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <json_file> <idx_file> [--count]\n", argv[0]);
        return 2;
    }
    const char *json_path = argv[1];
    const char *idx_path  = argv[2];
    int print_count = (argc >= 4 && strcmp(argv[3], "--count") == 0);

    size_t total = 0;
    if (!index_is_fresh(json_path, idx_path, &total)) {
        if (!build_index(json_path, idx_path)) {
            fprintf(stderr, "خطا در ساخت ایندکس.\n");
            return 1;
        }
        if (!index_is_fresh(json_path, idx_path, &total)) {
            fprintf(stderr, "خطا در خواندن ایندکس تازه.\n");
            return 1;
        }
    }

    if (print_count) {
        printf("%zu\n", total);
    }
    return 0;
}
