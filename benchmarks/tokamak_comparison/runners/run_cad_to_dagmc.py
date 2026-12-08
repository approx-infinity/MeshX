# SPDX-License-Identifier: BSD-3-Clause
"""Subprocess benchmark runner for cad_to_dagmc on the frozen simple_tokamak STEP."""

from __future__ import annotations

import importlib.metadata
import os
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import build_runner_parser, emit_result, load_metadata


def main() -> int:
    ap = build_runner_parser("cad_to_dagmc")
    args = ap.parse_args()
    if args.input_format != "step":
        print("cad_to_dagmc runner uses STEP input; ignoring --input-format=brep", file=sys.stderr)

    os.environ["OMP_NUM_THREADS"] = str(max(1, args.threads))
    from cad_to_dagmc import CadToDagmc

    meta = load_metadata(args.metadata)
    step_path = Path(meta["step_path"])
    materials = [v["material"] for v in meta["volumes"]]
    args.output.parent.mkdir(parents=True, exist_ok=True)

    tet_out: Path | None = None
    if args.track == "volume":
        tet_out = args.tet_output or args.output.with_name("volume.vtk")
        if tet_out.suffix.lower() == ".h5m":
            tet_out = tet_out.with_suffix(".vtk")
        tet_out.parent.mkdir(parents=True, exist_ok=True)

    t0 = time.perf_counter()
    model = CadToDagmc()
    # simple_tokamak.step is in CM; CadQuery reads STEP into MM (10x), so scale_factor=0.1 -> cm.
    model.add_stp_file(
        filename=str(step_path),
        scale_factor=0.1,
        material_tags=materials,
    )
    t1 = time.perf_counter()

    kwargs: dict[str, object] = {
        "filename": str(args.output),
        "meshing_backend": "gmsh",
        "min_mesh_size": args.min_mesh_size,
        "max_mesh_size": args.max_mesh_size,
        "mesh_algorithm": 5,
        "threads": max(1, args.threads),
        "imprint": max(1, args.threads),
    }
    if tet_out is not None:
        kwargs["unstructured_volumes"] = sorted(set(materials))
        kwargs["umesh_filename"] = str(tet_out)

    model.export_dagmc_h5m_file(**kwargs)
    t2 = time.perf_counter()

    try:
        version = importlib.metadata.version("cad_to_dagmc")
    except importlib.metadata.PackageNotFoundError:
        version = "unknown"

    emit_result(
        {
            "tool": "cad_to_dagmc",
            "version": version,
            "track": args.track,
            "input_format": "step",
            "max_mesh_size": args.max_mesh_size,
            "min_mesh_size": args.min_mesh_size,
            "angular_deg": args.angular_deg,
            "threads": args.threads,
            "graveyard": False,
            "phases_s": {
                "import": t1 - t0,
                "imprint": 0.0,
                "mesh": t2 - t1,
                "verify": 0.0,
                "export": 0.0,
                "total": t2 - t0,
            },
            "output_h5m": str(args.output),
            "output_tet": str(tet_out) if tet_out else None,
        }
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
