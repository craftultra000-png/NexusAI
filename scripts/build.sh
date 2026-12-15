#!/bin/sh
# Termux:  pkg install clang make libsqlite libcurl cjson   (cmake is optional)
set -e
cd "$(dirname "$0")/.."
for m in sqlite3 libcurl libcjson; do
  pkg-config --exists "$m" || { echo "missing dependency: $m   (Termux: pkg install libsqlite libcurl cjson)"; exit 1; }
done
if [ "$1" = "cmake" ]; then
  cmake -S . -B build-cmake -DCMAKE_BUILD_TYPE=Release && cmake --build build-cmake -j"$(nproc 2>/dev/null || echo 2)"
  echo "binary: build-cmake/aip-engine"
else
  make -j"$(nproc 2>/dev/null || echo 2)"
  echo "binary: build/aip-engine"
fi
