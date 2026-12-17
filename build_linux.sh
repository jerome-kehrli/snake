#!/usr/bin/env bash
# =============================================================================
#
#  Snake - Copyright (c) 2010-2026, niceideas.ch - Jerome Kehrli
#
#  One command build for Linux:
#     ./build_linux.sh            build (Release), test, package, and offer to launch
#     ./build_linux.sh --run      build and launch
#     ./build_linux.sh --clean    rebuild from scratch
#     ./build_linux.sh --help     all the options
#
#  This is a shortcut for `./snakew install --linux` (see snakew for the
#  whole build: both platforms, phases, coverage), plus the launch.
# =============================================================================

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RUN=ask
ARGS=(install --linux)

usage() {
    cat <<EOF
Snake - Linux build

  ./build_linux.sh [--run] [--no-run] [--clean] [--debug] [--skip-tests]

  --run         launch the game after the build
  --no-run      do not offer to launch the game
  --clean       delete the build folders and build from scratch
  --debug       build the Debug configuration
  --skip-tests  do not build nor run the tests

The game ends up in dist/snake, the packages (.tar.gz, .deb) in dist/.
For the Windows version too, run ./snakew (it cross-compiles it).
EOF
}

for arg in "$@"; do
    case "$arg" in
        --run) RUN=yes ;;
        --no-run) RUN=no ;;
        --clean) "$ROOT/snakew" clean ;;
        --debug) ARGS+=(--debug) ;;
        --skip-tests) ARGS+=(--skip-tests) ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $arg"; usage; exit 2 ;;
    esac
done

"$ROOT/snakew" "${ARGS[@]}"

printf '\n  Build complete:  %s\n\n' "$ROOT/dist/snake"

if [ "$RUN" = ask ] && [ -t 0 ]; then
    read -r -p "  Launch Snake now? [Y/n] " answer || answer=n
    case "$answer" in [nN]*) RUN=no ;; *) RUN=yes ;; esac
fi
if [ "$RUN" = yes ]; then exec "$ROOT/dist/snake"; fi
