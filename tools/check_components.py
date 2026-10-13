#!/usr/bin/env python3
import os
import re

COMPONENTS_DIR = "components"

include_re = re.compile(r'#include\s+"([^"]+)"')

def load_requires(cmake_path):
    """Parse REQUIRES entries from a component's CMakeLists.txt."""
    requires = set()
    if not os.path.exists(cmake_path):
        return requires

    in_requires = False

    with open(cmake_path, "r", errors="ignore") as f:
        for line in f:
            stripped = line.strip()

            # Start of REQUIRES block
            if stripped.startswith("REQUIRES"):
                in_requires = True
                parts = stripped.split()
                for p in parts[1:]:
                    if p.startswith('"') and p.endswith('"'):
                        requires.add(p.strip('"'))
                continue

            if in_requires:
                # End of block
                if stripped.startswith(")") or stripped.startswith("PRIV_REQUIRES"):
                    in_requires = False
                    continue

                if stripped.startswith('"') and stripped.endswith('"'):
                    requires.add(stripped.strip('"'))

    return requires


def find_header_owner(header_name):
    """Return (component_name, full_path) if header exists in any component."""
    for comp in os.listdir(COMPONENTS_DIR):
        comp_path = os.path.join(COMPONENTS_DIR, comp)
        if not os.path.isdir(comp_path):
            continue

        for root, _, files in os.walk(comp_path):
            if header_name in files:
                return comp, os.path.join(root, header_name)

    return None, None

def main():
    errors = []

    for comp in os.listdir(COMPONENTS_DIR):
        comp_path = os.path.join(COMPONENTS_DIR, comp)
        if not os.path.isdir(comp_path):
            continue

        cmake_path = os.path.join(comp_path, "CMakeLists.txt")
        requires = load_requires(cmake_path)

       
    for comp in os.listdir(COMPONENTS_DIR):
        comp_path = os.path.join(COMPONENTS_DIR, comp)
        if not os.path.isdir(comp_path):
            continue

        cmake_path = os.path.join(comp_path, "CMakeLists.txt")
        requires = load_requires(cmake_path)

        # Scan all source files for includes
        for root, _, files in os.walk(comp_path):
            for f in files:
                if not f.endswith((".c", ".cpp", ".h")):
                    continue

                full = os.path.join(root, f)
                with open(full, "r", errors="ignore") as src:
                    for line in src:
                        m = include_re.search(line)
                        if not m:
                            continue

                        header = m.group(1)
                        header_basename = os.path.basename(header)
                        owner, owner_path = find_header_owner(header_basename)


                        if owner is None:
                            errors.append(
                                f"[{comp}] includes missing header \"{header}\" in {full}"
                            )
                            continue

                        if owner != comp and owner not in requires:
                            errors.append(
                                f"[{comp}] includes {header} from component [{owner}] "
                                f"but does not list it in REQUIRES"
                            )

    if errors:
        print("\nComponent Lint Errors:")
        for e in errors:
            print("  -", e)
        # Uncomment to fail the build:
        # raise SystemExit(1)
    else:
        print("Component check: OK")

if __name__ == "__main__":
    main()