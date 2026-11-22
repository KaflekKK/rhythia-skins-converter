#!/usr/bin/env bash
# Builds Rhythia Skins Converter. Needs g++ (Arch: gcc, Debian/Ubuntu: g++).
#   ./build.sh          -> static binary, runs on any x86_64 Linux
#   ./build.sh native   -> dynamic binary (smaller, depends on your system's libc)
set -e
cd "$(dirname "$0")"
command -v g++ >/dev/null || { echo "g++ not found. Install it: sudo pacman -S gcc / sudo apt install g++"; exit 1; }
if [ "${1:-}" = "native" ]; then
    g++ -O2 -s -o rhythia-skins-converter rhythia-skins-converter.cpp
else
    g++ -O2 -static -s -o rhythia-skins-converter rhythia-skins-converter.cpp
fi
echo "Built: $(pwd)/rhythia-skins-converter  ($(./rhythia-skins-converter --version))"
sha256sum rhythia-skins-converter
