# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import sys

import meshx

here = Path(__file__).resolve().parent
input_path = here / ("config.yaml" if "--yaml" in sys.argv else "model.py")

# 1. Load the ParaStell stellarator (Python model or declarative YAML config) in MeshX
proj = meshx.Project(units="cm")
proj.import_cad(input_path)

print(f"Imported from {input_path.name} — initial volumes:")
for v in proj.volumes:
    print(f"  id={v.id:2d}  name={v.name!r:16s}  material={v.material!r:10s}  volume={v.volume:.2f} cm^3")

# 2. Remove interior chamber/plasma void volume so only structural/blanket/coil solids are meshed
for void_name in ("chamber", "plasma", "sol"):
    proj.delete_volumes(void_name)

# 3. Assign reactor material tags consistently across in-vessel components and coils
proj.assign_materials({
    "first_wall": "tungsten",
    "breeder": "Li4SiO4",
    "back_wall": "steel",
    "shield": "steel",
    "vacuum_vessel": "steel",
    "coil_*": "copper",
})

print("\nTagged solid volumes:")
for v in proj.volumes:
    print(f"  id={v.id:2d}  name={v.name!r:16s}  material={v.material!r:10s}  volume={v.volume:.2f} cm^3")

# 4. Heal spline interfaces, run single-pass conformal imprinting, add graveyard, and facet
print("\nHealing spline interfaces...", flush=True)
proj.heal(tolerance=1e-5)
print("Running conformal imprinting...", flush=True)
proj.imprint(fuzzy=1e-4, overlaps="priority")
print("Adding graveyard and generating conformal Gmsh surface + 3D TET mesh...", flush=True)
proj.add_graveyard(margin_abs=100.0, thickness=50.0)
proj.facet(
    angular_deg=15.0,
    min_mesh_size=5.0,
    max_mesh_size=35.0,
    mesher="gmsh",
    volume_tets=True,
    gmsh_algorithm_2d=6,
    gmsh_algorithm_3d=10,
)

report = proj.verify(ray_samples=5000)
print(
    f"\nVerification: passed={report.passed}, watertight={report.watertight}, "
    f"volumes={report.total_volumes}, surfaces={report.total_surfaces}, "
    f"triangles={report.total_triangles}, tets={proj.tet_count}, "
    f"open_edges={report.total_open_edges}, ray_leaks={report.total_ray_leaks}, "
    f"overlaps={report.total_faceted_overlaps}"
)

# 5. Export watertight DAGMC surface .h5m and conformal 3D tetrahedral volume .h5m
surface_h5m = here / "simple_stellarator_surface.h5m"
volume_h5m = here / "simple_stellarator_volume.h5m"
proj.export_dagmc(h5m_path=surface_h5m, tet_h5m_path=volume_h5m)

print(f"Exported surface mesh: {surface_h5m}")
print(f"Exported volume mesh:  {volume_h5m}")
