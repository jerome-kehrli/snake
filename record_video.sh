#!/usr/bin/env bash
# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  Records a video of the auto-pilot playing, ready for YouTube:
#
#     ./record_video.sh                          30 minutes, 1080p, chase camera
#     ./record_video.sh --duration 10m --resolution 4k --camera classic
#     ./record_video.sh --output ~/Videos/snake.mp4 -- --map 3d --weather snow
#
#  Nothing shows on the screen and nothing plays in the speakers: the game
#  draws on the GPU into memory, and mixes its sound without a sound device.
#  The game runs in exact steps of 1/60 s, whatever the time each frame takes
#  to draw and encode, so the video is perfectly smooth at 60 frames/s.
#
#  The duration is not strict: once it has passed, the video ends at the
#  snake's next crash (a moment after it, to see it). Ctrl+C ends it at once,
#  and the video is still a good file.
#
#  Video: H.264 High, 4:2:0, BT.709, 60 fps. Sound: AAC 48 kHz stereo,
#  320 kb/s. MP4, its index at the front (YouTube's recommended settings).
# =============================================================================

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
GAME="$ROOT/build/linux-release/bin/snake"

DURATION=30m
RESOLUTION=1080p
CAMERA=chase
OUTPUT=""
ENCODER=x264
QUALITY=18
PRESET=veryfast
SEED=""
EXTRA=()

usage() {
    cat <<'EOF'
Snake - record a video of the auto-pilot

  ./record_video.sh [options] [-- game options]

  --duration D      how long, at least: 90s, 45m, 1h30m or seconds (30m); then
                    the video ends at the snake's next crash
  --resolution R    720p, 1080p, 1440p, 4k, or WxH (1080p)
  --camera C        chase, classic, top or head (chase)
  --output FILE     the video file (./video-N.mp4, the first N free)
  --encoder E       x264 (the CPU: the smallest files) or gpu (the graphics
                    card's encoder: about 20 % faster, files about 60 % larger)
                    (x264)
  --quality Q       0 (lossless) .. 51; 18 is visually lossless (18)
  --preset P        x264 speed: ultrafast .. veryslow; slower makes smaller
                    files, not better pictures (veryfast)
  --seed N          the same game again (random by default)

  After --, options for the game itself, for example:
    -- --map 3d --board 24 --weather snow --season winter --species viper
  (see: build/linux-release/bin/snake --help)

Needs ffmpeg (Debian / Ubuntu: sudo apt-get install ffmpeg).
EOF
}

die() { printf 'record_video: %s\n' "$1" >&2; exit 1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --duration) DURATION="${2:?--duration needs a value}"; shift ;;
        --resolution) RESOLUTION="${2:?--resolution needs a value}"; shift ;;
        --camera) CAMERA="${2:?--camera needs a value}"; shift ;;
        --output) OUTPUT="${2:?--output needs a value}"; shift ;;
        --encoder) ENCODER="${2:?--encoder needs a value}"; shift ;;
        --quality) QUALITY="${2:?--quality needs a value}"; shift ;;
        --preset) PRESET="${2:?--preset needs a value}"; shift ;;
        --seed) SEED="${2:?--seed needs a value}"; shift ;;
        -h|--help) usage; exit 0 ;;
        --) shift; EXTRA=("$@"); break ;;
        *) usage >&2; die "unknown option: $1" ;;
    esac
    shift
done

# --- the values ----------------------------------------------------------------
seconds() {   # 90s, 45m, 1h30m, 1h, 600 -> seconds
    local v="$1" total=0 n
    [[ "$v" =~ ^[0-9]+$ ]] && { echo "$v"; return; }
    [[ "$v" =~ ^([0-9]+h)?([0-9]+m)?([0-9]+s)?$ ]] || die "invalid duration: $v (examples: 90s, 45m, 1h30m)"
    for part in "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}" "${BASH_REMATCH[3]}"; do
        [ -z "$part" ] && continue
        n="${part%?}"
        case "$part" in *h) total=$((total + n * 3600)) ;; *m) total=$((total + n * 60)) ;; *s) total=$((total + n)) ;; esac
    done
    [ "$total" -gt 0 ] || die "invalid duration: $v"
    echo "$total"
}
SECONDS_ASKED="$(seconds "$DURATION")"

case "$RESOLUTION" in
    720p) SIZE=1280x720 ;;
    1080p) SIZE=1920x1080 ;;
    1440p) SIZE=2560x1440 ;;
    4k|2160p) SIZE=3840x2160 ;;
    *x*) SIZE="$RESOLUTION" ;;
    *) die "invalid resolution: $RESOLUTION (720p, 1080p, 1440p, 4k or WxH)" ;;
esac

case "$CAMERA" in chase|classic|top|head) ;; *) die "invalid camera: $CAMERA (chase, classic, top or head)" ;; esac
case "$ENCODER" in x264) GAME_ENCODER=x264 ;; gpu|vaapi) GAME_ENCODER=vaapi ;; *) die "invalid encoder: $ENCODER (x264 or gpu)" ;; esac

if [ -z "$OUTPUT" ]; then
    n=1
    while [ -e "video-$n.mp4" ]; do n=$((n + 1)); done
    OUTPUT="$PWD/video-$n.mp4"
fi
mkdir -p "$(dirname "$OUTPUT")"
[ -z "$SEED" ] && SEED=$(( (RANDOM << 15) | RANDOM ))

# --- what it needs ---------------------------------------------------------------
command -v ffmpeg >/dev/null 2>&1 || die "ffmpeg is needed: sudo apt-get install ffmpeg (or your distribution's package)"
if [ ! -x "$GAME" ]; then
    echo "The game is not built yet: building it (./snakew compile --linux)..."
    "$ROOT/snakew" compile --linux >/dev/null || die "the build failed: run ./snakew compile --linux to see why"
fi

# --- recording ---------------------------------------------------------------------
printf 'Recording %s (at least %s, then until the next crash), %s, %s camera, seed %s\n' \
    "$OUTPUT" "$DURATION" "$SIZE" "$CAMERA" "$SEED"
echo "Nothing shows on the screen and nothing plays: this takes a while. Ctrl+C ends the video there."
exec "$GAME" --no-settings --mode auto --seed "$SEED" --size "$SIZE" --camera "$CAMERA" --quality high \
    --record "$OUTPUT" --duration "$SECONDS_ASKED" --encoder "$GAME_ENCODER" --crf "$QUALITY" --preset "$PRESET" \
    ${EXTRA[@]+"${EXTRA[@]}"}
