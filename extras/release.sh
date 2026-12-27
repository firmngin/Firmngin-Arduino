#!/bin/bash
# Package the Arduino library as releases/firmngin-<version>.zip and install it
# into the Arduino libraries folder.
#
# Two modes, chosen from a prompt (or MODE=release|dev):
#   release      ask for the release version, bump it in the core and this port,
#                then require: src/ matches core, core purity, version manifests,
#                native tests and an esp32dev build. A version that is already
#                tagged is refused.
#   dev          development build: no version prompt, no checks. The ZIP is
#                named <name>-<version>-dev.zip so it never replaces a release.
#
# It never commits, tags or pushes, and does not release the Python SDK.
#
# Environment (for non-interactive runs):
#   MODE=release|dev         skip the mode prompt
#   RELEASE_VERSION=x.y.z    skip the version prompt (release mode)
#   SKIP_CHECKS=1            same as MODE=dev
#   CORE_REPO=<path>         core checkout (default ../firmngin-esp-idf)
#   ARDUINO_LIBRARIES_DIR    install target (default $HOME/Documents/Arduino/libraries)
#   NO_INSTALL=1             build the ZIP only, do not install it
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
CORE_DIR="${CORE_REPO:-$ROOT_DIR/../firmngin-esp-idf}"
LIBRARY_PROPS="$ROOT_DIR/library.properties"
LIBRARY_NAME="firmngin"

die() { printf '\n[error] %s\n' "$*" >&2; exit 1; }
warn() { printf '[warn] %s\n' "$*" >&2; }
step() { printf '\n==> %s\n' "$*"; }
is_tty() { [ -t 0 ]; }
tag_exists() {
    git -C "$1" rev-parse -q --verify "refs/tags/$2" >/dev/null ||
        git -C "$1" rev-parse -q --verify "refs/tags/v$2" >/dev/null
}

[ -f "$LIBRARY_PROPS" ] || die "library.properties not found at $LIBRARY_PROPS"
VERSION="$(tr -d '[:space:]' < "$ROOT_DIR/VERSION")"
[ -n "$VERSION" ] || die "unable to read VERSION"

# ---------------------------------------------------------------------------
# Mode
# ---------------------------------------------------------------------------
MODE="${MODE:-}"
[ "${SKIP_CHECKS:-0}" = "1" ] && MODE="dev"
if [ -z "$MODE" ]; then
    if is_tty; then
        echo "${LIBRARY_NAME} (current version ${VERSION})"
        echo "  1) release      bump version, run all checks, package, install"
        echo "  2) development  skip checks, package and install current code"
        read -r -p "Choose [1]: " choice
        case "${choice:-1}" in
            1|r|release) MODE="release" ;;
            2|d|dev|development) MODE="dev" ;;
            *) die "unknown choice: $choice" ;;
        esac
    else
        die "no terminal: set MODE=release or MODE=dev"
    fi
fi
case "$MODE" in release|dev) ;; *) die "MODE must be release or dev, got: $MODE" ;; esac

# ---------------------------------------------------------------------------
# Release version (release mode)
# ---------------------------------------------------------------------------
if [ "$MODE" = "release" ]; then
    NEW_VERSION="${RELEASE_VERSION:-}"
    if [ -z "$NEW_VERSION" ]; then
        is_tty || die "no terminal: set RELEASE_VERSION=x.y.z"
        read -r -p "Release version [${VERSION}]: " NEW_VERSION
        NEW_VERSION="${NEW_VERSION:-$VERSION}"
    fi
    [[ "$NEW_VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "invalid version: $NEW_VERSION (expected x.y.z)"
    tag_exists "$ROOT_DIR" "$NEW_VERSION" && die "version $NEW_VERSION is already tagged here: choose a new version"
    tag_exists "$CORE_DIR" "$NEW_VERSION" && die "version $NEW_VERSION is already tagged in the core: choose a new version"

    if [ "$NEW_VERSION" != "$VERSION" ]; then
        if is_tty; then
            read -r -p "Bump ${VERSION} -> ${NEW_VERSION} in core and port? [y/N]: " ok
            [[ "$ok" =~ ^[Yy]$ ]] || die "aborted"
        fi
        step "Bump version ${VERSION} -> ${NEW_VERSION}"
        [ -d "$CORE_DIR/src" ] || die "no core checkout at $CORE_DIR"
        printf '%s\n' "$NEW_VERSION" > "$CORE_DIR/VERSION"
        python3 "$CORE_DIR/scripts/sync_version.py"
        "$ROOT_DIR/scripts/sync_core.sh" "$CORE_DIR" >/dev/null
        printf '%s\n' "$NEW_VERSION" > "$ROOT_DIR/VERSION"
        python3 "$ROOT_DIR/scripts/sync_version.py"
        VERSION="$NEW_VERSION"
    fi
fi

echo "Mode: ${MODE}, version ${VERSION}"

# ---------------------------------------------------------------------------
# Preflight (release mode)
# ---------------------------------------------------------------------------
if [ "$MODE" = "dev" ]; then
    warn "development mode: checks skipped, do not publish this ZIP"
else
    step "Core drift (src/ vs core)"
    "$ROOT_DIR/scripts/check_core_drift.sh" "$CORE_DIR" \
        || die "src/ differs from core. Run scripts/sync_core.sh, review the diff, then retry."

    step "Core purity"
    "$ROOT_DIR/scripts/check_idf_purity.sh"

    step "Version manifests"
    python3 "$CORE_DIR/scripts/sync_version.py" --check \
        || die "core version manifests disagree. Run scripts/sync_version.py in the core, then retry."
    python3 "$ROOT_DIR/scripts/sync_version.py" --check \
        || die "version manifests disagree. Run scripts/sync_version.py, then retry."

    step "Native tests"
    (cd "$ROOT_DIR/test/native" && pio test -e native) || die "native tests failed"

    step "Build esp32dev"
    # The example has no keys.h, so its "keys.h not found" warnings are expected:
    # keep the log quiet unless the build fails.
    BUILD_LOG="$(mktemp -t firmngin-release-build.XXXXXX)"
    if (cd "$ROOT_DIR" && pio run -s -e esp32dev) >"$BUILD_LOG" 2>&1; then
        echo "esp32dev build OK"
        rm -f "$BUILD_LOG"
    else
        tail -40 "$BUILD_LOG" >&2
        die "esp32dev build failed (full log: $BUILD_LOG)"
    fi

    if [ -n "$(git -C "$ROOT_DIR" status --porcelain -- src examples library.properties keywords.txt README.md)" ]; then
        warn "uncommitted changes in the packaged files: commit them before tagging ${VERSION}"
    fi
fi

# ---------------------------------------------------------------------------
# Package
# ---------------------------------------------------------------------------
RELEASE_OUTPUT_DIR="$ROOT_DIR/releases"
RELEASE_DIR="$RELEASE_OUTPUT_DIR/${LIBRARY_NAME}"
ZIP_SUFFIX=""
[ "$MODE" = "dev" ] && ZIP_SUFFIX="-dev"
ZIP_NAME="${LIBRARY_NAME}-${VERSION}${ZIP_SUFFIX}.zip"
ZIP_FILE="$RELEASE_OUTPUT_DIR/$ZIP_NAME"

step "Packaging"
mkdir -p "$RELEASE_OUTPUT_DIR"
rm -rf "$RELEASE_DIR"
mkdir -p "$RELEASE_DIR/src"

cp "$LIBRARY_PROPS" "$RELEASE_DIR/library.properties"
cp "$ROOT_DIR/README.md" "$RELEASE_DIR/README.md"
cp "$ROOT_DIR/keywords.txt" "$RELEASE_DIR/"
cp "$ROOT_DIR/LICENSE" "$RELEASE_DIR/LICENSE"
[ -f "$ROOT_DIR/CHANGELOG.md" ] && cp "$ROOT_DIR/CHANGELOG.md" "$RELEASE_DIR/"

# Every compilable source file. keys.h.template is not shipped: users download
# their device's keys.h from the dashboard.
cp "$ROOT_DIR"/src/*.h "$ROOT_DIR"/src/*.c "$ROOT_DIR"/src/*.cpp "$RELEASE_DIR/src/"

[ -d "$ROOT_DIR/examples" ] || die "examples/ not found"
(cd "$ROOT_DIR" && tar \
    --exclude='*/keys.h' \
    --exclude='*/.DS_Store' \
    --exclude='*/.!*.DS_Store' \
    -cf - examples) | (cd "$RELEASE_DIR" && tar -xf -)

EXPECTED_EXAMPLES=(
    "Basics/BasicExample/BasicExample.ino"
    "Media/AudioStreamExample/AudioStreamExample.ino"
    "Factory/BasicFleetFactory/BasicFleetFactory.ino"
    "DeviceBilling/DeviceBillingExample/DeviceBillingExample.ino"
    "Basics/BatchStateExample/BatchStateExample.ino"
    "DeviceBilling/DisplayPINExample/DisplayPINExample.ino"
    "Connectivity/EthernetExample/EthernetExample.ino"
    "Basics/PushStateExample/PushStateExample.ino"
    "Basics/ReceiveStateExample/ReceiveStateExample.ino"
    "Basics/SensorExample/SensorExample.ino"
)
for example_file in "${EXPECTED_EXAMPLES[@]}"; do
    [ -f "$RELEASE_DIR/examples/$example_file" ] || die "example missing from package: $example_file"
done

rm -f "$ZIP_FILE"
(cd "$RELEASE_OUTPUT_DIR" && zip -qr "$ZIP_NAME" "${LIBRARY_NAME}")
rm -rf "$RELEASE_DIR"
echo "Release package created: $ZIP_FILE"

# ---------------------------------------------------------------------------
# Install into the Arduino libraries folder
# ---------------------------------------------------------------------------
if [ "${NO_INSTALL:-0}" = "1" ]; then
    echo "NO_INSTALL=1: not installing"
else
    ARDUINO_DIR="${ARDUINO_LIBRARIES_DIR:-$HOME/Documents/Arduino/libraries}"
    INSTALL_DIR="$ARDUINO_DIR/$LIBRARY_NAME"
    mkdir -p "$ARDUINO_DIR"
    if [ -d "$INSTALL_DIR" ]; then
        echo "Removing existing library at $INSTALL_DIR"
        rm -rf "$INSTALL_DIR"
    fi
    unzip -q "$ZIP_FILE" -d "$ARDUINO_DIR"
    echo "Library installed at $INSTALL_DIR"
fi

if [ "$MODE" = "dev" ]; then
    printf '\nDone: development build %s (%s)\n' "$VERSION" "$ZIP_FILE"
    exit 0
fi

cat <<EOF

Done: ${LIBRARY_NAME} ${VERSION}
Not done by this script:
  - commit, tag ${VERSION} and push this repo (Library Manager / PlatformIO read tags)
  - commit, tag ${VERSION} and push the ESP-IDF core (firmngin-esp-idf)
  - release the Python SDK (firmngin-sdk-python)
EOF
