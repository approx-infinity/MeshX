# SPDX-License-Identifier: BSD-3-Clause
"""Subprocess orchestrator for comparing MeshX, cad_to_dagmc, and Stellarmesh."""

from __future__ import annotations

import argparse
import csv
import importlib.util
import json
from pathlib import Path
import statistics
import subprocess
import sys
import time
from typing import Any


ROOT = Path(__file__).resolve().parent
RUNNER_SCRIPTS: dict[str, tuple[Path, tuple[str, ...]]] = {
    "meshx": (ROOT / "runners" / "run_meshx.py", ("meshx",)),
    "cad_to_dagmc": (ROOT / "runners" / "run_cad_to_dagmc.py", ("cad_to_dagmc", "gmsh")),
    "stellarmesh": (ROOT / "runners" / "run_stellarmesh.py", ("stellarmesh",)),
}


def _has_modules(mods: tuple[str, ...]) -> list[str]:
    return [m for m in mods if importlib.util.find_spec(m) is None]


def _run_once(
    script: Path,
    metadata: Path,
    out_h5m: Path,
    out_tet: Path | None,
    track: str,
    max_mesh_size: float,
    min_mesh_size: float,
    angular_deg: float,
    threads: int,
    graveyard: bool,
    timeout_s: int,
) -> dict[str, Any]:
    cmd = [
        sys.executable,
        str(script),
        "--metadata",
        str(metadata),
        "--output",
        str(out_h5m),
        "--track",
        track,
        "--max-mesh-size",
        str(max_mesh_size),
        "--min-mesh-size",
        str(min_mesh_size),
        "--angular-deg",
        str(angular_deg),
        "--threads",
        str(threads),
    ]
    if out_tet is not None:
        cmd += ["--tet-output", str(out_tet)]
    if graveyard:
        cmd.append("--graveyard")

    t0 = time.perf_counter()
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout_s)
    wall_s = time.perf_counter() - t0
    if proc.returncode != 0:
        raise RuntimeError(
            f"Runner {script.name} failed (rc={proc.returncode}):\n{proc.stderr.strip()}"
        )

    for line in proc.stdout.splitlines():
        if line.startswith("BENCH_JSON:"):
            payload = json.loads(line[len("BENCH_JSON:") :])
            payload["subprocess_wall_s"] = wall_s
            return payload
    raise RuntimeError(f"Runner {script.name} produced no BENCH_JSON output:\n{proc.stdout}")


def _write_summary(records: list[dict[str, Any]], out_dir: Path) -> None:
    grouped: dict[tuple[str, str, float, int], list[dict[str, Any]]] = {}
    for r in records:
        key = (r["tool"], r["track"], float(r["max_mesh_size"]), int(r["threads"]))
        grouped.setdefault(key, []).append(r)

    summary_rows: list[dict[str, Any]] = []
    for (tool, track, hmax, threads), grp in sorted(grouped.items()):
        ok_grp = [g for g in grp if g.get("status", "ok") == "ok"]
        if not ok_grp:
            summary_rows.append(
                {
                    "tool": tool,
                    "version": grp[0].get("version", ""),
                    "track": track,
                    "max_mesh_size_cm": hmax,
                    "threads": threads,
                    "runs": 0,
                    "status": f"FAILED: {grp[0].get('error', 'unknown')}",
                    "median_total_s": "",
                    "min_total_s": "",
                    "max_total_s": "",
                    "median_wall_s": "",
                    "peak_rss_mb": "",
                    "triangles": "",
                    "tets": "",
                    "h5m_mb": "",
                    "vol_err_pct": "",
                    "max_vol_err_pct": "",
                    "flipped_edges": "",
                    "openmc_pps": "",
                    "openmc_lost": "",
                }
            )
            continue
        totals = [g["phases_s"]["total"] for g in ok_grp]
        walls = [g["subprocess_wall_s"] for g in ok_grp]
        rss = [g["peak_rss_mb"] for g in ok_grp]
        ev = ok_grp[-1].get("eval", {})
        summary_rows.append(
            {
                "tool": tool,
                "version": ok_grp[0].get("version", ""),
                "track": track,
                "max_mesh_size_cm": hmax,
                "threads": threads,
                "runs": len(ok_grp),
                "status": "ok",
                "median_total_s": round(statistics.median(totals), 3),
                "min_total_s": round(min(totals), 3),
                "max_total_s": round(max(totals), 3),
                "median_wall_s": round(statistics.median(walls), 3),
                "peak_rss_mb": round(max(rss), 1),
                "triangles": ev.get("triangle_count", ""),
                "tets": ev.get("tet_count", ok_grp[-1].get("tet_count", "")),
                "h5m_mb": ev.get("surface_h5m_mb", ""),
                "vol_err_pct": ev.get("total_volume_err_pct", ""),
                "max_vol_err_pct": ev.get("max_abs_volume_err_pct", ""),
                "flipped_edges": ev.get("flipped_winding_edges", ""),
                "openmc_pps": ev.get("openmc_particles_per_sec", ""),
                "openmc_lost": ev.get("openmc_lost_particles", ""),
            }
        )

    csv_path = out_dir / "summary.csv"
    if summary_rows:
        with csv_path.open("w", newline="", encoding="utf-8") as fh:
            writer = csv.DictWriter(fh, fieldnames=list(summary_rows[0].keys()))
            writer.writeheader()
            writer.writerows(summary_rows)

    md_lines = [
        "# Simple Tokamak Benchmark Summary",
        "",
        "| Tool | Track | Max Size (cm) | Threads | Median Total (s) | Min..Max (s) | Peak RSS (MB) | Triangles | Tets | Total Vol Err (%) | Max Vol Err (%) | Flipped Edges | OpenMC (p/s) |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in summary_rows:
        if row["status"] != "ok":
            md_lines.append(
                f"| {row['tool']} | {row['track']} | {row['max_mesh_size_cm']} | "
                f"{row['threads']} | {row['status']} | - | - | - | - | - | - | - | - |"
            )
            continue
        md_lines.append(
            f"| {row['tool']} ({row['version']}) | {row['track']} | {row['max_mesh_size_cm']} | "
            f"{row['threads']} | {row['median_total_s']:.3f} | "
            f"{row['min_total_s']:.3f}..{row['max_total_s']:.3f} | {row['peak_rss_mb']:.1f} | "
            f"{row['triangles']} | {row['tets']} | {row['vol_err_pct']} | "
            f"{row['max_vol_err_pct']} | {row['flipped_edges']} | {row['openmc_pps']} |"
        )
    (out_dir / "summary.md").write_text("\n".join(md_lines) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--metadata", type=Path, default=ROOT / "artifacts" / "metadata.json")
    ap.add_argument("--results-dir", type=Path, default=ROOT / "results")
    ap.add_argument("--tools", nargs="+", default=["meshx", "cad_to_dagmc", "stellarmesh"])
    ap.add_argument("--tracks", nargs="+", choices=("surface", "volume"), default=["surface", "volume"])
    ap.add_argument("--mesh-sizes", nargs="+", type=float, default=[25.0])
    ap.add_argument("--min-mesh-size", type=float, default=5.0)
    ap.add_argument("--angular-deg", type=float, default=15.0)
    ap.add_argument("--threads", nargs="+", type=int, default=[1])
    ap.add_argument("--runs", type=int, default=5)
    ap.add_argument("--warmups", type=int, default=1)
    ap.add_argument("--timeout", type=int, default=300, help="Per-run subprocess timeout in seconds")
    ap.add_argument("--graveyard", action="store_true")
    ap.add_argument("--openmc", action="store_true", help="Also run OpenMC transport check on outputs")
    args = ap.parse_args()

    meta_path = args.metadata.resolve()
    if not meta_path.exists():
        print(
            f"Frozen geometry metadata not found at {meta_path}.\n"
            f"Run: python3 {ROOT / 'prepare_geometry.py'}",
            file=sys.stderr,
        )
        return 2

    metadata = json.loads(meta_path.read_text(encoding="utf-8"))
    args.results_dir.mkdir(parents=True, exist_ok=True)
    can_eval_moab = importlib.util.find_spec("pymoab") is not None
    if can_eval_moab:
        from evaluate_h5m import evaluate
    else:
        print("Note: pymoab not installed; skipping post-run H5M geometric evaluation.", file=sys.stderr)

    all_records: list[dict[str, Any]] = []
    for tool in args.tools:
        if tool not in RUNNER_SCRIPTS:
            print(f"Unknown tool: {tool}", file=sys.stderr)
            return 2
        script, deps = RUNNER_SCRIPTS[tool]
        missing = _has_modules(deps)
        if missing:
            print(f"[SKIP] {tool}: missing Python packages {missing}", file=sys.stderr)
            continue

        for track in args.tracks:
            for hmax in args.mesh_sizes:
                for nthreads in args.threads:
                    run_dir = args.results_dir / f"{tool}_{track}_h{hmax:g}_t{nthreads}"
                    out_h5m = run_dir / "surface.h5m"
                    tet_ext = ".vtk" if tool == "cad_to_dagmc" else ".h5m"
                    out_tet = (run_dir / f"volume{tet_ext}") if track == "volume" else None

                    try:
                        for w in range(args.warmups):
                            print(f"[WARMUP {w + 1}/{args.warmups}] {tool} track={track} hmax={hmax} t={nthreads}")
                            _run_once(
                                script, meta_path, out_h5m, out_tet, track,
                                hmax, args.min_mesh_size, args.angular_deg, nthreads, args.graveyard, args.timeout,
                            )

                        for r in range(args.runs):
                            print(f"[RUN {r + 1}/{args.runs}] {tool} track={track} hmax={hmax} t={nthreads}")
                            rec = _run_once(
                                script, meta_path, out_h5m, out_tet, track,
                                hmax, args.min_mesh_size, args.angular_deg, nthreads, args.graveyard, args.timeout,
                            )
                            rec["status"] = "ok"
                            if r == args.runs - 1 and can_eval_moab:
                                rec["eval"] = evaluate(
                                    out_h5m,
                                    metadata,
                                    tet_path=out_tet,
                                    with_openmc=args.openmc,
                                )
                            all_records.append(rec)
                    except Exception as exc:
                        short_err = str(exc).splitlines()[-1] if str(exc).splitlines() else str(exc)
                        print(f"[FAIL] {tool} track={track} hmax={hmax} t={nthreads}: {short_err}", file=sys.stderr)
                        all_records.append(
                            {
                                "tool": tool,
                                "track": track,
                                "max_mesh_size": hmax,
                                "threads": nthreads,
                                "status": "failed",
                                "error": short_err,
                                "detail": str(exc),
                            }
                        )

    if not all_records:
        print("No benchmark tools were runnable in the current environment.", file=sys.stderr)
        return 1

    (args.results_dir / "raw_runs.json").write_text(
        json.dumps(all_records, indent=2) + "\n", encoding="utf-8"
    )
    _write_summary(all_records, args.results_dir)
    print("\n" + (args.results_dir / "summary.md").read_text(encoding="utf-8"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
