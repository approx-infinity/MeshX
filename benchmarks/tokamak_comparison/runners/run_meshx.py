# SPDX-License-Identifier: BSD-3-Clause
"""Subprocess benchmark runner for MeshX on the frozen simple_tokamak CAD."""

from __future__ import annotations

import importlib.metadata
import os
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import build_runner_parser, emit_result, ensure_env_bin_in_path, load_metadata


def main() -> int:
    ap = build_runner_parser("meshx")
    ap.add_argument("--verify", action="store_true", help="Include internal MeshX verify() timing")
    args = ap.parse_args()

    ensure_env_bin_in_path()
    os.environ["OMP_NUM_THREADS"] = str(max(1, args.threads))
    if "MESHX_LIB" not in os.environ:
        rel_lib = Path(__file__).resolve().parents[3] / "build" / "release" / "libmeshx_c.so"
        if rel_lib.exists():
            os.environ["MESHX_LIB"] = str(rel_lib)
    import meshx

    meta = load_metadata(args.metadata)
    cad_path = Path(meta["brep_path"] if args.input_format == "brep" else meta["step_path"])
    vols_meta = meta["volumes"]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.tet_output:
        args.tet_output.parent.mkdir(parents=True, exist_ok=True)

    t0 = time.perf_counter()
    proj = meshx.Project(units=meta.get("units", "cm"))
    proj.import_cad(cad_path)
    proj.rename_volumes([v["name"] for v in vols_meta])
    proj.assign_materials([v["material"] for v in vols_meta])
    t1 = time.perf_counter()

    proj.heal(tolerance=1e-6)
    proj.imprint(overlaps="priority")
    if args.graveyard:
        proj.add_graveyard()
    t2 = time.perf_counter()

    proj.facet(
        angular_deg=args.angular_deg,
        min_mesh_size=args.min_mesh_size,
        max_mesh_size=args.max_mesh_size,
        mesher="gmsh",
        volume_tets=(args.track == "volume"),
    )
    t3 = time.perf_counter()

    vrep = None
    if args.verify:
        vrep = proj.verify(ray_samples=1000)
    t4 = time.perf_counter()

    tet_out = args.tet_output if args.track == "volume" else None
    proj.export_dagmc(h5m_path=args.output, tet_h5m_path=tet_out)
    t5 = time.perf_counter()

    try:
        version = importlib.metadata.version("meshx")
    except importlib.metadata.PackageNotFoundError:
        version = getattr(meshx, "__version__", "editable")

    emit_result(
        {
            "tool": "meshx",
            "version": version,
            "track": args.track,
            "input_format": args.input_format,
            "max_mesh_size": args.max_mesh_size,
            "min_mesh_size": args.min_mesh_size,
            "angular_deg": args.angular_deg,
            "threads": args.threads,
            "graveyard": args.graveyard,
            "phases_s": {
                "import": t1 - t0,
                "imprint": t2 - t1,
                "mesh": t3 - t2,
                "verify": t4 - t3,
                "export": t5 - t4,
                "total": t5 - t0,
            },
            "tet_count": int(proj.tet_count),
            "verify_passed": bool(vrep.passed) if vrep is not None else None,
            "output_h5m": str(args.output),
            "output_tet": str(tet_out) if tet_out else None,
        }
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
