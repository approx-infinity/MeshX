# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import sys

here = Path(__file__).resolve().parent
sys.path = [p for p in sys.path if Path(p or ".").resolve() != here]

import openmc

candidates = list(here.glob("statepoint.*.h5")) or list(Path(".").glob("statepoint.*.h5"))
if not candidates:
    raise FileNotFoundError("No statepoint.*.h5 file found. Run openmc.py first.")

statepoint_path = max(candidates, key=lambda p: int(p.stem.split(".")[-1]))
print(f"Loading statepoint: {statepoint_path}")

flux_vtk = here / "flux_result.vtk"
heat_vtk = here / "heat_result.vtk"

with openmc.StatePoint(str(statepoint_path)) as sp:
    tally = sp.get_tally(name="volume_mesh_tally")
    umesh = tally.find_filter(openmc.MeshFilter).mesh
    flux_tally = tally.get_slice(scores=["flux"])
    heat_tally = tally.get_slice(scores=["heating"])

    umesh.write_data_to_vtk(
        filename=str(flux_vtk),
        datasets={
            "flux_mean": flux_tally.mean.ravel(),
            "flux_std_dev": flux_tally.std_dev.ravel(),
        },
        volume_normalization=True,
    )
    umesh.write_data_to_vtk(
        filename=str(heat_vtk),
        datasets={
            "heating_mean": heat_tally.mean.ravel(),
            "heating_std_dev": heat_tally.std_dev.ravel(),
        },
        volume_normalization=True,
    )

print(f"Wrote flux VTK: {flux_vtk}")
print(f"Wrote heat VTK: {heat_vtk}")
