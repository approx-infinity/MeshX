# SPDX-License-Identifier: BSD-3-Clause
from pathlib import Path
import numpy as np
import parastell.parastell as ps

here = Path(__file__).resolve().parent

stellarator = ps.Stellarator(str(here / "wout_vmec.nc"))

toroidal_angles = [0.0, 11.25, 22.5, 33.75, 45.0, 56.25, 67.5, 78.75, 90.0]
poloidal_angles = [0.0, 45.0, 90.0, 135.0, 180.0, 225.0, 270.0, 315.0, 360.0]
uniform = np.ones((len(toroidal_angles), len(poloidal_angles)))

radial_build = {
    "first_wall": {"thickness_matrix": uniform * 5.0, "mat_tag": "tungsten"},
    "breeder": {
        "thickness_matrix": np.array(
            [
                [75.0, 75.0, 75.0, 25.0, 25.0, 25.0, 75.0, 75.0, 75.0],
                [75.0, 75.0, 75.0, 25.0, 25.0, 75.0, 75.0, 75.0, 75.0],
                [75.0, 75.0, 25.0, 25.0, 75.0, 75.0, 75.0, 75.0, 75.0],
                [65.0, 25.0, 25.0, 65.0, 75.0, 75.0, 75.0, 75.0, 65.0],
                [45.0, 45.0, 75.0, 75.0, 75.0, 75.0, 75.0, 45.0, 45.0],
                [65.0, 75.0, 75.0, 75.0, 75.0, 65.0, 25.0, 25.0, 65.0],
                [75.0, 75.0, 75.0, 75.0, 75.0, 25.0, 25.0, 75.0, 75.0],
                [75.0, 75.0, 75.0, 75.0, 25.0, 25.0, 75.0, 75.0, 75.0],
                [75.0, 75.0, 75.0, 25.0, 25.0, 25.0, 75.0, 75.0, 75.0],
            ]
        ),
        "mat_tag": "Li4SiO4",
    },
    "back_wall": {"thickness_matrix": uniform * 5.0, "mat_tag": "steel"},
    "shield": {"thickness_matrix": uniform * 30.0, "mat_tag": "steel"},
    "vacuum_vessel": {"thickness_matrix": uniform * 10.0, "mat_tag": "steel"},
}

stellarator.construct_invessel_build(
    toroidal_angles,
    poloidal_angles,
    wall_s=1.08,
    radial_build=radial_build,
    num_ribs=25,
    num_rib_pts=33,
)

stellarator.construct_magnets_from_filaments(
    str(here / "coils.example"),
    width=40.0,
    thickness=50.0,
    toroidal_extent=90.0,
    sample_mod=6,
    mat_tag="copper",
)

result = stellarator
