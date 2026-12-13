#!/usr/bin/env bash
# Cross-compile the 64-bit Notepad++ plugin DLL with MinGW-w64.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build/CpqFormula
x86_64-w64-mingw32-g++ -std=c++17 -O2 -Wall -shared -DUNICODE -D_UNICODE \
  -o build/CpqFormula/CpqFormula.dll src/CpqPlugin.cpp \
  -static -static-libgcc -static-libstdc++ -lcomctl32 -luser32 -lgdi32 -s
(cd build && rm -f CpqFormula.zip && zip -qr CpqFormula.zip CpqFormula)
echo "Built build/CpqFormula/CpqFormula.dll and build/CpqFormula.zip"
