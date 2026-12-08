# SPDX-License-Identifier: BSD-3-Clause
"""Shared CLI parsing, metadata loading, and JSON result formatting for runners."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import resource
import sys
from typing import Any


def ensure_env_bin_in_path() -> None:
    bin_dir = str(Path(sys.executable).resolve().parent)
    cur_path = os.environ.get("PATH", "")
    if bin_dir not in cur_path.split(os.pathsep):
        os.environ["PATH"] = f"{bin_dir}{os.pathsep}{cur_path}" if cur_path else bin_dir


def peak_rss_mb() -> float:
    rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    if sys.platform == "darwin":
        return float(rss) / (1024.0 * 1024.0)
    return float(rss) / 1024.0


def build_runner_parser(tool_name: str) -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=f"Benchmark runner for {tool_name}")
    ap.add_argument("--metadata", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True, help="Output surface DAGMC .h5m path")
    ap.add_argument("--tet-output", type=Path, default=None, help="Output volume tet mesh path")
    ap.add_argument("--track", choices=("surface", "volume"), default="surface")
    ap.add_argument("--input-format", choices=("step", "brep"), default="step")
    ap.add_argument("--max-mesh-size", type=float, default=25.0)
    ap.add_argument("--min-mesh-size", type=float, default=5.0)
    ap.add_argument("--angular-deg", type=float, default=15.0)
    ap.add_argument("--threads", type=int, default=1)
    ap.add_argument("--graveyard", action="store_true", help="Include DAGMC graveyard boundary")
    return ap


def load_metadata(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text(encoding="utf-8"))


def emit_result(payload: dict[str, Any]) -> None:
    out = dict(payload)
    out.setdefault("peak_rss_mb", round(peak_rss_mb(), 2))
    print("BENCH_JSON:" + json.dumps(out, sort_keys=True), flush=True)
