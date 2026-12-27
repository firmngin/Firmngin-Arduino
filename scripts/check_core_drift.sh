#!/usr/bin/env bash
# Core drift gate: fail when this port's src/ no longer matches the core repo.
#
# CI runs this against a checkout of firmngin-esp-idf. Locally it reads the
# sibling checkout (or $CORE_REPO). A red run means someone edited port src/
# directly instead of fixing the core, or forgot to run scripts/sync_core.sh.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CORE="${1:-${CORE_REPO:-$ROOT/../firmngin-esp-idf}}"

die() { printf '\n[error] %s\n' "$*" >&2; exit 1; }

[ -d "$CORE/src" ] || die "no core checkout at $CORE (pass the path as \$1)"

PORT_ONLY=(esp_websocket_client_vendored.c esp_websocket_client_vendored.h keys.h.template)
EXCLUDES=()
for f in "${PORT_ONLY[@]}"; do
    EXCLUDES+=(--exclude "$f")
done

echo "Comparing src/ against core at $CORE"
if ! diff -rq "${EXCLUDES[@]}" --exclude 'library.json' --exclude '.DS_Store' \
    "$CORE/src" "$ROOT/src"; then
    printf '\n[error] port src/ drifted from core.\n' >&2
    printf 'Fix the core, then run scripts/sync_core.sh.\n' >&2
    exit 1
fi

echo "OK: src/ matches core."
