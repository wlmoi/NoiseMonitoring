#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT="${1:-}"
BAUD="${2:-921600}"

if ! command -v idf.py >/dev/null 2>&1; then
    for cand in "${IDF_PATH:-}" "$HOME/esp/esp-idf" "/opt/esp-idf"; do
        if [[ -n "$cand" && -f "$cand/export.sh" ]]; then
            # shellcheck disable=SC1090
            source "$cand/export.sh"
            break
        fi
    done
fi

cd "$PROJECT_ROOT"
if [[ -n "$PORT" ]]; then
    idf.py -p "$PORT" -b "$BAUD" flash monitor
else
    idf.py -b "$BAUD" flash monitor
fi
