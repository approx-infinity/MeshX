#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Repository hygiene checker for meshx.

Checks:
1. Every .hpp and .cpp file is <= 500 lines.
2. Every source file starts with an SPDX-License-Identifier header.
3. Library include layering follows the one-way DAG in AGENTS.md.
4. No C/C++ header files (.h/.hpp/.hh/.hxx) live under src/ (headers belong in include/).
5. Agent experience cards (.agents/experience/EXP-*.md) stay <= 60 lines and in sync with INDEX.tsv.
"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
MAX_LINES = 500
SPDX_MARKER = "SPDX-License-Identifier:"

# Allowed include targets per module (one-way DAG)
LAYER_DEPS = {
    "core": {"core"},
    "geom": {"core", "geom"},
    "facet": {"core", "geom", "facet"},
    "dagmc": {"core", "geom", "facet", "dagmc"},
    "fem": {"core", "geom", "facet", "dagmc", "fem"},
    "verify": {"core", "geom", "facet", "dagmc", "verify"},
    "api": {"core", "geom", "facet", "dagmc", "fem", "verify", "api"},
    "render": {"core", "geom", "facet", "render"},
    "gui": {"core", "api", "render", "gui"},
    "cli": {"core", "api", "cli"},
    "python": {"core", "api", "python"},
}

INCLUDE_RE = re.compile(r'^\s*#include\s+[<"]meshx/([a-z]+)/')
HEX_COLOR_RE = re.compile(r'"#[0-9A-Fa-f]{6}"')
SKIP_DIRS = {".git", "build", "out", "__pycache__", ".pytest_cache"}


def iter_files(exts: set[str]):
    for path in sorted(ROOT.rglob("*")):
        if any(part in SKIP_DIRS for part in path.parts):
            continue
        if path.is_file() and path.suffix in exts:
            yield path


def module_of(path: Path) -> str | None:
    rel = path.relative_to(ROOT).parts
    if len(rel) >= 3 and rel[0] == "include" and rel[1] == "meshx":
        return rel[2]
    if len(rel) >= 2 and rel[0] == "src":
        return rel[1]
    return None


def main() -> int:
    errors: list[str] = []

    for path in iter_files({".h", ".hh", ".hxx", ".hpp", ".cpp", ".py"}):
        rel = path.relative_to(ROOT)
        if len(rel.parts) >= 2 and rel.parts[0] == "src" and path.suffix in {".h", ".hh", ".hxx", ".hpp"}:
            errors.append(f"{rel}: header files must live under include/, not src/")
        if path.suffix in {".h", ".hh", ".hxx"}:
            continue
        lines = path.read_text(encoding="utf-8").splitlines()

        if path.suffix in {".hpp", ".cpp"} and len(lines) > MAX_LINES:
            errors.append(f"{rel}: {len(lines)} lines (limit {MAX_LINES})")

        head = "\n".join(lines[:5])
        if SPDX_MARKER not in head:
            errors.append(f"{rel}: missing {SPDX_MARKER} header")

        mod = module_of(path)
        if mod in LAYER_DEPS and path.suffix in {".hpp", ".cpp"}:
            allowed = LAYER_DEPS[mod]
            for lineno, line in enumerate(lines, 1):
                m = INCLUDE_RE.match(line)
                if m and m.group(1) not in allowed:
                    errors.append(
                        f"{rel}:{lineno}: module '{mod}' must not include "
                        f"'meshx/{m.group(1)}/...'"
                    )
                if mod == "gui" and path.name != "design_tokens.cpp":
                    if HEX_COLOR_RE.search(line):
                        errors.append(
                            f"{rel}:{lineno}: hardcoded hex color literal outside design_tokens.cpp"
                        )
                    if "QInputDialog" in line:
                        errors.append(
                            f"{rel}:{lineno}: QInputDialog forbidden in GUI (use Inspector / MaterialsPanel)"
                        )

    exp_dir = ROOT / ".agents" / "experience"
    exp_index = exp_dir / "INDEX.tsv"
    if exp_index.exists():
        idx_lines = [ln for ln in exp_index.read_text(encoding="utf-8").splitlines() if ln.strip()]
        idx_ids: set[str] = set()
        for ln in idx_lines[1:]:
            cols = ln.split("\t")
            if cols and re.fullmatch(r"EXP-\d{3}", cols[0]):
                idx_ids.add(cols[0])
                if not (exp_dir / f"{cols[0]}.md").is_file():
                    errors.append(f".agents/experience/INDEX.tsv: missing card {cols[0]}.md")
        for card in sorted(exp_dir.glob("EXP-*.md")):
            card_lines = card.read_text(encoding="utf-8").splitlines()
            if len(card_lines) > 60:
                errors.append(f"{card.relative_to(ROOT)}: {len(card_lines)} lines (limit 60)")
            if card.stem not in idx_ids:
                errors.append(f"{card.relative_to(ROOT)}: missing row in .agents/experience/INDEX.tsv")

    if errors:
        print("Hygiene check FAILED:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    print("Hygiene check passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
