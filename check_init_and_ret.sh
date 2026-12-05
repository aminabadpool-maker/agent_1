#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"
sed -n '1,130p' toy_sculpt.c
