#!/usr/bin/env python3
import os
import sys
import hashlib

COMPONENTS_DIR = "components"
CHECKSUM_TAG = "# GEN_CHECKSUM: "

force = "--force" in sys.argv

def file_checksum(text: str) -> str:
    return hashlib.sha256(text.encode("utf-8")).hexdigest()

def find_sources(path):
    sources = []
    for root, _, files in os.walk(path):
        for f in files:
            if f.endswith((".c", ".cpp")):
                rel = os.path.relpath(os.path.join(root, f), path)
                sources.append(rel.replace("\\", "/"))
    return sorted(sources)

def find_include_dirs(path):
    include_dirs = []
    for root, dirs, _ in os.walk(path):
        for d in dirs:
            if d.lower() == "include":
                rel = os.path.relpath(os.path.join(root, d), path)
                include_dirs.append(rel.replace("\\", "/"))
    return sorted(set(include_dirs))

def detect_requires(component_name, component_path):
    requires = set()
    for root, _, files in os.walk(component_path):
        for f in files:
            if not f.endswith((".c", ".cpp", ".h")):
                continue
            full = os.path.join(root, f)
            with open(full, "r", errors="ignore") as src:
                for line in src:
                    line = line.strip()
                    if line.startswith("#include") and "\"" in line:
                        hdr = line.split("\"")[1]
                        parts = hdr.split("/")
                        if len(parts) > 1:
                            maybe_comp = parts[0]
                            if maybe_comp != component_name and os.path.isdir(os.path.join(COMPONENTS_DIR, maybe_comp)):
                                requires.add(maybe_comp)
    return sorted(requires)

def build_cmakelists_text(name, sources, includes, requires):
    lines = []
    lines.append("idf_component_register(")

    if sources:
        lines.append("    SRCS")
        for s in sources:
            lines.append(f"        \"{s}\"")
    else:
        lines.append("    SRCS \"\"")

    if includes:
        lines.append("    INCLUDE_DIRS")
        for inc in includes:
            lines.append(f"        \"{inc}\"")
    else:
        lines.append("    INCLUDE_DIRS \"include\"")

    if requires:
        lines.append("    REQUIRES")
        for r in requires:
            lines.append(f"        \"{r}\"")

    lines.append(")")
    text = "\n".join(lines) + "\n"
    text += CHECKSUM_TAG + file_checksum("\n".join(lines)) + "\n"
    return text

def should_overwrite(path, new_text):
    if not os.path.exists(path):
        return True
    if force:
        return True

    with open(path, "r", errors="ignore") as f:
        old = f.read()

    # Look for checksum
    for line in old.splitlines()[::-1]:
        if line.startswith(CHECKSUM_TAG):
            old_sum = line[len(CHECKSUM_TAG):].strip()
            new_sum = file_checksum("\n".join(new_text.splitlines()[:-1]))
            return old_sum == new_sum
    # No checksum → user file → do not touch
    return False

def generate_cmakelists(component_path, name):
    target = os.path.join(component_path, "CMakeLists.txt")

    sources = find_sources(component_path)
    includes = find_include_dirs(component_path)
    requires = detect_requires(name, component_path)

    text = build_cmakelists_text(name, sources, includes, requires)

    if not should_overwrite(target, text):
        print(f"Skipping existing {target}")
        return

    print(f"Writing {target}")
    with open(target, "w") as f:
        f.write(text)

def main():
    for comp in os.listdir(COMPONENTS_DIR):
        comp_path = os.path.join(COMPONENTS_DIR, comp)
        if not os.path.isdir(comp_path):
            continue
        generate_cmakelists(comp_path, comp)

if __name__ == "__main__":
    main()
