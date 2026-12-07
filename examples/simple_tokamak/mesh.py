# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import meshx

here = Path(__file__).resolve().parent

# 1. Load the Paramak Python model in meshx
proj = meshx.Project(units="cm")
proj.import_cad(here / "model.py")

# 2. Print initial volume names
print("Initial volumes:")
for v in proj.volumes:
    print(f"  id={v.id:2d}  name={v.name!r}  volume={v.volume:.2f} cm^3")

# 3. Remove the plasma volume so only solid components are meshed
proj.delete_volumes("plasma")

# 4. Rename volumes by current name (id or name mappings supported)
proj.rename_volumes({
    "layer_1": "central_solenoid",
    "layer_2": "tf_coil",
    "layer_3": "first_wall",
    "layer_4": "breeder_blanket",
    "layer_5": "vacuum_vessel",
})

# 5. Assign material tags by volume name (or volume id)
proj.assign_materials({
    "central_solenoid": "copper",
    "tf_coil": "copper",
    "first_wall": "tungsten",
    "breeder_blanket": "Li4SiO4",
    "vacuum_vessel": "steel",
})

print("\nRenamed & tagged volumes:")
for v in proj.volumes:
    print(
        f"  id={v.id:2d}  name={v.name!r}  material={v.material!r}  "
        f"volume={v.volume:.2f} cm^3"
    )

# 6. Heal tolerances, imprint interfaces, add graveyard, and mesh (surface + volume tets)
proj.heal(tolerance=1e-6)
proj.imprint(overlaps="priority")
proj.add_graveyard()
proj.facet(
    angular_deg=15.0,
    max_mesh_size=25.0,
    mesher="gmsh",
    volume_tets=True,
)

report = proj.verify(ray_samples=5000)
print(
    f"\nVerification: passed={report.passed}, watertight={report.watertight}, "
    f"volumes={report.total_volumes}, surfaces={report.total_surfaces}, "
    f"triangles={report.total_triangles}, tets={proj.tet_count}, "
    f"open_edges={report.total_open_edges}, ray_leaks={report.total_ray_leaks}"
)

# 7. Export watertight surface DAGMC .h5m and 3D tetrahedral volume .h5m
surface_h5m = here / "simple_tokamak_surface.h5m"
volume_h5m = here / "simple_tokamak_volume.h5m"
proj.export_dagmc(h5m_path=surface_h5m, tet_h5m_path=volume_h5m)

print(f"Exported surface mesh: {surface_h5m}")
print(f"Exported volume mesh:  {volume_h5m}")
