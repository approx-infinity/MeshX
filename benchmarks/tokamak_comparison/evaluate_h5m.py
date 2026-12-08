# SPDX-License-Identifier: BSD-3-Clause
"""Independent MOAB (.h5m) quality evaluator and optional OpenMC transport verifier."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys
import tempfile
import time
from typing import Any


def inspect_h5m_moab(
    h5m_path: Path,
    metadata: dict[str, Any],
    tet_path: Path | None = None,
) -> dict[str, Any]:
    import numpy as np
    from pymoab import core, types

    mb = core.Core()
    mb.load_file(str(h5m_path))
    root = mb.get_root_set()

    verts = mb.get_entities_by_type(root, types.MBVERTEX)
    tris = mb.get_entities_by_type(root, types.MBTRI)
    tets = mb.get_entities_by_type(root, types.MBTET)

    coords = np.asarray(mb.get_coords(verts), dtype=np.float64).reshape(-1, 3) if verts else np.zeros((0, 3))
    bbox = (
        [
            float(coords[:, 0].min()),
            float(coords[:, 1].min()),
            float(coords[:, 2].min()),
            float(coords[:, 0].max()),
            float(coords[:, 1].max()),
            float(coords[:, 2].max()),
        ]
        if len(coords) > 0
        else None
    )

    # Check material groups (mat:<name>)
    cat_tag = mb.tag_get_handle(types.CATEGORY_TAG_NAME)
    name_tag = mb.tag_get_handle(types.NAME_TAG_NAME)
    dim_tag = mb.tag_get_handle(types.GEOM_DIMENSION_TAG_NAME)

    groups = mb.get_entities_by_type_and_tag(root, types.MBENTITYSET, [cat_tag], ["Group"])
    found_materials: set[str] = set()
    for grp in groups:
        try:
            raw_name = mb.tag_get_data(name_tag, [grp], flat=True)[0]
            gname = (raw_name.decode("utf-8", errors="replace") if isinstance(raw_name, bytes) else str(raw_name)).rstrip("\x00")
        except Exception:
            continue
        if gname.startswith("mat:") and not gname.lower().startswith("mat:graveyard"):
            found_materials.add(gname[4:])

    expected_materials = {v["material"] for v in metadata["volumes"]}
    missing_materials = sorted(expected_materials - found_materials)

    # Compute enclosed volume and winding consistency of each DAGMC volume entity set
    id_tag = mb.tag_get_handle(types.GLOBAL_ID_TAG_NAME)
    vol_sets = mb.get_entities_by_type_and_tag(root, types.MBENTITYSET, [cat_tag], ["Volume"])

    def _vol_gid(vs: Any) -> int:
        try:
            return int(mb.tag_get_data(id_tag, [vs], flat=True)[0])
        except Exception:
            return 0

    vol_sets = sorted(vol_sets, key=_vol_gid)
    mesh_volumes: list[float] = []
    per_volume_report: list[dict[str, Any]] = []
    total_flipped_edges = 0
    total_open_edges = 0
    inconsistent_surfaces = 0

    for idx, vs in enumerate(vol_sets):
        child_surfs = mb.get_child_meshsets(vs)
        signed_vol6 = 0.0
        vol_directed_edges: dict[tuple[int, int], int] = {}
        for ss in child_surfs:
            stri = mb.get_entities_by_type(ss, types.MBTRI)
            if not stri:
                continue
            conn = np.asarray(mb.get_connectivity(stri), dtype=np.uint64).reshape(-1, 3)
            tri_pts = np.asarray(
                mb.get_coords(np.asarray(conn.ravel(), dtype=np.uint64)), dtype=np.float64
            ).reshape(-1, 3, 3)
            v0, v1, v2 = tri_pts[:, 0], tri_pts[:, 1], tri_pts[:, 2]
            cross = np.cross(v1, v2)
            sense = 1.0
            try:
                sense_tag = mb.tag_get_handle("GEOM_SENSE_2")
                sdata = mb.tag_get_data(sense_tag, [ss], flat=True)
                if len(sdata) >= 2 and int(sdata[1]) == int(vs):
                    sense = -1.0
            except Exception:
                pass
            signed_vol6 += sense * float(np.sum(np.einsum("ij,ij->i", v0, cross)))

            # Check per-surface winding consistency and closed-volume edge balance
            surf_seen: set[tuple[int, int]] = set()
            surf_bad = 0
            for a, b, c in conn.tolist():
                edges = ((a, b), (b, c), (c, a)) if sense > 0 else ((b, a), (c, b), (a, c))
                for u, w in edges:
                    if (u, w) in surf_seen:
                        surf_bad += 1
                    else:
                        surf_seen.add((u, w))
                    key = (u, w) if u < w else (w, u)
                    vol_directed_edges[key] = vol_directed_edges.get(key, 0) + (1 if u < w else -1)
            if surf_bad > 0:
                inconsistent_surfaces += 1
                total_flipped_edges += surf_bad

        open_in_vol = sum(1 for val in vol_directed_edges.values() if val != 0)
        total_open_edges += open_in_vol
        mvol = abs(signed_vol6) / 6.0
        mesh_volumes.append(mvol)
        if idx < len(metadata["volumes"]):
            vmeta = metadata["volumes"][idx]
            cvol = float(vmeta["cad_volume_cm3"])
            err_pct = (mvol - cvol) / cvol * 100.0 if cvol > 0 else 0.0
            per_volume_report.append(
                {
                    "name": vmeta["name"],
                    "material": vmeta["material"],
                    "mesh_volume_cm3": round(mvol, 2),
                    "cad_volume_cm3": round(cvol, 2),
                    "volume_err_pct": round(err_pct, 4),
                    "open_edges": open_in_vol,
                }
            )

    # Separate volumetric tet file (Track B)
    tet_count = len(tets)
    tet_file_mb = 0.0
    if tet_path and tet_path.exists():
        tet_file_mb = tet_path.stat().st_size / (1024.0 * 1024.0)
        if tet_path.resolve() != h5m_path.resolve():
            if tet_path.suffix.lower() == ".h5m":
                mb_tet = core.Core()
                mb_tet.load_file(str(tet_path))
                tet_count = len(mb_tet.get_entities_by_type(mb_tet.get_root_set(), types.MBTET))
            else:
                try:
                    import meshio

                    m = meshio.read(str(tet_path))
                    tet_count = sum(len(cb.data) for cb in m.cells if cb.type in ("tetra", "tetra10"))
                except Exception:
                    pass

    exp_total = float(metadata["total_cad_volume_cm3"])
    # Exclude graveyard if its bounding-box shell dwarfs CAD volume
    cad_vol_sum = sum(v for v in mesh_volumes if v < exp_total * 2.0) if mesh_volumes else 0.0
    total_vol_err_pct = (
        abs(cad_vol_sum - exp_total) / exp_total * 100.0 if (exp_total > 0 and cad_vol_sum > 0) else None
    )

    exp_bbox = metadata.get("expected_bbox_cm")
    bbox_ok = None
    if bbox and exp_bbox and len(exp_bbox) == 6:
        # Graveyard may expand outer bbox; ensure mesh spans at least the CAD extent (~cm units)
        cad_diag = sum((exp_bbox[i + 3] - exp_bbox[i]) ** 2 for i in range(3)) ** 0.5
        mesh_diag = sum((bbox[i + 3] - bbox[i]) ** 2 for i in range(3)) ** 0.5
        bbox_ok = (0.85 * cad_diag) <= mesh_diag <= (2.5 * cad_diag)

    max_abs_vol_err_pct = (
        max(abs(v["volume_err_pct"]) for v in per_volume_report) if per_volume_report else None
    )

    return {
        "surface_h5m_mb": round(h5m_path.stat().st_size / (1024.0 * 1024.0), 3),
        "tet_file_mb": round(tet_file_mb, 3),
        "vertex_count": int(len(verts)),
        "triangle_count": int(len(tris)),
        "tet_count": int(tet_count),
        "dagmc_volume_sets": int(len(vol_sets)),
        "found_materials": sorted(found_materials),
        "missing_materials": missing_materials,
        "bbox_cm": [round(x, 3) for x in bbox] if bbox else None,
        "bbox_unit_check_ok": bbox_ok,
        "mesh_volume_sum_cm3": round(cad_vol_sum, 3),
        "cad_volume_sum_cm3": round(exp_total, 3),
        "total_volume_err_pct": round(total_vol_err_pct, 4) if total_vol_err_pct is not None else None,
        "max_abs_volume_err_pct": round(max_abs_vol_err_pct, 4) if max_abs_vol_err_pct is not None else None,
        "flipped_winding_edges": int(total_flipped_edges),
        "inconsistent_surfaces": int(inconsistent_surfaces),
        "unmatched_volume_edges": int(total_open_edges),
        "per_volume": per_volume_report,
    }


def run_openmc_check(
    h5m_path: Path,
    batches: int = 10,
    particles: int = 10_000,
) -> dict[str, Any]:
    import openmc
    from openmc_plasma_source import tokamak_source

    copper = openmc.Material(name="copper")
    copper.add_element("Cu", 1.0)
    copper.set_density("g/cm3", 8.96)

    steel = openmc.Material(name="steel")
    steel.add_element("Fe", 0.68, "wo")
    steel.add_element("Cr", 0.17, "wo")
    steel.add_element("Ni", 0.12, "wo")
    steel.add_element("Mo", 0.02, "wo")
    steel.add_element("Mn", 0.01, "wo")
    steel.set_density("g/cm3", 7.9)

    li4sio4 = openmc.Material(name="Li4SiO4")
    li4sio4.add_element("Li", 4.0, enrichment=60.0, enrichment_target="Li6", enrichment_type="ao")
    li4sio4.add_element("Si", 1.0)
    li4sio4.add_element("O", 4.0)
    li4sio4.set_density("g/cm3", 2.39)

    tungsten = openmc.Material(name="tungsten")
    tungsten.add_element("W", 1.0)
    tungsten.set_density("g/cm3", 19.3)

    materials = openmc.Materials([copper, steel, li4sio4, tungsten])
    dagmc_univ = openmc.DAGMCUniverse(filename=str(h5m_path.resolve()), auto_geom_ids=True)
    geometry = openmc.Geometry(root=dagmc_univ.bounded_universe())

    plasma_src = tokamak_source(
        elongation=2.0,
        ion_density_centre=1.09e20,
        ion_density_pedestal=1.09e20,
        ion_density_peaking_factor=1.0,
        ion_density_separatrix=3.0e19,
        ion_temperature_centre=45.9e3,
        ion_temperature_pedestal=6.09e3,
        ion_temperature_separatrix=0.1e3,
        ion_temperature_peaking_factor=8.06,
        ion_temperature_beta=6.0,
        major_radius=450.0,
        minor_radius=150.0,
        pedestal_radius=120.0,
        mode="H",
        shafranov_factor=0.0,
        triangularity=0.55,
        fuel={"D": 0.5, "T": 0.5},
    )
    source = getattr(plasma_src, "source", plasma_src)

    settings = openmc.Settings()
    settings.run_mode = "fixed source"
    settings.batches = batches
    settings.particles = particles
    settings.source = source if isinstance(source, (list, tuple)) else [source]

    with tempfile.TemporaryDirectory(prefix="meshx_openmc_eval_") as tmp:
        tmp_dir = Path(tmp)
        model = openmc.Model(geometry=geometry, materials=materials, settings=settings)
        t0 = time.perf_counter()
        sp_path = model.run(cwd=str(tmp_dir), output=False)
        elapsed_s = time.perf_counter() - t0

        with openmc.StatePoint(sp_path) as sp:
            rate = sp.runtime.get("total", elapsed_s)
            transport_s = sp.runtime.get("transport", elapsed_s)
            particles_total = batches * particles
            pps = particles_total / transport_s if transport_s > 0 else 0.0
            lost = 0
            if hasattr(sp, "n_lost_particles"):
                lost = int(sp.n_lost_particles)

    return {
        "openmc_total_s": round(float(rate), 3),
        "openmc_transport_s": round(float(transport_s), 3),
        "openmc_particles_per_sec": round(float(pps), 1),
        "openmc_lost_particles": lost,
    }


def evaluate(
    h5m_path: Path,
    metadata: dict[str, Any],
    tet_path: Path | None = None,
    with_openmc: bool = False,
    openmc_batches: int = 10,
    openmc_particles: int = 10_000,
) -> dict[str, Any]:
    res = inspect_h5m_moab(h5m_path, metadata, tet_path=tet_path)
    if with_openmc:
        res.update(run_openmc_check(h5m_path, batches=openmc_batches, particles=openmc_particles))
    return res


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--h5m", type=Path, required=True)
    ap.add_argument("--tet", type=Path, default=None)
    ap.add_argument("--metadata", type=Path, required=True)
    ap.add_argument("--openmc", action="store_true")
    ap.add_argument("--batches", type=int, default=10)
    ap.add_argument("--particles", type=int, default=10_000)
    args = ap.parse_args()

    metadata = json.loads(args.metadata.read_text(encoding="utf-8"))
    try:
        report = evaluate(
            args.h5m.resolve(),
            metadata,
            tet_path=args.tet.resolve() if args.tet else None,
            with_openmc=args.openmc,
            openmc_batches=args.batches,
            openmc_particles=args.particles,
        )
    except ImportError as exc:
        print(f"Missing evaluation dependency ({exc})", file=sys.stderr)
        return 2

    print(json.dumps(report, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
