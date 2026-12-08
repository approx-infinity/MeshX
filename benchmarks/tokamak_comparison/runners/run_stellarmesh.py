# SPDX-License-Identifier: BSD-3-Clause
"""Subprocess benchmark runner for Stellarmesh on the frozen simple_tokamak STEP."""

from __future__ import annotations

import importlib.metadata
import os
from pathlib import Path
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from common import build_runner_parser, emit_result, load_metadata


def main() -> int:
    ap = build_runner_parser("stellarmesh")
    args = ap.parse_args()
    if args.input_format != "step":
        print("stellarmesh runner uses STEP input; ignoring --input-format=brep", file=sys.stderr)

    os.environ["OMP_NUM_THREADS"] = str(max(1, args.threads))
    import gmsh
    from OCP.BRepTools import BRepTools
    from OCP.Interface import Interface_Static
    from OCP.STEPControl import STEPControl_Writer
    import stellarmesh as sm

    meta = load_metadata(args.metadata)
    step_path = Path(meta["step_path"])
    materials = [v["material"] for v in meta["volumes"]]
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.tet_output:
        args.tet_output.parent.mkdir(parents=True, exist_ok=True)

    # Read CM STEP at 1:1 scale in OCCT (matching cm coordinates).
    _ = STEPControl_Writer()
    Interface_Static.SetCVal_s("xstep.cascade.unit", "CM")

    t0 = time.perf_counter()
    geom = sm.Geometry.from_step(str(step_path), material_names=materials)
    t1 = time.perf_counter()

    geom = geom.imprint()
    t2 = time.perf_counter()

    # Use BREP file transfer for Gmsh OCC import to avoid OCCT C++ ABI mismatch
    # between PyPI cadquery-ocp (7.9.x) and python-gmsh's bundled OCCT.
    addr_to_shape = {s._address(): s for s in geom.solids}
    orig_native = gmsh.model.occ.import_shapes_native_pointer
    import_mode = "brep_transfer"

    def _brep_import_native(ptr: int):
        shape = addr_to_shape.get(ptr)
        if shape is None:
            return orig_native(ptr)
        with tempfile.NamedTemporaryFile(suffix=".brep") as tmp:
            BRepTools.Write_s(shape, tmp.name)
            return gmsh.model.occ.import_shapes(tmp.name)

    gmsh.model.occ.import_shapes_native_pointer = _brep_import_native

    tet_out = None
    try:
        surf_opts = sm.GmshSurfaceOptions(
            min_mesh_size=args.min_mesh_size,
            max_mesh_size=args.max_mesh_size,
            algorithm2d=sm.GmshSurfaceAlgo.DELAUNAY,
            num_threads=max(1, args.threads),
        )
        surf_mesh = sm.SurfaceMesh.from_geometry(geom, surf_opts)
        if args.track == "volume":
            vol_opts = sm.GmshVolumeOptions(
                min_mesh_size=args.min_mesh_size,
                max_mesh_size=args.max_mesh_size,
                algorithm2d=sm.GmshSurfaceAlgo.DELAUNAY,
                algorithm3d=sm.GmshVolumeAlgo.HXT,
                num_threads=max(1, args.threads),
            )
            vol_mesh = sm.VolumeMesh.from_geometry(geom, vol_opts)
        else:
            vol_mesh = None
        t3 = time.perf_counter()

        sm.DAGMCModel.from_mesh(surf_mesh).write(str(args.output))
        if vol_mesh is not None:
            tet_out = args.tet_output or args.output.with_name("volume.h5m")
            sm.MOABVolumeModel.from_mesh(vol_mesh).write(str(tet_out))
        t4 = time.perf_counter()
    finally:
        gmsh.model.occ.import_shapes_native_pointer = orig_native

    try:
        version = importlib.metadata.version("stellarmesh")
    except importlib.metadata.PackageNotFoundError:
        version = getattr(sm, "__version__", "unknown")

    emit_result(
        {
            "tool": "stellarmesh",
            "version": version,
            "track": args.track,
            "input_format": "step",
            "import_mode": import_mode,
            "max_mesh_size": args.max_mesh_size,
            "min_mesh_size": args.min_mesh_size,
            "angular_deg": args.angular_deg,
            "threads": args.threads,
            "graveyard": False,
            "phases_s": {
                "import": t1 - t0,
                "imprint": t2 - t1,
                "mesh": t3 - t2,
                "verify": 0.0,
                "export": t4 - t3,
                "total": t4 - t0,
            },
            "output_h5m": str(args.output),
            "output_tet": str(tet_out) if tet_out else None,
        }
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
