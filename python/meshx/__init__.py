# SPDX-License-Identifier: BSD-3-Clause
"""meshx Python API — simple, readable wrapper over libmeshx_c."""

from .gui_bridge import GuiClient, connect_gui, discover_gui_sessions
from .project import (
    FemQualityReport,
    Project,
    VerifyReport,
    VolumeInfo,
    from_brep_bytes,
    from_build123d,
    from_cadquery,
    from_paramak,
    from_parastell,
    from_parastell_yaml,
    discover_python_cad_envs,
    inspect_file,
    is_gmsh_available,
    retag,
    run_recipe,
    verify_h5m,
)

__all__ = [
    "FemQualityReport",
    "GuiClient",
    "Project",
    "VerifyReport",
    "VolumeInfo",
    "connect_gui",
    "discover_gui_sessions",
    "discover_python_cad_envs",
    "from_brep_bytes",
    "from_build123d",
    "from_cadquery",
    "from_paramak",
    "from_parastell",
    "from_parastell_yaml",
    "inspect_file",
    "is_gmsh_available",
    "retag",
    "run_recipe",
    "verify_h5m",
]
__version__ = "0.1.0"
