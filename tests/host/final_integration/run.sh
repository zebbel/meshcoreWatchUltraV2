#!/usr/bin/env bash
# Linux/WSL, g++ and binutils. Builds actual repository Store orchestration
# against link-time mocks, not the ESP-IDF project. No device or SD access.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
root=$(cd "${1:-$here/../../..}" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie \
  -I"$here/include" -I"$root/meshcore/MeshCoreStorage/include" -I"$root/meshcore/MeshCorePort/include" -I"$root/hardware/SD/include" \
  "$root/meshcore/MeshCoreStorage/MeshCoreStorage.cpp" "$here/StoreFaults.cpp" -Wl,--wrap=mkdir -o "$tmp/store_faults"
"$tmp/store_faults"
