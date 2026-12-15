#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Diff-aware verification gate for MeshX agents and contributors.

Maps changed files to required build targets, CTest suites, Sphinx checks,
and relevant .agents/experience/INDEX.tsv entries to cite.
"""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
EXPERIENCE_INDEX = ROOT / ".agents" / "experience" / "INDEX.tsv"

MODULE_TESTS = {
    "core": {"core_tests"},
    "geom": {"geom_tests", "import_heal_tests", "imprint_tests"},
    "facet": {"faceting_tests", "import_heal_tests", "phase1_spike_tests"},
    "dagmc": {"materials_tags_tests", "h5m_io_tests", "phase1_spike_tests"},
    "fem": {"exodus_io_tests", "fem_refine_tests"},
    "verify": {"verify_tests", "golden_corpus_tests"},
    "render": {"gui_widget_tests", "pipeline_layout_tests"},
    "api": {"api_pipeline_tests", "python_api_tests", "mcp_server_tests"},
    "cli": {"api_pipeline_tests", "mcp_server_tests"},
    "python": {"python_api_tests", "mcp_server_tests"},
    "gui": {"gui_widget_tests", "fem_gui_tests", "agent_bridge_tests", "pipeline_layout_tests"},
}


def changed_files(base: str | None) -> list[str]:
    files: set[str] = set()
    if base:
        out = subprocess.check_output(["git", "diff", "--name-only", base, "--"], cwd=ROOT, text=True)
        files.update(line.strip() for line in out.splitlines() if line.strip())
    porcelain = subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT, text=True)
    for line in porcelain.splitlines():
        if not line.strip():
            continue
        path_part = line[3:].split(" -> ")[-1].strip()
        files.add(path_part)
    return sorted(files)


def detect_areas(files: list[str]) -> tuple[set[str], set[str], bool, bool]:
    areas: set[str] = set()
    tests: set[str] = {"repo_hygiene_tests"}
    needs_docs = False
    full_suite = False

    for rel in files:
        parts = Path(rel).parts
        if not parts:
            continue
        if parts[0] in {"src", "tests"} and len(parts) >= 2 and parts[1] in MODULE_TESTS:
            areas.add(parts[1])
            tests.update(MODULE_TESTS[parts[1]])
        elif parts[0] == "include" and len(parts) >= 3 and parts[2] in MODULE_TESTS:
            areas.add(parts[2])
            tests.update(MODULE_TESTS[parts[2]])
        elif parts[0] == "python":
            areas.add("api")
            tests.update(MODULE_TESTS["python"])
        elif parts[0] == "resources":
            areas.add("gui")
            tests.update(MODULE_TESTS["gui"])
        elif parts[0] == "docs":
            needs_docs = True
        elif parts[0] == "examples":
            areas.add("parastell")
            tests.update({"api_pipeline_tests", "python_api_tests"})
        elif parts[0] == ".github":
            areas.add("docs-ci")
        elif rel in {"CMakeLists.txt", "CMakePresets.json"}:
            full_suite = True
        elif parts[0] in {"tools", ".agents"}:
            areas.add("repo")
    return areas, tests, needs_docs, full_suite


def matching_experiences(areas: set[str]) -> list[str]:
    if not EXPERIENCE_INDEX.exists() or not areas:
        return []
    matches: list[str] = []
    for line in EXPERIENCE_INDEX.read_text(encoding="utf-8").splitlines()[1:]:
        cols = line.split("\t")
        if len(cols) >= 4 and cols[1] in areas:
            matches.append(f"  {cols[0]} [{cols[1]}]: {cols[3]} (enforced by {cols[4]})")
    return matches


def pick_build_dir(explicit: str | None, needs_gui: bool) -> Path | None:
    if explicit:
        p = ROOT / explicit
        return p if (p / "CMakeCache.txt").exists() else None
    candidates = ["build/gui", "build/dev", "build/release"] if not needs_gui else ["build/gui"]
    for cand in candidates:
        p = ROOT / cand
        if (p / "CMakeCache.txt").exists():
            return p
    return None


def run(cmd: list[str], dry_run: bool, env: dict[str, str] | None = None) -> int:
    print(f"==> {' '.join(cmd)}")
    if dry_run:
        return 0
    return subprocess.run(cmd, cwd=ROOT, env=env, check=False).returncode


def main() -> int:
    ap = argparse.ArgumentParser(description="Run targeted MeshX hygiene and tests for modified files.")
    ap.add_argument("--base", help="Compare against a git ref in addition to working tree edits.")
    ap.add_argument("--all", action="store_true", help="Run full CTest suite instead of changed targets.")
    ap.add_argument("--build-dir", help="Explicit CMake build directory (default: auto-detect).")
    ap.add_argument("--dry-run", action="store_true", help="Print planned commands without executing.")
    args = ap.parse_args()

    if run([sys.executable, "tools/check_repo_hygiene.py"], args.dry_run) != 0:
        return 1

    files = changed_files(args.base)
    areas, tests, needs_docs, full_suite = detect_areas(files)
    if args.all:
        full_suite = True

    exps = matching_experiences(areas)
    if exps:
        print("Relevant .agents/experience entries to consult/cite:")
        for item in exps:
            print(item)

    needs_gui = "gui" in areas or "render" in areas or full_suite
    bdir = pick_build_dir(args.build_dir, needs_gui)
    if tests - {"repo_hygiene_tests"} or full_suite:
        if bdir is None:
            preset = "gui" if needs_gui else "dev"
            print(f"No configured build directory found; configure first with: cmake --preset {preset}", file=sys.stderr)
            return 2
        jobs = f"-j{os.cpu_count() or 2}"
        rc = run(["cmake", "--build", str(bdir.relative_to(ROOT)), jobs], args.dry_run)
        if rc != 0:
            return rc

        ctest_cmd = ["ctest", "--test-dir", str(bdir.relative_to(ROOT)), "--output-on-failure"]
        if not full_suite:
            ctest_cmd.extend(["-R", "|".join(sorted(tests))])
        if run(ctest_cmd, args.dry_run) != 0:
            return 1

    if needs_docs:
        sphinx = shutil.which("sphinx-build")
        if sphinx:
            env = os.environ.copy()
            env["PYTHONPATH"] = str(ROOT / "python")
            rc = run(
                [sphinx, "-b", "html", "-W", "-D", "nb_execution_mode=off", "docs", "/tmp/meshx_docs_check"],
                args.dry_run,
                env=env,
            )
            if rc != 0:
                return rc
        else:
            print("Note: sphinx-build not found in PATH; skipping Sphinx -W check.")

    print("verify_change: all selected checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
