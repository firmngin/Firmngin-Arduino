#!/usr/bin/env bash
# Pull the Firmngin core into this Arduino port.
#
# The core lives in its own repository (ESP-IDF component) and owns src/. This
# port mirrors it verbatim so Arduino IDE, which only compiles src/, still finds
# every file. The two vendored esp_websocket_client files are port-only and are
# never touched: they bridge Arduino core 3.x, which stopped bundling the IDF
# component.
#
# Usage:
#   scripts/sync_core.sh [path-to-core-repo]
#   CORE_REPO=/path/to/firmngin-esp-idf scripts/sync_core.sh
#
# Defaults to the sibling checkout ../firmngin-esp-idf. Review the printed diff
# before committing: a sync is a deliberate act, not a background task.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CORE="${1:-${CORE_REPO:-$ROOT/../firmngin-esp-idf}}"

die() { printf '\n[error] %s\n' "$*" >&2; exit 1; }

[ -d "$CORE/src" ] || die "no core checkout at $CORE (pass the path as \$1)"

CORE_VERSION="$(tr -d '[:space:]' < "$CORE/VERSION")"
PORT_VERSION="$(tr -d '[:space:]' < "$ROOT/VERSION")"
[ "$CORE_VERSION" = "$PORT_VERSION" ] || printf '[warn] version skew: core %s, port %s\n' "$CORE_VERSION" "$PORT_VERSION"

PORT_ONLY=(esp_websocket_client_vendored.c esp_websocket_client_vendored.h keys.h.template)
EXCLUDES=()
for f in "${PORT_ONLY[@]}"; do
    EXCLUDES+=(--exclude "$f")
done

echo "Syncing core $CORE_VERSION from $CORE"
rsync -a --delete "${EXCLUDES[@]}" \
    --include '*.h' --include '*.cpp' --include '*.c' \
    --exclude 'library.json' \
    --exclude '*' \
    "$CORE/src/" "$ROOT/src/"

# Native tests are core-owned too; the port only adds its own build config.
rsync -a --delete \
    --exclude '.pio' --exclude '.cache' --exclude '__pycache__' \
    --exclude 'compile_commands.json' --exclude '*.o' \
    --exclude 'platformio.ini' \
    "$CORE/test/native/" "$ROOT/test/native/"

echo "Diff after sync:"
git -C "$ROOT" --no-pager diff --stat -- src test/native || true
