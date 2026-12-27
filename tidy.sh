#!/usr/bin/env bash
# Shipyard-engine clang-tidy runner
# Usage: ./tidy.sh [--fix] [path...]
#   --fix     Apply suggested fixes
#   path...   Specific files or directories (default: Source/)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$REPO_ROOT"

FIX=false
PATHS=()

for arg in "$@"; do
    case "$arg" in
        --fix)  FIX=true ;;
        *)      PATHS+=("$arg") ;;
    esac
done

if [ ${#PATHS[@]} -eq 0 ]; then
    PATHS=("Source/Engine" "Source/Editor" "Source/Game" "Source/Tools" "Source/Executable" "Source/Testing")
fi

find_files() {
    local dir="$1"
    find "$dir" -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.hpp" -o -name "*.inl" \) \
        -not -path "*/DirectX/*" \
        -not -path "*/External/*" \
        -not -path "*/packages/*" \
        -not -path "*/x64/*" \
        -not -path "*/ImGui/*" \
        2>/dev/null
}

FILES=()
for p in "${PATHS[@]}"; do
    if [ -d "$p" ]; then
        while IFS= read -r f; do
            FILES+=("$f")
        done < <(find_files "$p")
    elif [ -f "$p" ]; then
        FILES+=("$p")
    fi
done

if [ ${#FILES[@]} -eq 0 ]; then
    echo "No C++ files found."
    exit 0
fi

echo "Found ${#FILES[@]} file(s)."

# Use compile_commands.json only if its paths are valid for this machine
COMPILE_DB=""
if [ -f "Source/compile_commands.json" ]; then
    DB_DIR=$(grep -m1 '"directory"' Source/compile_commands.json | sed 's/.*: "//;s/",\?//')
    if [ -d "$DB_DIR" ]; then
        COMPILE_DB="-p Source"
    else
        echo "Note: compile_commands.json has stale paths, running without compilation database."
        echo "      Results may be incomplete. Regenerate with your build system for full analysis."
    fi
fi

FIX_ARGS=()
if $FIX; then
    FIX_ARGS+=(--fix --fix-errors)
fi

# Compiler flags passed after `--`
COMPILER_FLAGS=(-x c++ -I"$REPO_ROOT/Source" -I"$REPO_ROOT/Source/External" -std=c++20 -fms-compatibility -Wno-invalid-token-paste -Wno-unknown-pragmas)

FAIL=0
for f in "${FILES[@]}"; do
    echo "--- $f"
    if ! clang-tidy $COMPILE_DB "${FIX_ARGS[@]}" "$f" -- "${COMPILER_FLAGS[@]}" 2>&1; then
        FAIL=1
    fi
done

exit $FAIL
