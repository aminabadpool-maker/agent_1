#!/usr/bin/env bash
set -u

REPO_ROOT="${HOME}/agent_1"
LATHE_DIR="${REPO_ROOT}/src/lathe"
TMP_BIN_DIR="${TMPDIR:-${HOME}/.tmp}/agent1_final_check"
LOG_FILE="${1:-${REPO_ROOT}/final_release_check.log}"
FAILURES=0

mkdir -p "$TMP_BIN_DIR"

{
  echo "=========================================="
  echo "AGENT_1 FINAL RELEASE READINESS CHECK"
  echo "Date: $(date)"
  echo "=========================================="
  echo ""

  echo "--- 1. REPO ROOT & GIT STATUS ---"
  cd "$REPO_ROOT" || { echo "FAIL: cannot cd to $REPO_ROOT"; exit 1; }
  pwd
  git rev-parse --abbrev-ref HEAD 2>&1 || true
  git log -n 3 --oneline 2>&1 || true

  DIRTY=$(git status --porcelain 2>&1 || true)
  if [ -z "$DIRTY" ]; then
    echo "PASS: Working tree is completely clean."
  else
    echo "FAIL: Uncommitted or untracked changes detected:"
    echo "$DIRTY"
    FAILURES=$((FAILURES + 1))
  fi
  echo ""

  echo "--- 2. SYNC WITH origin/main ---"
  git fetch origin main 2>&1 || true
  LOCAL_SHA=$(git rev-parse HEAD 2>/dev/null || echo "")
  REMOTE_SHA=$(git rev-parse origin/main 2>/dev/null || echo "")
  if [ -n "$LOCAL_SHA" ] && [ "$LOCAL_SHA" = "$REMOTE_SHA" ]; then
    echo "PASS: HEAD ($LOCAL_SHA) matches origin/main."
  else
    echo "WARN: HEAD ($LOCAL_SHA) differs from origin/main ($REMOTE_SHA)."
  fi
  echo ""

  echo "--- 3. TEMP / BACKUP / STRAY ARTIFACT SCAN ---"
  STRAY=$(find "$REPO_ROOT" -maxdepth 4 \
    \( -name '*.bak*' -o -name '*.tmp' -o -name '*.o' \) \
    -not -path '*/.git/*' 2>/dev/null || true)
  if [ -z "$STRAY" ]; then
    echo "PASS: No stray .bak*, .tmp, or .o files in repo."
  else
    echo "FAIL: Stray files found:"
    echo "$STRAY"
    FAILURES=$((FAILURES + 1))
  fi
  echo ""

  echo "--- 4. CORE TEST SUITE (./tests/run_all_tests.sh) ---"
  if [ -x "$REPO_ROOT/tests/run_all_tests.sh" ]; then
    if "$REPO_ROOT/tests/run_all_tests.sh" 2>&1 | tail -n 15; then
      echo "PASS: run_all_tests.sh completed."
    else
      echo "FAIL: run_all_tests.sh returned non-zero."
      FAILURES=$((FAILURES + 1))
    fi
  else
    echo "WARN: tests/run_all_tests.sh not executable or missing."
  fi
  echo ""

  echo "--- 5. LATHE POOL + AA=1 SANITIZER CHECK ---"
  if [ -x "$LATHE_DIR/stress_test_pool.sh" ]; then
    if "$LATHE_DIR/stress_test_pool.sh" 2>&1 | tail -n 10; then
      echo "PASS: stress_test_pool.sh passed."
    else
      echo "FAIL: stress_test_pool.sh failed."
      FAILURES=$((FAILURES + 1))
    fi
  fi

  if [ -f "$LATHE_DIR/fabric_render.c" ]; then
    AA_BIN="$TMP_BIN_DIR/fabric_render_aa"
    if gcc -std=c11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer \
      "$LATHE_DIR/fabric_render.c" -lm -lpthread -o "$AA_BIN" 2>&1 && \
      "$AA_BIN" --aa-mode 1 --threads 4 --frames 2 2>&1; then
      echo "PASS: fabric_render.c --aa-mode 1 ASan/UBSan check passed."
    else
      echo "FAIL: fabric_render.c --aa-mode 1 check failed."
      FAILURES=$((FAILURES + 1))
    fi
    rm -f "$AA_BIN"
  fi
  echo ""

  echo "=========================================="
  echo "SUMMARY: FAILURES=$FAILURES"
  echo "=========================================="
} > "$LOG_FILE" 2>&1

rm -rf "$TMP_BIN_DIR"
tail -n 20 "$LOG_FILE"
