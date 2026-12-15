# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import os
import sys

import numpy as np

here = Path(__file__).resolve().parent
# Remove this directory from sys.path so `import openmc` resolves the installed package.
sys.path = [p for p in sys.path if Path(p or ".").resolve() != here]

import openmc
import parastell.parastell as ps

# 1. Generate volumetric VMEC fusion neutron source mesh via ParaStell
stell = ps.Stellarator(str(here / "wout_vmec.nc"))
stell.construct_source_mesh(
    cfs_values=np.linspace(0.0, 1.0, num=6),
    poloidal_angles=np.linspace(0.0, 360.0, num=25),
    toroidal_angles=np.linspace(0.0, 90.0, num=25),
)
source_h5m = here / "source_mesh.h5m"
stell.export_source_mesh(filename="source_mesh", export_dir=str(here))

# 2. Define OpenMC materials matching mesh.py material tags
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

# 3. Load watertight DAGMC geometry exported by mesh.py
surface_h5m = here / "simple_stellarator_surface.h5m"
dagmc_universe = openmc.DAGMCUniverse(filename=str(surface_h5m), auto_geom_ids=True)
geometry = openmc.Geometry(root=dagmc_universe.bounded_universe())

# 4. Build OpenMC mesh source from ParaStell source_mesh.h5m
mesh_src = openmc.UnstructuredMesh(filename=str(source_h5m), library="moab")
strengths = np.asarray(stell.source_mesh.strengths, dtype=float)
source = openmc.MeshSource(
    mesh=mesh_src,
    sources=[
        openmc.IndependentSource(
            energy=openmc.stats.muir(e0=14.08e6, m_rat=5.0, kt=20000.0),
            strength=float(w),
        )
        for w in strengths
    ],
)

settings = openmc.Settings()
settings.run_mode = "fixed source"
settings.batches = 5
settings.particles = 5_000
settings.source = source

# 5. Add unstructured volume mesh tally over simple_stellarator_volume.h5m
volume_h5m = here / "simple_stellarator_volume.h5m"
tally_mesh = openmc.UnstructuredMesh(filename=str(volume_h5m), library="moab")
mesh_tally = openmc.Tally(name="volume_mesh_tally")
mesh_tally.filters = [openmc.MeshFilter(tally_mesh)]
mesh_tally.scores = ["heating", "flux"]
mesh_tally.estimator = "tracklength"
tallies = openmc.Tallies([mesh_tally])

model = openmc.Model(
    geometry=geometry,
    materials=materials,
    settings=settings,
    tallies=tallies,
)
os.chdir(here)
model.run()
