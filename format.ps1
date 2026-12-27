# Shipyard-engine code formatter (PowerShell)
# Usage: .\format.ps1 [-Check] [-Staged] [paths...]
#   -Check   Dry run: report files that would change, exit 1 if any
#   -Staged  Only format git-staged files
#   paths    Specific files or directories (default: Source subdirs)

param(
    [switch]$Check,
    [switch]$Staged,
    [string[]]$Paths = @()
)

$ErrorActionPreference = "Stop"
$RepoRoot = $PSScriptRoot
Set-Location $RepoRoot

# Default paths: engine/editor/game source, exclude third-party
if ($Paths.Count -eq 0) {
    if ($Staged) {
        $Paths = @(git diff --cached --name-only --diff-filter=ACM | Where-Object { $_ -match '\.(cpp|h|hpp|inl)$' })
        if ($Paths.Count -eq 0) {
            Write-Host "No staged C++ files."
            exit 0
        }
    } else {
        $Paths = @("Source/Engine", "Source/Editor", "Source/Game", "Source/Tools", "Source/Executable", "Source/Testing")
    }
}

$ExcludeDirs = @("Source/DirectX", "Source/External", "Source/packages", "Source/x64", "ImGui")

$Files = @()
foreach ($p in $Paths) {
    if (Test-Path $p -PathType Container) {
        $Files += Get-ChildItem -Path $p -Recurse -File `
            -Include *.cpp,*.h,*.hpp,*.inl `
            | Where-Object {
                $full = $_.FullName.Replace((Get-Location).Path, "").TrimStart("\").Replace("\", "/")
                -not ($ExcludeDirs | Where-Object { $full -like "*$_*" })
            } | Select-Object -ExpandProperty FullName
    } elseif (Test-Path $p -PathType Leaf) {
        $Files += (Resolve-Path $p).Path
    }
}

if ($Files.Count -eq 0) {
    Write-Host "No C++ files found."
    exit 0
}

Write-Host "Found $($Files.Count) file(s)."

if ($Check) {
    $fail = $false
    foreach ($f in $Files) {
        $formatted = clang-format --style=file $f
        $original = Get-Content $f -Raw
        if ($formatted -ne $original) {
            Write-Host "NEEDS FORMAT: $f"
            $fail = $true
        }
    }
    if (-not $fail) {
        Write-Host "All files are properly formatted."
    }
    exit $(if ($fail) { 1 } else { 0 })
} else {
    $Files | ForEach-Object { clang-format -i --style=file $_ }
    Write-Host "Formatted $($Files.Count) file(s)."
}
