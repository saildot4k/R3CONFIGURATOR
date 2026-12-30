#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
binary="$(mktemp)"
trap 'rm -f "$binary"' EXIT
${CXX:-c++} -std=c++17 -Wall -Wextra -Werror -Isrc -Isrc/include -DAPP_VERSION='"test"' \
  tests/native.cpp src/config.cpp src/schema.cpp src/document.cpp src/network.cpp \
  src/ui.cpp src/editor.cpp src/keyboard.cpp \
  src/entries.cpp src/actions.cpp src/arguments.cpp src/paths.cpp -o "$binary"
"$binary"
