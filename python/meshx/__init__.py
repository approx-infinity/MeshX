# SPDX-License-Identifier: BSD-3-Clause
"""meshx Python API — simple, readable wrapper over libmeshx_c."""

from .project import (
    FemQualityReport,
    Project,
    VerifyReport,
    VolumeInfo,
    from_brep_bytes,
    from_build123d,
    from_cadquery,
    from_paramak,
    is_gmsh_available,
    retag,
    run_recipe,
    verify_h5m,
)

__all__ = [
    "FemQualityReport",
    "Project",
    "VerifyReport",
    "VolumeInfo",
    "from_brep_bytes",
    "from_build123d",
    "from_cadquery",
    "from_paramak",
    "is_gmsh_available",
    "retag",
    "run_recipe",
    "verify_h5m",
]
__version__ = "0.1.0"
