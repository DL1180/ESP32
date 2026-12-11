#!/usr/bin/env python3
"""Advisory check of dependencies between local ESP-IDF components."""
from pathlib import Path
import re

ROOT = Path("components")
KEYWORDS = {
    "SRCS", "SRC_DIRS", "EXCLUDE_SRCS", "INCLUDE_DIRS", "PRIV_INCLUDE_DIRS",
    "REQUIRES", "PRIV_REQUIRES", "LDFRAGMENTS", "EMBED_FILES",
    "EMBED_TXTFILES", "KCONFIG", "KCONFIG_PROJBUILD", "REQUIRED_IDF_TARGETS",
    "WHOLE_ARCHIVE",
}

def load_requires(path):
    if not path.exists():
        return set()
    text = re.sub(r"#.*", "", path.read_text())
    tokens = re.findall(r'"[^"]*"|[^\s()]+', text)
    requires = set()
    active = False
    for token in tokens:
        if token in KEYWORDS:
            active = token in {"REQUIRES", "PRIV_REQUIRES"}
        elif active:
            requires.add(token.strip('"'))
    return requires

def main():
    components = sorted(p for p in ROOT.iterdir() if p.is_dir())
    owners = {}
    for component in components:
        for header in component.rglob("*.h"):
            owners.setdefault(header.name, set()).add(component.name)

    errors = set()
    for component in components + [Path("src")]:
        requires = load_requires(component / "CMakeLists.txt")
        for path in component.rglob("*"):
            if path.suffix not in {".c", ".cpp", ".h"}:
                continue
            for header in re.findall(r'^\s*#include\s+"([^"]+)"',
                                     path.read_text(), re.M):
                local = owners.get(Path(header).name, set())
                # SDK and managed dependency headers are checked by the compiler.
                if local and component.name not in local and not local & requires:
                    errors.add(f"{path}: {header} needs {' or '.join(sorted(local))}")
    if errors:
        print("Local component dependency warnings:")
        for error in sorted(errors):
            print(" -", error)
    else:
        print("Local component dependencies: OK")

if __name__ == "__main__":
    main()
