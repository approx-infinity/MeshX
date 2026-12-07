# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import os
import sys

here = Path(__file__).resolve().parent
# Remove this script's directory from sys.path so `import openmc` resolves the
# installed OpenMC package rather than this file.
sys.path = [p for p in sys.path if Path(p or ".").resolve() != here]

import openmc
from openmc_plasma_source import tokamak_source

# 1. Define materials matching the tags assigned in mesh.py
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

# 2. Load the watertight DAGMC surface geometry exported by mesh.py
surface_h5m = here / "simple_tokamak_surface.h5m"
dagmc_universe = openmc.DAGMCUniverse(filename=str(surface_h5m), auto_geom_ids=True)
geometry = openmc.Geometry(root=dagmc_universe.bounded_universe())

# 3. Define a DT plasma source matching the simple_tokamak radial build
#    model.py plasma spans R = 300..600 cm -> major_radius = 450 cm, minor_radius = 150 cm
plasma_source = tokamak_source(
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
    pedestal_radius=0.8 * 150.0,
    mode="H",
    shafranov_factor=0.0,
    triangularity=0.55,
    fuel={"D": 0.5, "T": 0.5},
)
source = getattr(plasma_source, "source", plasma_source)

# 4. Define OpenMC transport settings
settings = openmc.Settings()
settings.run_mode = "fixed source"
settings.batches = 10
settings.particles = 10_000
settings.source = source if isinstance(source, (list, tuple)) else [source]

# 5. Define an unstructured 3D volume mesh tally for heating and flux
volume_h5m = here / "simple_tokamak_volume.h5m"
unstructured_mesh = openmc.UnstructuredMesh(filename=str(volume_h5m), library="moab")
mesh_filter = openmc.MeshFilter(unstructured_mesh)

mesh_tally = openmc.Tally(name="volume_mesh_tally")
mesh_tally.filters = [mesh_filter]
mesh_tally.scores = ["heating", "flux"]
mesh_tally.estimator = "tracklength"
tallies = openmc.Tallies([mesh_tally])

# 6. Build and run the OpenMC model
model = openmc.Model(
    geometry=geometry,
    materials=materials,
    settings=settings,
    tallies=tallies,
)
os.chdir(here)
model.run()
