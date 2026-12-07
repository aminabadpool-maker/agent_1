#!/usr/bin/env bash
set -euo pipefail

FLAGS=(-std=c11 -O2 -Wall -Wextra)
cc "${FLAGS[@]}" tools/task_reader_c11.c    -o tools/task_reader_c11
cc "${FLAGS[@]}" tools/task_validator_c11.c -o tools/task_validator_c11
cc "${FLAGS[@]}" tools/task_toggle_c11.c    -o tools/task_toggle_c11
cc "${FLAGS[@]}" tools/task_add_c11.c       -o tools/task_add_c11
cc "${FLAGS[@]}" tools/task_del_c11.c       -o tools/task_del_c11

TMP_BASE="${TMPDIR:-$HOME/.cache}"
mkdir -p "$TMP_BASE"
TMP_JSON="$(mktemp "$TMP_BASE/agent1_c11_suite.XXXXXX.json")"
TMP_BAD="$(mktemp "$TMP_BASE/agent1_c11_bad.XXXXXX.json")"
trap 'rm -f "$TMP_JSON" "$TMP_BAD"' EXIT

printf '[\n  {"title": "تسک اول", "done": false}\n]\n' > "$TMP_JSON"
./tools/task_add_c11 "$TMP_JSON" "تسک دوم"
./tools/task_add_c11 "$TMP_JSON" "تسک سوم" true
./tools/task_toggle_c11 "$TMP_JSON" 1 true
./tools/task_del_c11 "$TMP_JSON" 2
./tools/task_validator_c11 "$TMP_JSON"
./tools/task_reader_c11 "$TMP_JSON"

TOTAL=$(./tools/task_reader_c11 --count "$TMP_JSON")
DONE_CNT=$(./tools/task_reader_c11 --done --count "$TMP_JSON")
TODO_CNT=$(./tools/task_reader_c11 --todo --count "$TMP_JSON")
[ "$TOTAL" = "2" ] && [ "$DONE_CNT" = "2" ] && [ "$TODO_CNT" = "0" ]

if ./tools/task_del_c11 "$TMP_JSON" 99 >/dev/null 2>&1; then
    echo "❌ خطا: حذف شماره نامعتبر (99) باید رد می‌شد!"
    exit 1
fi

if ./tools/task_del_c11 "$TMP_JSON" 0 >/dev/null 2>&1; then
    echo "❌ خطا: حذف شماره صفر باید رد می‌شد!"
    exit 1
fi

printf '[\n  {"title": "تسک بدون done"}\n]\n' > "$TMP_BAD"
if ./tools/task_validator_c11 "$TMP_BAD" >/dev/null 2>&1; then
    echo "❌ خطا: فایل خراب باید رد می‌شد!"
    exit 1
fi

# --- search tests ---
SEARCH_OUT="$(./tools/task_reader_c11 --search "سوم" "$TMP_JSON")"
echo "$SEARCH_OUT" | grep -q "تسک سوم"
! echo "$SEARCH_OUT" | grep -q "تسک اول"

EMPTY_SEARCH_CNT="$(./tools/task_reader_c11 --search "وجود_ندارد_ابدا" --count "$TMP_JSON")"
[ "$EMPTY_SEARCH_CNT" = "0" ]

if ./tools/task_reader_c11 --search "$TMP_JSON" >/dev/null 2>&1; then
    echo "❌ خطا: --search بدون مقدار باید رد می‌شد!"
    exit 1
fi

echo "✅ مجموعه تست یکپارچه و تست‌های خطا موفق بود (کل: $TOTAL | انجام‌شده: $DONE_CNT | باقیمانده: $TODO_CNT)."
