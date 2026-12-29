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

# Locate the newest clang-tidy from the portable LLVM installs, else PATH
find_clang_tidy() {
    local best="" best_ver=""
    for d in /d/Tools/llvm/clang+llvm-*-x86_64-pc-windows-msvc; do
        [ -f "$d/bin/clang-tidy.exe" ] || continue
        local ver=$(basename "$d" | sed -E 's/clang\+llvm-([0-9.]+)-.*/\1/')
        if [ -z "$best_ver" ] || [ "$(printf '%s\n' "$best_ver" "$ver" | sort -V | tail -1)" = "$ver" ]; then
            best_ver="$ver"
            best="$d/bin/clang-tidy.exe"
        fi
    done
    if [ -n "$best" ]; then
        echo "$best"
    else
        command -v clang-tidy
    fi
}

CLANG_TIDY=$(find_clang_tidy)
echo "Using clang-tidy: $CLANG_TIDY"
"$CLANG_TIDY" --version | head -1

# Use compile_commands.json only if its paths are valid for this machine
COMPILE_DB=""
for db in "compile_commands.json" "Source/compile_commands.json"; do
    if [ -f "$db" ]; then
        DB_DIR=$(grep -m1 '"directory"' "$db" | sed 's/.*: "//;s/",\?//')
        if [ -d "$DB_DIR" ]; then
            COMPILE_DB="-p $(dirname "$db")"
            break
        else
            echo "Note: $db has stale paths, trying next."
        fi
    fi
done
if [ -z "$COMPILE_DB" ]; then
    echo "Note: no valid compile_commands.json, running without compilation database."
    echo "      Results may be incomplete. Regenerate with generate_compile_commands.py."
fi

FIX_ARGS=()
if $FIX; then
    FIX_ARGS+=(--fix --fix-errors)
fi

# Compiler flags passed after `--` (only used when no compilation database is available;
# with -p the database command already carries the correct flags and these would override them)
COMPILER_FLAGS=(-x c++ -I"$REPO_ROOT/Source" -I"$REPO_ROOT/Source/External" -std=c++23 -fms-compatibility -Wno-invalid-token-paste -Wno-unknown-pragmas)

FAIL=0
for f in "${FILES[@]}"; do
    echo "--- $f"
    if [ -n "$COMPILE_DB" ]; then
        if ! "$CLANG_TIDY" $COMPILE_DB "${FIX_ARGS[@]}" "$f" 2>&1; then
            FAIL=1
        fi
    else
        if ! "$CLANG_TIDY" "${FIX_ARGS[@]}" "$f" -- "${COMPILER_FLAGS[@]}" 2>&1; then
            FAIL=1
        fi
    fi
done

exit $FAIL
