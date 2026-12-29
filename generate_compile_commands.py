#!/usr/bin/env python3
"""Generate compile_commands.json from Visual Studio .vcxproj files.

Parses Debug|x64 configuration from each project, extracting include dirs,
preprocessor definitions, and source files. Skips third-party projects.
"""

import json
import os
import re
import sys
import xml.etree.ElementTree as ET

REPO_ROOT = os.path.dirname(os.path.abspath(__file__))
SOURCE_DIR = os.path.join(REPO_ROOT, "Source")

# Skip third-party projects
SKIP_PATTERNS = [
    "DirectX", "External", "packages", "ImGui", "x64",
    "DirectXTex", "DirectXTK", "physx", "PhysX",
]

MSVC_VERSION = "19.44"


def find_clang():
    """Locate the newest clang++ from the portable LLVM installs in D:/Tools/llvm."""
    llvm_root = "D:/Tools/llvm"
    best = None
    if os.path.isdir(llvm_root):
        for entry in os.listdir(llvm_root):
            m = re.match(r"clang\+llvm-(\d+)\.(\d+)\.(\d+)-x86_64-pc-windows-msvc$", entry)
            if not m:
                continue
            version = tuple(int(x) for x in m.groups())
            candidate = os.path.join(llvm_root, entry, "bin", "clang++.exe").replace("\\", "/")
            if os.path.exists(candidate) and (best is None or version > best[0]):
                best = (version, candidate)
    if best:
        return best[1]
    # Fallback: Swift toolchain clang on PATH
    return "C:/Users/Lukas/AppData/Local/Programs/Swift/Toolchains/6.0.3+Asserts/usr/bin/clang++.exe"


CLANG_PATH = find_clang()

# Common MSVC include paths (VS 2022 Community)
MSVC_INCLUDES = [
    "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/14.44.35207/include",
    "C:/Program Files/Microsoft Visual Studio/2022/Community/VC/Tools/MSVC/14.44.35207/atlmfc/include",
    "C:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/ucrt",
    "C:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/um",
    "C:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/shared",
    "C:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/winrt",
    "C:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/cppwinrt",
]

NAMESPACE = "{http://schemas.microsoft.com/developer/msbuild/2003}"


def should_skip(project_path):
    """Check if project is third-party and should be skipped."""
    rel = os.path.relpath(project_path, SOURCE_DIR)
    for pattern in SKIP_PATTERNS:
        if pattern in rel:
            return True
    return False


def expand_macros(value, project_dir, solution_dir):
    """Expand MSBuild macros in a path string."""
    value = value.replace("$(SolutionDir)", solution_dir)
    value = value.replace("$(ProjectDir)", project_dir)
    value = value.replace("$(Platform)", "x64")
    value = value.replace("$(Configuration)", "Debug")
    # Remove remaining unexpanded macros
    value = re.sub(r"\$\([^)]+\)", "", value)
    return value


def parse_vcxproj(project_path):
    """Parse a .vcxproj file and return compile commands for Debug|x64."""
    project_dir = os.path.dirname(project_path).replace("\\", "/")
    solution_dir = SOURCE_DIR.replace("\\", "/") + "/"
    project_dir_slash = project_dir + "/"

    try:
        tree = ET.parse(project_path)
        root = tree.getroot()
    except ET.ParseError as e:
        print(f"  Skip (parse error): {project_path}", file=sys.stderr)
        return []

    # Find the Debug|x64 ItemDefinitionGroup
    includes = []
    defines = []
    std = "c++23"
    pch_header = None

    # CharacterSet (Unicode/MultiByte) lives in PropertyGroup and makes MSBuild
    # define UNICODE;_UNICODE - replicate that here
    for group in root.findall(f"{NAMESPACE}PropertyGroup"):
        condition = group.get("Condition", "")
        if "Debug|x64" not in condition:
            continue
        charset = group.find(f"{NAMESPACE}CharacterSet")
        if charset is not None and charset.text and charset.text.strip() == "Unicode":
            defines.extend(["UNICODE", "_UNICODE"])

    for group in root.findall(f"{NAMESPACE}ItemDefinitionGroup"):
        condition = group.get("Condition", "")
        if "Debug|x64" not in condition:
            continue

        cl_compile = group.find(f"{NAMESPACE}ClCompile")
        if cl_compile is None:
            continue

        inc_dirs = cl_compile.find(f"{NAMESPACE}AdditionalIncludeDirectories")
        if inc_dirs is not None and inc_dirs.text:
            for dir_entry in inc_dirs.text.split(";"):
                dir_entry = dir_entry.strip()
                if not dir_entry or "%" in dir_entry:
                    continue
                expanded = expand_macros(dir_entry, project_dir_slash, solution_dir)
                if expanded:
                    includes.append(expanded)

        preproc = cl_compile.find(f"{NAMESPACE}PreprocessorDefinitions")
        if preproc is not None and preproc.text:
            for def_entry in preproc.text.split(";"):
                def_entry = def_entry.strip()
                if not def_entry or "%" in def_entry:
                    continue
                defines.append(def_entry)

        lang_std = cl_compile.find(f"{NAMESPACE}LanguageStandard")
        if lang_std is not None and lang_std.text:
            std_map = {
                "stdcpplatest": "c++23",
                "stdcpp23": "c++23",
                "stdcpp20": "c++20",
                "stdcpp17": "c++17",
                "stdcpp14": "c++14",
            }
            std = std_map.get(lang_std.text, "c++23")

        pch = cl_compile.find(f"{NAMESPACE}PrecompiledHeaderFile")
        if pch is not None and pch.text:
            pch_header = pch.text

    # NuGet package imports (.props/.targets) contribute include directories
    # via $(MSBuildThisFileDirectory) - expand those too
    for imp in root.iter(f"{NAMESPACE}Import"):
        proj = imp.get("Project", "")
        if "packages" not in proj.replace("\\", "/"):
            continue
        targets_path = os.path.normpath(os.path.join(project_dir, proj.replace("\\", "/")))
        if not os.path.exists(targets_path):
            continue
        targets_dir = os.path.dirname(targets_path).replace("\\", "/") + "/"
        try:
            imported_root = ET.parse(targets_path).getroot()
        except ET.ParseError:
            continue
        for elem in imported_root.iter():
            if not elem.tag.endswith("AdditionalIncludeDirectories") or not elem.text:
                continue
            for entry in elem.text.split(";"):
                entry = entry.strip()
                if not entry or "%" in entry:
                    continue
                entry = entry.replace("$(MSBuildThisFileDirectory)", targets_dir)
                entry = re.sub(r"\$\([^)]+\)", "", entry).strip()
                if entry and os.path.isdir(entry):
                    includes.append(entry.replace("\\", "/"))

    if not includes and not defines:
        return []

    # Find all .cpp files in this project
    cpp_files = []
    for item_group in root.findall(f"{NAMESPACE}ItemGroup"):
        for cl in item_group.findall(f"{NAMESPACE}ClCompile"):
            include = cl.get("Include", "")
            if include.endswith(".cpp"):
                full_path = os.path.join(project_dir, include.replace("\\", "/"))
                full_path = os.path.normpath(full_path).replace("\\", "/")
                cpp_files.append(full_path)

    # Build compile commands
    commands = []
    for cpp_file in cpp_files:
        if not os.path.exists(cpp_file):
            continue

        args = [CLANG_PATH, "-x", "c++", cpp_file]
        args.extend(["-std=" + std])
        args.extend(["-fms-compatibility-version=" + MSVC_VERSION])
        args.extend(["-Wmicrosoft", "-Wno-invalid-token-paste", "-Wno-unknown-pragmas"])
        args.extend(["-fsyntax-only"])

        for d in defines:
            args.append(f"-D{d}")

        # Allow older clang with newer MSVC STL version checks
        args.append("-D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH")

        for inc in includes:
            args.append(f"-I{inc}")

        for msvc_inc in MSVC_INCLUDES:
            args.append(f"-isystem{msvc_inc}")

        # Add Source root and External
        args.append(f"-I{SOURCE_DIR.replace(chr(92), '/')}")
        args.append(f"-I{SOURCE_DIR.replace(chr(92), '/')}/External")

        commands.append({
            "directory": project_dir,
            "command": " ".join(f'"{a}"' if " " in a else a for a in args),
            "file": cpp_file,
        })

    return commands


def main():
    all_commands = []

    for root_dir, dirs, files in os.walk(SOURCE_DIR):
        for f in files:
            if not f.endswith(".vcxproj"):
                continue
            project_path = os.path.join(root_dir, f)
            if should_skip(project_path):
                continue

            rel = os.path.relpath(project_path, REPO_ROOT)
            print(f"Parsing: {rel}")
            cmds = parse_vcxproj(project_path)
            print(f"  -> {len(cmds)} files")
            all_commands.extend(cmds)

    output_path = os.path.join(REPO_ROOT, "compile_commands.json")
    with open(output_path, "w") as f:
        json.dump(all_commands, f, indent=2)

    print(f"\nWrote {len(all_commands)} entries to {output_path}")


if __name__ == "__main__":
    main()
