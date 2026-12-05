#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TOOLS_DIR="$PROJECT_ROOT/tools/udpipe"
MODELS_DIR="$PROJECT_ROOT/models"
TEMP_DIR="$(mktemp -d)"

cleanup() {
    rm -rf "$TEMP_DIR"
}
trap cleanup EXIT

for command_name in curl unzip find install; do
    if ! command -v "$command_name" >/dev/null 2>&1; then
        echo "Required command not found: $command_name" >&2
        echo "Install it with: sudo apt install curl unzip" >&2
        exit 1
    fi
done

mkdir -p "$TOOLS_DIR" "$MODELS_DIR"

echo "Downloading UDPipe 1.3.1 binary..."
curl --fail --location --retry 3 \
    "https://github.com/ufal/udpipe/releases/download/v1.3.1/udpipe-1.3.1-bin.zip" \
    --output "$TEMP_DIR/udpipe.zip"

unzip -q "$TEMP_DIR/udpipe.zip" -d "$TEMP_DIR/udpipe"
UDPIPE_BINARY="$(find "$TEMP_DIR/udpipe" -type f -path '*/bin-linux64/udpipe' -print -quit)"

if [[ -z "$UDPIPE_BINARY" ]]; then
    echo "Could not find bin-linux64/udpipe in the downloaded archive." >&2
    exit 1
fi

install -m 0755 "$UDPIPE_BINARY" "$TOOLS_DIR/udpipe"

echo "Downloading English UDPipe model..."
curl --fail --location --retry 3 \
    "https://raw.githubusercontent.com/jwijffels/udpipe.models.ud.2.5/master/inst/udpipe-ud-2.5-191206/english-ewt-ud-2.5-191206.udpipe" \
    --output "$MODELS_DIR/english-ewt-ud-2.5-191206.udpipe"

echo "Downloading Russian UDPipe model..."
curl --fail --location --retry 3 \
    "https://raw.githubusercontent.com/jwijffels/udpipe.models.ud.2.5/master/inst/udpipe-ud-2.5-191206/russian-syntagrus-ud-2.5-191206.udpipe" \
    --output "$MODELS_DIR/russian-syntagrus-ud-2.5-191206.udpipe"


echo
echo "UDPipe and both language models were installed."
echo "Executable: $TOOLS_DIR/udpipe"
echo "English model: $MODELS_DIR/english-ewt-ud-2.5-191206.udpipe"
echo "Russian model: $MODELS_DIR/russian-syntagrus-ud-2.5-191206.udpipe"
