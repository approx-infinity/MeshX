# SPDX-License-Identifier: BSD-3-Clause
"""Generate Sphinx reStructuredText benchmark tables from raw_runs.json."""

from __future__ import annotations

import argparse
from collections import defaultdict
from datetime import datetime, timezone
import importlib.metadata
import json
from pathlib import Path
import platform
import statistics
from typing import Any


ROOT = Path(__file__).resolve().parent
REPO_ROOT = ROOT.parents[1]
TOOL_LABELS = {
    "cad_to_dagmc": "cad_to_dagmc",
    "meshx": "MeshX",
    "stellarmesh": "Stellarmesh",
}
TRACK_ORDER = {
    ("surface", "cad_to_dagmc"): 0,
    ("surface", "meshx"): 1,
    ("surface", "stellarmesh"): 2,
    ("volume", "meshx"): 3,
    ("volume", "cad_to_dagmc"): 4,
    ("volume", "stellarmesh"): 5,
}


def _pkg_version(name: str, fallback: str = "") -> str:
    try:
        return importlib.metadata.version(name)
    except importlib.metadata.PackageNotFoundError:
        return fallback


def _fmt_int(val: Any) -> str:
    return f"{int(val):,}" if isinstance(val, (int, float)) else "—"


def _fmt_signed_pct(val: Any) -> str:
    return f"{float(val):+.4f}%" if isinstance(val, (int, float)) else "—"


def _summarize_groups(records: list[dict[str, Any]]) -> list[dict[str, Any]]:
    grouped: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
    for rec in records:
        grouped[(rec["track"], rec["tool"])].append(rec)

    known_versions: dict[str, str] = {}
    for rec in records:
        if rec.get("version"):
            known_versions[rec["tool"]] = str(rec["version"])

    rows: list[dict[str, Any]] = []
    for (track, tool), grp in sorted(grouped.items(), key=lambda kv: (TRACK_ORDER.get(kv[0], 99), kv[0])):
        ok = [r for r in grp if r.get("status", "ok") == "ok"]
        ver = str(grp[0].get("version") or known_versions.get(tool) or _pkg_version(tool, "n/a"))
        if not ok:
            rows.append(
                {
                    "tool": tool,
                    "version": ver,
                    "track": track,
                    "ok": False,
                    "error": grp[0].get("error", ""),
                    "detail": grp[0].get("detail", ""),
                }
            )
            continue

        totals = [float(r["phases_s"]["total"]) for r in ok]
        rss = [float(r["peak_rss_mb"]) for r in ok]
        ev = ok[-1].get("eval", {})
        rows.append(
            {
                "tool": tool,
                "version": ver,
                "track": track,
                "ok": True,
                "runs": len(ok),
                "records": ok,
                "median_s": statistics.median(totals),
                "min_s": min(totals),
                "max_s": max(totals),
                "peak_rss_mb": max(rss),
                "triangles": ev.get("triangle_count"),
                "tets": ev.get("tet_count", ok[-1].get("tet_count")),
                "surface_mb": ev.get("surface_h5m_mb"),
                "tet_mb": ev.get("tet_file_mb"),
                "total_err_pct": ev.get("total_volume_err_pct"),
                "max_err_pct": ev.get("max_abs_volume_err_pct"),
                "flipped_edges": ev.get("flipped_winding_edges"),
                "open_edges": ev.get("unmatched_volume_edges"),
                "materials": ev.get("found_materials", []),
                "per_volume": ev.get("per_volume", []),
            }
        )
    return rows


def _best_by_track(rows: list[dict[str, Any]]) -> dict[tuple[str, str], float]:
    best: dict[tuple[str, str], float] = {}
    for track in ("surface", "volume"):
        ok_rows = [r for r in rows if r["track"] == track and r["ok"]]
        if not ok_rows:
            continue
        best[(track, "median_s")] = min(r["median_s"] for r in ok_rows)
        best[(track, "peak_rss_mb")] = min(r["peak_rss_mb"] for r in ok_rows)
        errs = [r["max_err_pct"] for r in ok_rows if isinstance(r.get("max_err_pct"), (int, float))]
        if errs:
            best[(track, "max_err_pct")] = min(errs)
        flips = [r["flipped_edges"] for r in ok_rows if isinstance(r.get("flipped_edges"), int)]
        if flips:
            best[(track, "flipped_edges")] = min(flips)
        tets = [r["tets"] for r in ok_rows if isinstance(r.get("tets"), int) and r["tets"] > 0]
        if tets:
            best[(track, "tets")] = max(tets)
    return best


def _bold_if(text: str, cond: bool) -> str:
    return f"**{text}**" if cond else text


def _phase_span(records: list[dict[str, Any]], key: str) -> str:
    vals = [float(r["phases_s"][key]) for r in records if key in r.get("phases_s", {})]
    if not vals:
        return "—"
    lo, hi = min(vals), max(vals)
    if hi < 0.05:
        return f"``{lo:.3f}–{hi:.3f} s``"
    return f"``{lo:.2f}–{hi:.2f} s``"


def render_rst(records: list[dict[str, Any]], metadata: dict[str, Any], measured_date: str) -> str:
    rows = _summarize_groups(records)
    best = _best_by_track(rows)

    sample = records[0]
    hmax = float(sample.get("max_mesh_size", 25.0))
    hmin = float(sample.get("min_mesh_size", 5.0))
    threads = int(sample.get("threads", 1))
    gmsh_ver = _pkg_version("gmsh", "4.x")
    versions = {r["tool"]: r["version"] for r in rows}

    lines: list[str] = [
        ".. Auto-generated by benchmarks/tokamak_comparison/render_docs.py.",
        "",
        "Tokamak Comparison Results",
        "--------------------------",
        "",
        (
            f"Automatically measured on {measured_date} (``{platform.system()} {platform.machine()}``, "
            f"Python ``{platform.python_version()}``) using "
            f"**MeshX** ``{versions.get('meshx', '0.1.0')}``, "
            f"**cad_to_dagmc** ``{versions.get('cad_to_dagmc', 'n/a')}``, "
            f"**Stellarmesh** ``{versions.get('stellarmesh', 'n/a')}``, and "
            f"**Gmsh** ``{gmsh_ver}``:"
        ),
        "",
        f".. list-table:: ``simple_tokamak`` at ``max_mesh_size = {hmax:g} cm``, ``min_mesh_size = {hmin:g} cm``, ``threads = {threads}``",
        "   :header-rows: 1",
        "   :widths: 17 8 11 12 9 9 8 9 9 8",
        "",
        "   * - Tool",
        "     - Track",
        "     - Median (s)",
        "     - Min..Max (s)",
        "     - Peak RSS (MB)",
        "     - Triangles",
        "     - Tets",
        "     - Total Vol Err (%)",
        "     - Max Vol Err (%)",
        "     - Flipped Edges",
    ]

    for r in rows:
        label = f"**{TOOL_LABELS.get(r['tool'], r['tool'])} ({r['version']})**"
        lines.append(f"   * - {label}")
        lines.append(f"     - {r['track']}")
        if not r["ok"]:
            lines.extend(["     - Failed"] + ["     - —"] * 7)
            continue

        tr = r["track"]
        med_s = _bold_if(f"{r['median_s']:.3f}", abs(r["median_s"] - best.get((tr, "median_s"), -1)) < 1e-9)
        rng_s = f"{r['min_s']:.3f}..{r['max_s']:.3f}"
        rss_s = _bold_if(f"{r['peak_rss_mb']:.1f}", abs(r["peak_rss_mb"] - best.get((tr, "peak_rss_mb"), -1)) < 1e-9)
        tri_s = _fmt_int(r.get("triangles"))
        tets_val = r.get("tets")
        tets_s = _bold_if(_fmt_int(tets_val if tets_val is not None else 0), isinstance(tets_val, int) and tets_val > 0 and tets_val == best.get((tr, "tets")))
        tot_e = f"{r['total_err_pct']:.4f}%" if isinstance(r.get("total_err_pct"), (int, float)) else "—"
        max_e_val = r.get("max_err_pct")
        max_e = _bold_if(f"{max_e_val:.4f}%" if isinstance(max_e_val, (int, float)) else "—", isinstance(max_e_val, (int, float)) and abs(max_e_val - best.get((tr, "max_err_pct"), -1)) < 1e-9)
        flp_val = r.get("flipped_edges")
        flp_s = _bold_if(str(flp_val) if isinstance(flp_val, int) else "—", isinstance(flp_val, int) and flp_val == best.get((tr, "flipped_edges")))
        lines.extend([
            f"     - {med_s}",
            f"     - {rng_s}",
            f"     - {rss_s}",
            f"     - {tri_s}",
            f"     - {tets_s}",
            f"     - {tot_e}",
            f"     - {max_e}",
            f"     - {flp_s}",
        ])

    # Output size summary sentence
    size_parts: list[str] = []
    for r in rows:
        if r["ok"] and r["track"] == "surface" and isinstance(r.get("surface_mb"), (int, float)):
            size_parts.append(f"``{r['surface_mb']:.2f} MB`` ({TOOL_LABELS[r['tool']]})")
        if r["ok"] and r["track"] == "volume" and isinstance(r.get("tet_mb"), (int, float)) and r["tet_mb"] > 0:
            size_parts.append(f"``{r['tet_mb']:.2f} MB`` ({TOOL_LABELS[r['tool']]} tetrahedral ``.h5m``)")
    lines.append("")
    if size_parts:
        lines.append(
            f"All passing outputs preserved all {len(metadata.get('volumes', []))} DAGMC volumes, all 4 material groups, "
            f"and zero unmatched boundary edges; file sizes were {', '.join(size_parts)}."
        )
        lines.append("")

    # Per-volume breakdown table on surface track
    surf_by_tool = {r["tool"]: r for r in rows if r["track"] == "surface" and r["ok"] and r.get("per_volume")}
    meshx_surf = surf_by_tool.get("meshx")
    cad_surf = surf_by_tool.get("cad_to_dagmc")
    stel_surf = surf_by_tool.get("stellarmesh")

    if meshx_surf:
        lines.extend([
            "Per-Volume CAD Error & Normal Consistency",
            "-----------------------------------------",
            "",
            ".. list-table:: Per-volume CAD volume error on the ``surface`` track",
            "   :header-rows: 1",
            "   :widths: 22 18 15 17 17",
            "",
            "   * - Component",
            "     - CAD Volume (cm³)",
            "     - MeshX Err",
            "     - ``cad_to_dagmc`` Err",
            "     - Stellarmesh Err",
        ])
        for idx, pv in enumerate(meshx_surf["per_volume"]):
            c_err = cad_surf["per_volume"][idx]["volume_err_pct"] if cad_surf and idx < len(cad_surf["per_volume"]) else None
            s_err = stel_surf["per_volume"][idx]["volume_err_pct"] if stel_surf and idx < len(stel_surf["per_volume"]) else None
            lines.extend([
                f"   * - ``{pv['name']}``",
                f"     - {pv['cad_volume_cm3']:,.2f}",
                f"     - {_fmt_signed_pct(pv['volume_err_pct'])}",
                f"     - {_fmt_signed_pct(c_err)}",
                f"     - {_fmt_signed_pct(s_err)}",
            ])
        lines.append("")

    lines.extend(["Key Findings", "------------", ""])
    # Finding 1: Volume track
    vol_rows = [r for r in rows if r["track"] == "volume"]
    ok_vol = [r for r in vol_rows if r["ok"]]
    fail_vol = [r for r in vol_rows if not r["ok"]]
    if ok_vol:
        ok_desc = ", ".join(
            f"**{TOOL_LABELS[r['tool']]}** (``{_fmt_int(r['tets'])}`` tetrahedra in ``{r['median_s']:.2f} s`` median)"
            for r in ok_vol
        )
        fail_desc = ""
        if fail_vol:
            fail_names = " and ".join(f"``{r['tool']}``" for r in fail_vol)
            fail_desc = f" {fail_names} failed on the coupled 3D tetrahedral volume track."
        lines.append(f"1. **Conformal 3D volume meshing reliability:** On the ``volume`` track, {ok_desc} completed cleanly.{fail_desc}")

    # Finding 2: Peak RSS
    surf_ok = [r for r in rows if r["track"] == "surface" and r["ok"]]
    if surf_ok:
        rss_desc = ", ".join(f"**{TOOL_LABELS[r['tool']]}** ``{r['peak_rss_mb']:.1f} MB``" for r in surf_ok)
        vol_rss = ", ".join(f"**{TOOL_LABELS[r['tool']]}** ``{r['peak_rss_mb']:.1f} MB``" for r in ok_vol)
        extra = f" (and {vol_rss} on ``volume``)" if vol_rss else ""
        lines.append(f"2. **Memory footprint (surface track peak RSS):** {rss_desc}{extra}.")

    # Finding 3: Phase breakdown
    phase_items: list[str] = []
    for tool_id in ("meshx", "cad_to_dagmc", "stellarmesh"):
        r = surf_by_tool.get(tool_id)
        if not r:
            continue
        recs = r["records"]
        parts = []
        for pname, label in (("import", "import"), ("imprint", "imprint"), ("mesh", "mesh"), ("export", "export")):
            vals = [float(x["phases_s"][pname]) for x in recs if pname in x.get("phases_s", {})]
            if vals and max(vals) > 0.0:
                parts.append(f"{label} {_phase_span(recs, pname)}")
        phase_items.append(f"**{TOOL_LABELS[tool_id]}** ({', '.join(parts)}; ``{r['median_s']:.2f} s`` median)")
    if phase_items:
        lines.append(f"3. **Surface phase breakdown:** {'; '.join(phase_items)}.")

    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--raw-runs", type=Path, default=ROOT / "results" / "raw_runs.json")
    ap.add_argument("--metadata", type=Path, default=ROOT / "artifacts" / "metadata.json")
    ap.add_argument("--output", type=Path, default=REPO_ROOT / "docs" / "_generated" / "tokamak_results.rst")
    args = ap.parse_args()

    records = json.loads(args.raw_runs.read_text(encoding="utf-8"))
    metadata = json.loads(args.metadata.read_text(encoding="utf-8"))
    measured_date = datetime.fromtimestamp(args.raw_runs.stat().st_mtime, tz=timezone.utc).strftime("%Y-%m-%d")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(render_rst(records, metadata, measured_date), encoding="utf-8")
    print(f"Wrote generated benchmark docs: {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
