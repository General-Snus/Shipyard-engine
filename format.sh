#!/usr/bin/env bash
# Shipyard-engine code formatter
# Usage: ./format.sh [--check] [--staged] [path...]
#   --check   Dry run: report files that would change, exit 1 if any
#   --staged  Only format git-staged files
#   path...   Specific files or directories (default: Source/)

set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$REPO_ROOT"

CHECK=false
STAGED=false
PATHS=()

for arg in "$@"; do
    case "$arg" in
        --check)  CHECK=true ;;
        --staged) STAGED=true ;;
        *)        PATHS+=("$arg") ;;
    esac
done

# Default: format engine/editor/game source, exclude third-party
if [ ${#PATHS[@]} -eq 0 ]; then
    if $STAGED; then
        mapfile -t PATHS < <(git diff --cached --name-only --diff-filter=ACM | grep -E '\.(cpp|h|hpp|inl)$' || true)
        if [ ${#PATHS[@]} -eq 0 ]; then
            echo "No staged C++ files."
            exit 0
        fi
    else
        PATHS=("Source/Engine" "Source/Editor" "Source/Game" "Source/Tools" "Source/Executable" "Source/Testing")
    fi
fi

# Build find arguments, excluding third-party dirs
find_files() {
    local dir="$1"
    find "$dir" -type f \( -name "*.cpp" -o -name "*.h" -o -name "*.hpp" -o -name "*.inl" \) \
        -not -path "*/DirectX/*" \
        -not -path "*/External/*" \
        -not -path "*/packages/*" \
        -not -path "*/x64/*" \
        -not -path "*/ImGui/*" \
        -not -name "TemplateHelpers.h" \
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

if $CHECK; then
    FAIL=0
    for f in "${FILES[@]}"; do
        if grep -qE '^[ \t]*#[ \t]*include[ \t]*"[^"]*\\' "$f"; then
            echo "NEEDS SLASH FIX: $f"
            FAIL=1
        fi
        if ! clang-format --style=file "$f" | diff -q "$f" - > /dev/null 2>&1; then
            echo "NEEDS FORMAT: $f"
            FAIL=1
        fi
    done
    if [ $FAIL -eq 0 ]; then
        echo "All files are properly formatted."
    fi
    exit $FAIL
else
    for f in "${FILES[@]}"; do
        if grep -qE '^[ \t]*#[ \t]*include[ \t]*"[^"]*\\' "$f"; then
            sed -i -E '/^[ \t]*#[ \t]*include[ \t]*"/ s#\\+#/#g' "$f"
            echo "Fixed include slashes: $f"
        fi
    done
    printf '%s\0' "${FILES[@]}" | xargs -0 clang-format -i --style=file
    echo "Formatted ${#FILES[@]} file(s)."
fi
