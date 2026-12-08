# SPDX-License-Identifier: BSD-3-Clause
"""Freeze the simple_tokamak CAD model into deterministic STEP/BREP + metadata.json.

Builds the geometry from examples/simple_tokamak/model.py once outside the
timed benchmark loop so MeshX, cad_to_dagmc, and Stellarmesh all mesh the exact
same 5 solid layers in centimeter coordinates (major_radius = 450 cm).
"""

from __future__ import annotations

import argparse
import importlib.util
import json
from pathlib import Path
import sys
from typing import Any


LAYER_MAPPING: list[tuple[str, str, str]] = [
    ("layer_1", "central_solenoid", "copper"),
    ("layer_2", "tf_coil", "copper"),
    ("layer_3", "first_wall", "tungsten"),
    ("layer_4", "breeder_blanket", "Li4SiO4"),
    ("layer_5", "vacuum_vessel", "steel"),
]


def _load_paramak_result(model_path: Path) -> Any:
    spec = importlib.util.spec_from_file_location("simple_tokamak_model", model_path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Could not load model script: {model_path}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    if not hasattr(mod, "result"):
        raise RuntimeError(f"{model_path} did not define 'result'")
    return mod.result


def _solid_stats_ocp(shape: Any) -> tuple[float, list[float]]:
    from OCP.Bnd import Bnd_Box
    from OCP.BRepBndLib import BRepBndLib
    from OCP.BRepGProp import BRepGProp
    from OCP.GProp import GProp_GProps

    props = GProp_GProps()
    BRepGProp.VolumeProperties_s(shape, props)
    vol = float(props.Mass())

    box = Bnd_Box()
    BRepBndLib.AddOptimal_s(shape, box)
    xmin, ymin, zmin, xmax, ymax, zmax = box.Get()
    return vol, [float(xmin), float(ymin), float(zmin), float(xmax), float(ymax), float(zmax)]


def _merge_bbox(a: list[float] | None, b: list[float]) -> list[float]:
    if a is None:
        return list(b)
    return [
        min(a[0], b[0]),
        min(a[1], b[1]),
        min(a[2], b[2]),
        max(a[3], b[3]),
        max(a[4], b[4]),
        max(a[5], b[5]),
    ]


def _write_brep_compound(ocp_solids: list[Any], out_path: Path) -> None:
    from OCP.BRep import BRep_Builder
    from OCP.BRepTools import BRepTools
    from OCP.TopoDS import TopoDS_Compound

    builder = BRep_Builder()
    comp = TopoDS_Compound()
    builder.MakeCompound(comp)
    for solid in ocp_solids:
        builder.Add(comp, solid)
    if not BRepTools.Write_s(comp, str(out_path)):
        raise RuntimeError(f"Failed to write BREP: {out_path}")


def _write_step_compound(ocp_solids: list[Any], out_path: Path) -> None:
    from OCP.BRep import BRep_Builder
    from OCP.Interface import Interface_Static
    from OCP.STEPControl import STEPControl_AsIs, STEPControl_Writer
    from OCP.TopoDS import TopoDS_Compound

    builder = BRep_Builder()
    comp = TopoDS_Compound()
    builder.MakeCompound(comp)
    for solid in ocp_solids:
        builder.Add(comp, solid)

    # First STEPControl_Writer() initializes OCCT STEP defaults; override units afterward.
    _ = STEPControl_Writer()
    prev_cascade = Interface_Static.CVal_s("xstep.cascade.unit")
    prev_step = Interface_Static.CVal_s("write.step.unit")
    Interface_Static.SetCVal_s("xstep.cascade.unit", "CM")
    Interface_Static.SetCVal_s("write.step.unit", "CM")
    try:
        writer = STEPControl_Writer()
        writer.Transfer(comp, STEPControl_AsIs)
        if writer.Write(str(out_path)) != 1:
            raise RuntimeError(f"Failed to write STEP: {out_path}")
    finally:
        if prev_cascade:
            Interface_Static.SetCVal_s("xstep.cascade.unit", prev_cascade)
        if prev_step:
            Interface_Static.SetCVal_s("write.step.unit", prev_step)


def prepare(model_path: Path, out_dir: Path) -> Path:
    from meshx.cad_extract import extract_solids

    out_dir.mkdir(parents=True, exist_ok=True)
    cad_obj = _load_paramak_result(model_path)
    entries, _ = extract_solids(cad_obj)

    by_name = {entry.name: entry for entry in entries}
    selected_ocp: list[Any] = []
    meta_vols: list[dict[str, Any]] = []
    overall_bbox: list[float] | None = None

    for orig_name, clean_name, material in LAYER_MAPPING:
        if orig_name not in by_name:
            found = sorted(by_name.keys())
            raise RuntimeError(f"Expected {orig_name!r} in {model_path}; found {found}")
        solid = by_name[orig_name].ocp_solid
        vol_cm3, bbox = _solid_stats_ocp(solid)
        overall_bbox = _merge_bbox(overall_bbox, bbox)
        selected_ocp.append(solid)
        meta_vols.append(
            {
                "index": len(meta_vols),
                "source_layer": orig_name,
                "name": clean_name,
                "material": material,
                "cad_volume_cm3": vol_cm3,
                "bbox_cm": bbox,
            }
        )

    brep_path = out_dir / "simple_tokamak.brep"
    step_path = out_dir / "simple_tokamak.step"
    meta_path = out_dir / "metadata.json"

    _write_brep_compound(selected_ocp, brep_path)
    _write_step_compound(selected_ocp, step_path)

    metadata = {
        "source_model": str(model_path),
        "units": "cm",
        "brep_path": str(brep_path),
        "step_path": str(step_path),
        "expected_bbox_cm": overall_bbox,
        "total_cad_volume_cm3": sum(v["cad_volume_cm3"] for v in meta_vols),
        "volumes": meta_vols,
    }
    meta_path.write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")
    return meta_path


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    default_model = repo_root / "examples" / "simple_tokamak" / "model.py"
    default_out = Path(__file__).resolve().parent / "artifacts"

    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--model", type=Path, default=default_model)
    ap.add_argument("--out-dir", type=Path, default=default_out)
    args = ap.parse_args()

    try:
        meta_path = prepare(args.model.resolve(), args.out_dir.resolve())
    except ImportError as exc:
        print(
            f"Missing CAD dependency ({exc}). Activate the benchmark environment first.",
            file=sys.stderr,
        )
        return 2
    print(f"Prepared frozen tokamak benchmark artifacts: {meta_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
