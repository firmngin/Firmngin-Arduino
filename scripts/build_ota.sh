#!/usr/bin/env bash
#
# Interactive OTA firmware builder.
#
# Pick a toolchain, pick a .ino sketch, and this builds it and then hands the app
# binary to scripts/build_ota_firmware.py, which checks the firmware metadata is
# really inside the binary, computes the SHA-256, and prints the payload to
# register on the dashboard. The backend signs the image.
#
# Targets bash 3.2 (macOS /bin/bash): no mapfile, no associative arrays.

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$REPO_ROOT"

TOOL=""
SKETCH=""
ENV_NAME=""
FQBN="esp32:esp32:esp32"
VERSION=""
BOARD="ESP32"
MODEL=""
MODEL_SET=0
DRY_RUN=0

die() { printf '\n[error] %s\n' "$*" >&2; exit 1; }
note() { printf '%s\n' "$*"; }
is_tty() { [ -t 0 ]; }

usage() {
  cat <<'EOF'
Interactive OTA firmware builder.

  ./scripts/build_ota.sh                 interactive: choose builder, then sketch
  ./scripts/build_ota.sh --dry-run ...   print the plan without building

Options (any of them skips its menu):
  --tool pio|arduino-cli   builder
  --sketch PATH            .ino file, relative to the repo root
  --env NAME               PlatformIO environment (pio only)
  --fqbn FQBN              board for arduino-cli (default esp32:esp32:esp32)
  --version X.Y.Z          firmware version to register on the dashboard
  --board NAME             target_board (default ESP32)
  --model NAME             target_model (default empty)
  --dry-run                print the resolved plan and exit
  -h, --help               this text

Where the build lands:
  pio          .pio/build/<env>/firmware.bin, payload in the same folder
  arduino-cli  next to the .ino: <Sketch>.ino.bin and ota-payload.json

--version must match the version compiled into the sketch (setFirmwareInfo() or
the FIRMNGIN_FIRMWARE_VERSION build flag). The build fails if it does not, which
is how a forgotten version bump is caught before an upload.
EOF
}

need_value() { [ "$#" -ge 2 ] || die "missing value for $1"; }

while [ "$#" -gt 0 ]; do
  case "$1" in
    --tool) need_value "$@"; TOOL="$2"; shift 2 ;;
    --sketch) need_value "$@"; SKETCH="$2"; shift 2 ;;
    --env) need_value "$@"; ENV_NAME="$2"; shift 2 ;;
    --fqbn) need_value "$@"; FQBN="$2"; shift 2 ;;
    --version) need_value "$@"; VERSION="$2"; shift 2 ;;
    --board) need_value "$@"; BOARD="$2"; shift 2 ;;
    --model) need_value "$@"; MODEL="$2"; MODEL_SET=1; shift 2 ;;
    --dry-run) DRY_RUN=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option: $1 (try --help)" ;;
  esac
done

choose() { # choose <flag> <prompt> <item>...; prints the chosen item
  local flag="$1" prompt="$2" PS3
  shift 2
  [ "$#" -ge 1 ] || die "nothing to choose from for \"$prompt\""
  is_tty || die "not a terminal — pass $flag instead of choosing $prompt"
  PS3="$prompt (number, Ctrl-C to abort): "
  select picked in "$@"; do
    [ -n "${picked:-}" ] && { printf '%s' "$picked"; return 0; }
  done
  die "no selection made for $prompt"
}

# ---------------------------------------------------------------- sketch list
SKETCHES=()
while IFS= read -r found; do
  SKETCHES[${#SKETCHES[@]}]="$found"
done < <(find examples -name '*.ino' -not -path '*/.pio/*' 2>/dev/null | sort)
[ "${#SKETCHES[@]}" -ge 1 ] || die "no .ino sketches found under examples/"

# -------------------------------------------------------------------- builder
if [ -z "$TOOL" ]; then
  TOOL="$(choose "--tool" "Builder" "pio" "arduino-cli")"
fi
case "$TOOL" in
  pio|arduino-cli) ;;
  *) die "unknown builder: $TOOL (expected pio or arduino-cli)" ;;
esac

# --------------------------------------------------------------------- sketch
if [ -z "$SKETCH" ]; then
  SKETCH="$(choose "--sketch" "Sketch" "${SKETCHES[@]}")"
fi
[ -f "$SKETCH" ] || die "sketch not found: $SKETCH"
SKETCH_DIR="$(dirname "$SKETCH")"
SKETCH_NAME="$(basename "$SKETCH" .ino)"

# -------------------------------------------------------------------- backend
if [ "$TOOL" = "pio" ]; then
  [ -f platformio.ini ] || die "platformio.ini not found in $REPO_ROOT"
  GLOBAL_SRC_DIR="$(awk '/^\[platformio\]/{f=1;next} /^\[/{f=0} f && $1=="src_dir"{sub(/^[^=]*=[ \t]*/,"");gsub(/[ \t]+$/,"");print;exit}' platformio.ini)"

  env_list() { grep -o '^\[env:[^]]*\]' platformio.ini | sed 's/^\[env://; s/\]$//'; }
  env_src_dir() { # $1 = env; own src_dir, else the global one
    local own
    own="$(awk -v sec="[env:$1]" '$0==sec{f=1;next} /^\[/{f=0} f && $1=="src_dir"{sub(/^[^=]*=[ \t]*/,"");gsub(/[ \t]+$/,"");print;exit}' platformio.ini)"
    printf '%s' "${own:-$GLOBAL_SRC_DIR}"
  }

  if [ -z "$ENV_NAME" ]; then
    MATCHES=()
    for candidate in $(env_list); do
      [ "$(env_src_dir "$candidate")" = "$SKETCH_DIR" ] && MATCHES[${#MATCHES[@]}]="$candidate"
    done
    if [ "${#MATCHES[@]}" -eq 1 ]; then
      ENV_NAME="${MATCHES[0]}"
      note "PlatformIO env for $SKETCH_DIR: $ENV_NAME"
    else
      note "No single env points at $SKETCH_DIR — pick one:"
      CHOICES=()
      for candidate in $(env_list); do
        CHOICES[${#CHOICES[@]}]="$candidate  ($(env_src_dir "$candidate"))"
      done
      ENV_NAME="$(choose "--env" "Env" "${CHOICES[@]}")"
      ENV_NAME="${ENV_NAME%% *}"
    fi
  fi
  ENV_SRC_DIR="$(env_src_dir "$ENV_NAME")"
  if [ "$ENV_SRC_DIR" != "$SKETCH_DIR" ]; then
    die "env $ENV_NAME builds $ENV_SRC_DIR, not $SKETCH_DIR
PlatformIO builds the env's src_dir, so the sketch you picked would be ignored —
and two sketches sharing the same version/board/model would still pass the check.
Add [env:<name>] with src_dir = $SKETCH_DIR, or use --tool arduino-cli."
  fi
  BIN=".pio/build/$ENV_NAME/firmware.bin"
else
  OUT_DIR=".pio/arduino-cli/$SKETCH_NAME"
  # Deliverables land next to the sketch, where the .ino is.
  BIN="$SKETCH_DIR/$SKETCH_NAME.ino.bin"
fi

# ---------------------------------------------------------------------- input
if [ -z "$VERSION" ]; then
  is_tty || die "--version is required when not running interactively"
  while [ -z "$VERSION" ]; do
    read -r -p "Firmware version to register (e.g. 1.0.1): " VERSION
  done
fi
if [ "$MODEL_SET" = "0" ] && is_tty; then
  read -r -p "target_model as registered on the dashboard (empty = none): " MODEL
fi

# ----------------------------------------------------------------------- plan
note ""
note "builder : $TOOL"
note "sketch  : $SKETCH"
if [ "$TOOL" = "pio" ]; then note "env     : $ENV_NAME"; else note "fqbn    : $FQBN"; fi
note "version : $VERSION"
note "board   : $BOARD"
note "model   : ${MODEL:-<empty>}"

if [ "$DRY_RUN" = "1" ]; then
  note "binary  : $BIN"
  note ""
  note "dry run — nothing built."
  exit 0
fi

# ---------------------------------------------------------------------- build
if [ "$TOOL" = "pio" ]; then
  note ""
  pio run -e "$ENV_NAME" || die "pio build failed"
else
  note ""
  rm -rf "$OUT_DIR"
  mkdir -p "$OUT_DIR"
  # --library points arduino-cli at this repo, which is a valid Arduino library
  # root (library.properties + src/), so no manual library install is needed.
  arduino-cli compile -b "$FQBN" --library "$REPO_ROOT" --output-dir "$OUT_DIR" "$SKETCH_DIR" \
    || die "arduino-cli build failed"
  CACHED_BIN="$(find "$OUT_DIR" -name '*.ino.bin' ! -name '*merged*' | head -n 1)"
  [ -f "$CACHED_BIN" ] || die "arduino-cli wrote no app binary into $OUT_DIR"
  cp "$CACHED_BIN" "$BIN"
fi
[ -f "$BIN" ] || die "app binary not found: $BIN"

# --------------------------------------------------- hash + dashboard payload
python3 "$REPO_ROOT/scripts/build_ota_firmware.py" \
  --version "$VERSION" \
  --board "$BOARD" \
  --model "$MODEL" \
  --binary "$BIN"
