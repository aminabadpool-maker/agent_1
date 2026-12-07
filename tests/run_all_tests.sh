#!/usr/bin/env bash
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP_OUT="${TMPDIR:-.}/agent1_run_all_$$"
mkdir -p "$TMP_OUT"
trap 'rm -rf "$TMP_OUT"' EXIT

echo "=== [1/3] Running tests/stress_agent1.sh ==="
"$REPO_ROOT/tests/stress_agent1.sh"

echo "=== [2/3] Strict C11 check on sculpt_ext ==="
if [ -d "$REPO_ROOT/sculpt_ext" ]; then
  cc -std=c11 -Wall -Wextra -Werror -O2 \
    "$REPO_ROOT/sculpt_ext/test_sculpt_ext.c" \
    "$REPO_ROOT/sculpt_ext/sculpt_xform_ext.c" \
    "$REPO_ROOT/sculpt_ext/sculpt_history_stack.c" \
    -lm -o "$TMP_OUT/test_sculpt_ext"
  (cd "$TMP_OUT" && ./test_sculpt_ext)

  cc -std=c11 -Wall -Wextra -Werror -O2 \
    "$REPO_ROOT/sculpt_ext/stress_sculpt_ext.c" \
    "$REPO_ROOT/sculpt_ext/sculpt_xform_ext.c" \
    "$REPO_ROOT/sculpt_ext/sculpt_history_stack.c" \
    -lm -o "$TMP_OUT/stress_sculpt_ext"
  (cd "$TMP_OUT" && ./stress_sculpt_ext)
fi

echo "=== [3/3] Strict C11 syntax check on safety_guard ==="
if [ -f "$REPO_ROOT/src/safety_guard/guard_limits.c" ]; then
  cc -std=c11 -Wall -Wextra -Werror -fsyntax-only \
    -I"$REPO_ROOT/src/safety_guard" \
    "$REPO_ROOT/src/safety_guard/guard_limits.c"
fi

echo "ALL_CORE_CHECKS_PASSED"
