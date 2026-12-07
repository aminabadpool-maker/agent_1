#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLS_DIR="$ROOT_DIR/tools"

cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_reader_c11.c"    -o "$TOOLS_DIR/task_reader_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_add_c11.c"       -o "$TOOLS_DIR/task_add_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_toggle_c11.c"    -o "$TOOLS_DIR/task_toggle_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_del_c11.c"       -o "$TOOLS_DIR/task_del_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_validator_c11.c" -o "$TOOLS_DIR/task_validator_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_clean_c11.c"     -o "$TOOLS_DIR/task_clean_c11"
cc -std=c11 -O2 -Wall -Wextra "$TOOLS_DIR/task_edit_c11.c"      -o "$TOOLS_DIR/task_edit_c11"

TMP_BASE="${TMPDIR:-$HOME/.cache}"
mkdir -p "$TMP_BASE"
TMP_JSON="$(mktemp "$TMP_BASE/agent1_c11_suite.XXXXXX.json")"
trap 'rm -f "$TMP_JSON"' EXIT

printf '[\n  {"title": "تسک اول", "done": false}\n]\n' > "$TMP_JSON"

"$TOOLS_DIR/task_add_c11" "$TMP_JSON" "تسک دوم"
"$TOOLS_DIR/task_add_c11" "$TMP_JSON" "تسک سوم" true
"$TOOLS_DIR/task_toggle_c11" "$TMP_JSON" 1 true
"$TOOLS_DIR/task_del_c11" "$TMP_JSON" 2
"$TOOLS_DIR/task_validator_c11" "$TMP_JSON" >/dev/null

ALL_CNT="$("$TOOLS_DIR/task_reader_c11" --count "$TMP_JSON")"
DONE_CNT="$("$TOOLS_DIR/task_reader_c11" --done --count "$TMP_JSON")"
TODO_CNT="$("$TOOLS_DIR/task_reader_c11" --todo --count "$TMP_JSON")"

[ "$ALL_CNT" = "2" ]
[ "$DONE_CNT" = "2" ]
[ "$TODO_CNT" = "0" ]

"$TOOLS_DIR/task_reader_c11" "$TMP_JSON" >/dev/null

# تست جستجو و --ignore-case
SEARCH_OUT="$("$TOOLS_DIR/task_reader_c11" --search "سوم" "$TMP_JSON")"
echo "$SEARCH_OUT" | grep -q "تسک سوم"
! echo "$SEARCH_OUT" | grep -q "تسک اول"

ICASE_CNT="$(AGENT1_TASKS_FILE="$TMP_JSON" "$ROOT_DIR/agent1" add "BareMetal Core" false >/dev/null && "$TOOLS_DIR/task_reader_c11" --search "baremetal" --ignore-case --count "$TMP_JSON")"
[ "$ICASE_CNT" = "1" ]

# تست افزودن دسته‌ای batch و پاک‌سازی clean
printf "true|کار انجام‌شده دسته‌ای\nfalse|کار باقیمانده دسته‌ای\n" | AGENT1_TASKS_FILE="$TMP_JSON" "$ROOT_DIR/agent1" batch >/dev/null
"$TOOLS_DIR/task_validator_c11" "$TMP_JSON" >/dev/null
[ "$("$TOOLS_DIR/task_reader_c11" --count "$TMP_JSON")" = "5" ]

AGENT1_TASKS_FILE="$TMP_JSON" "$ROOT_DIR/agent1" clean >/dev/null
"$TOOLS_DIR/task_validator_c11" "$TMP_JSON" >/dev/null
[ "$("$TOOLS_DIR/task_reader_c11" --done --count "$TMP_JSON")" = "0" ]
[ "$("$TOOLS_DIR/task_reader_c11" --todo --count "$TMP_JSON")" = "2" ]

# تست ویرایش عنوان تسک edit
AGENT1_TASKS_FILE="$TMP_JSON" "$ROOT_DIR/agent1" edit 1 "تسک اول ویرایش‌شده" >/dev/null
"$TOOLS_DIR/task_validator_c11" "$TMP_JSON" >/dev/null
"$TOOLS_DIR/task_reader_c11" --search "ویرایش‌شده" "$TMP_JSON" | grep -q "تسک اول ویرایش‌شده"

# تست اولویت اختیاری و نگارش اتمی
AGENT1_TASKS_FILE="$TMP_JSON" "$ROOT_DIR/agent1" add "تسک بحرانی هسته" false high >/dev/null
"$TOOLS_DIR/task_validator_c11" "$TMP_JSON" >/dev/null
[ "$("$TOOLS_DIR/task_reader_c11" --priority high --count "$TMP_JSON")" = "1" ]

# تست موارد خطا
if "$TOOLS_DIR/task_validator_c11" /nonexistent/path/tasks.json >/dev/null 2>&1; then
    echo "❌ خطا: انتظار خطا برای فایل ناموجود بود."
    exit 1
fi

BAD_JSON="$(mktemp "$TMP_BASE/agent1_bad.XXXXXX.json")"
printf '{"not_an_array": true}\n' > "$BAD_JSON"
if "$TOOLS_DIR/task_validator_c11" "$BAD_JSON" >/dev/null 2>&1; then
    rm -f "$BAD_JSON"
    echo "❌ خطا: انتظار خطا برای JSON نامعتبر بود."
    exit 1
fi
rm -f "$BAD_JSON"

if "$TOOLS_DIR/task_reader_c11" --search "$TMP_JSON" >/dev/null 2>&1; then
    echo "❌ خطا: --search بدون مقدار باید رد می‌شد."
    exit 1
fi

echo "✅ مجموعه تست یکپارچه، batch، --ignore-case، clean و تست‌های خطا موفق بود (باقیمانده پس از clean: 2)."
