#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

SRC_MP4="/sdcard/Pictures/GeminiTank/story_reels/gemini_tank_reels_thanks_google.mp4"
if [ ! -f "$SRC_MP4" ]; then
    SRC_MP4="renders/gemini_tank_promo/gemini_tank_reels_thanks_google.mp4"
fi

OUT_MP4="renders/gemini_tank_promo/gemini_tank_reels_6s_smooth_thanks_google.mp4"
SD_MP4="/sdcard/Pictures/GeminiTank/story_reels/gemini_tank_reels_6s_smooth_thanks_google.mp4"

mkdir -p "$(dirname "$OUT_MP4")" "/sdcard/Pictures/GeminiTank/story_reels"

if command -v ffmpeg >/dev/null 2>&1; then
    ffmpeg -y -stream_loop 2 -i "$SRC_MP4" -t 6 \
        -vf "scale=1080:1920:flags=lanczos,minterpolate=fps=24:mi_mode=mci:mc_mode=aobmc:me_mode=bidir:vsbmc=1,format=yuv420p" \
        -c:v libx264 -preset medium -crf 18 -pix_fmt yuv420p -movflags +faststart \
        "$OUT_MP4"
    cp "$OUT_MP4" "$SD_MP4"
    echo "[SMOOTH_6S_READY] file=$SD_MP4 duration=6s fps=24 credit=Thanks Google"
else
    echo "ffmpeg not found. Install it in Termux with: pkg install ffmpeg"
fi
