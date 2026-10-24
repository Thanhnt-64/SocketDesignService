#!/bin/bash

set -e

# Move to project root
cd "$(dirname "$0")"

echo "Formatting C++ source files..."

find . -type f \
    \( -name "*.cpp" -o -name "*.h" -o -name "*.hpp" \) \
    -not -path "./build/*" \
    -not -path "./asio/*" \
    -not -path "./.git/*" \
    -exec clang-format -i --style=file {} +

echo "Formatting completed!"