#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$REPO_DIR"

now_ms() {
    local ns
    ns=$(date +%s%N 2>/dev/null || true)
    if [[ "$ns" =~ ^[0-9]+$ ]] && [ "${#ns}" -gt 6 ]; then
        echo $(( ns / 1000000 ))
    else
        echo $(( $(date +%s) * 1000 ))
    fi
}

make_long_title() {
    if command -v python3 >/dev/null 2>&1; then
        python3 -c 'print("کرنل_برمتال_" + ("ا" * 4000) + "_پایان")'
    else
        awk 'BEGIN {
            printf "کرنل_برمتال_"
            for (i = 1; i <= 4000; i++) printf "ا"
            printf "_پایان\n"
        }'
    fi
}

make all >/dev/null

TMP_BASE="${TMPDIR:-$HOME/.cache}"
mkdir -p "$TMP_BASE"
STRESS_JSON="$(mktemp "$TMP_BASE/agent1_isolated_stress.XXXXXX.json")"
trap 'rm -f "$STRESS_JSON" "${STRESS_JSON}".*' EXIT

echo "=== ۱. تست عنوان طولانی و کاراکترهای خاص / هم‌ارزی فارسی-عربی ==="
LONG_TITLE="$(make_long_title)"
SPECIAL_TITLE='تسک خاص: "نقل‌قول" \ بک‌اسلش / اسلش @ # $ % & * ( ) [ ] { } + = ~ ` - اموزش و مساله یئک'

AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 add "$LONG_TITLE" false high >/dev/null
AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 add "$SPECIAL_TITLE" false normal >/dev/null

MATCH_LONG=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --search "کرنل_برمتال_" --count)
MATCH_SPEC=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --search "آموزش" --count)

[ "$MATCH_LONG" -ge 1 ]
[ "$MATCH_SPEC" -ge 1 ]
AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 check >/dev/null

echo "  • طول عنوان طولانی : ${#LONG_TITLE} کاراکتر (نتیجه: $MATCH_LONG)"
echo "  • جستجوی نرمال‌شده : $MATCH_SPEC نتیجه"

echo ""
echo "=== ۲. تزریق ۵۰۰۰ تسک و سنجش زمان شمارش و جستجو ==="
T_INJ0=$(now_ms)
awk 'BEGIN {
    for (i = 1; i <= 5000; i++) {
        printf "false|%s|تسک بهینه‌سازی اموزش و مساله ویدئو شماره %d\n", (i % 3 == 0 ? "high" : (i % 2 == 0 ? "normal" : "low")), i
    }
}' | AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 batch >/dev/null
T_INJ1=$(now_ms)

T_Q0=$(now_ms)
CNT_ALL=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --count)
CNT_SEARCH=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --search "آموزش" --priority high --count)
T_Q1=$(now_ms)

[ "$CNT_ALL" -ge 5002 ]
[ "$CNT_SEARCH" -ge 1666 ]
AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 check >/dev/null

echo "  • زمان تزریق ۵۰۰۰ تسک          : $((T_INJ1 - T_INJ0)) ms"
echo "  • تعداد کل تسک‌ها              : $CNT_ALL"
echo "  • تعداد نتایج جستجو + high      : $CNT_SEARCH"
echo "  • زمان کل شمارش + جستجو + فیلتر : $((T_Q1 - T_Q0)) ms"

echo ""
echo "=== ۳. تست فشار عملیات toggle، edit و del روی تسک‌های زیاد ==="
SAMPLE_IDS=(1 50 250 1000 2500 4000 4999)

T_TOG0=$(now_ms)
for id in "${SAMPLE_IDS[@]}"; do
    AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 toggle "$id" >/dev/null
done
T_TOG1=$(now_ms)
CNT_DONE=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --done --count)
[ "$CNT_DONE" -ge "${#SAMPLE_IDS[@]}" ]

T_EDIT0=$(now_ms)
for idx in "${!SAMPLE_IDS[@]}"; do
    id="${SAMPLE_IDS[$idx]}"
    NEW_TITLE="تسک ویرایش‌شده هسته برمتال شماره $((idx + 1)) - اموزش"
    AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 edit "$id" "$NEW_TITLE" >/dev/null
done
T_EDIT1=$(now_ms)
MATCH_EDITED=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --search "ویرایش‌شده هسته برمتال" --count)
[ "$MATCH_EDITED" -eq "${#SAMPLE_IDS[@]}" ]

T_DEL0=$(now_ms)
for (( i=${#SAMPLE_IDS[@]}-1; i>=0; i-- )); do
    id="${SAMPLE_IDS[$i]}"
    AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 del "$id" >/dev/null
done
T_DEL1=$(now_ms)

CNT_AFTER_DEL=$(AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 list --count)
EXPECTED_AFTER_DEL=$((CNT_ALL - ${#SAMPLE_IDS[@]}))
[ "$CNT_AFTER_DEL" -eq "$EXPECTED_AFTER_DEL" ]
AGENT1_TASKS_FILE="$STRESS_JSON" ./agent1 check >/dev/null

echo "  • زمان toggle روی ${#SAMPLE_IDS[@]} تسک : $((T_TOG1 - T_TOG0)) ms (تعداد انجام‌شده: $CNT_DONE)"
echo "  • زمان edit روی ${#SAMPLE_IDS[@]} تسک   : $((T_EDIT1 - T_EDIT0)) ms (نتیجه ویرایش: $MATCH_EDITED)"
echo "  • زمان del روی ${#SAMPLE_IDS[@]} تسک    : $((T_DEL1 - T_DEL0)) ms (تعداد نهایی: $CNT_AFTER_DEL)"

echo ""
echo "=== ۴. تست سلامت پایه و پاک‌سازی فایل موقت ==="
./agent1 test >/dev/null
echo "✅ تست فشار ایزوله شامل toggle، edit و del با موفقیت کامل انجام شد."
