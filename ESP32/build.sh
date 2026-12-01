#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if ! command -v idf.py >/dev/null 2>&1; then
    for cand in "${IDF_PATH:-}" "$HOME/esp/esp-idf" "/opt/esp-idf"; do
        if [[ -n "$cand" && -f "$cand/export.sh" ]]; then
            # shellcheck disable=SC1090
            source "$cand/export.sh"
            break
        fi
    done
fi

if ! command -v idf.py >/dev/null 2>&1; then
    echo "ERROR: idf.py not found. Source ESP-IDF export.sh first." >&2
    exit 1
fi

if [[ -f "$PROJECT_ROOT/web/pack_assets.py" ]]; then
    python3 "$PROJECT_ROOT/web/pack_assets.py"
fi

cd "$PROJECT_ROOT"
if [[ ! -f "sdkconfig" ]]; then
    idf.py set-target esp32s3
fi
idf.py build "$@"
