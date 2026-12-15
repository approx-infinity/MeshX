# SPDX-License-Identifier: BSD-3-Clause
"""Tool schemas and handlers for the MeshX MCP server."""

from __future__ import annotations

import os
from pathlib import Path
import tempfile
from typing import Any

from .gui_bridge import GuiClient, connect_gui, discover_gui_sessions
from .project import Project, inspect_file, is_gmsh_available, verify_h5m
from .pycad_introspect import (
    get_domain_cookbook,
    inspect_python_cad_api,
    render_paramak_tokamak_script,
    render_parastell_stellarator_script,
    validate_python_cad_script,
)


class SessionStore:
    """In-memory registry of active meshx.Project sessions keyed by session_id."""

    def __init__(self) -> None:
        self._sessions: dict[str, Project] = {}
        self._units: dict[str, str] = {}

    def create(self, session_id: str = "default", units: str = "cm") -> Project:
        proj = Project(units=units)
        self._sessions[session_id] = proj
        self._units[session_id] = units
        return proj

    def get(self, session_id: str = "default") -> Project:
        if session_id not in self._sessions:
            if session_id == "default":
                return self.create("default", "cm")
            raise KeyError(
                f"Unknown session '{session_id}'. Call meshx_new_session first."
            )
        return self._sessions[session_id]

    def summary_list(self) -> list[dict[str, Any]]:
        out: list[dict[str, Any]] = []
        for sid, proj in self._sessions.items():
            st = proj.state_dict()
            out.append(
                {
                    "session_id": sid,
                    "units": self._units.get(sid, "cm"),
                    "has_geometry": st["has_geometry"],
                    "has_facets": st["has_facets"],
                    "volume_count": len(st["volumes"]),
                    "surface_count": len(st["surfaces"]),
                    "tet_count": st["tet_count"],
                }
            )
        return out


def _sid(args: dict[str, Any]) -> str:
    return str(args.get("session_id") or "default")


def _schema(
    properties: dict[str, Any], required: list[str] | None = None
) -> dict[str, Any]:
    s: dict[str, Any] = {
        "type": "object",
        "properties": properties,
        "additionalProperties": False,
    }
    if required:
        s["required"] = required
    return s


_SESSION_PROP = {
    "session_id": {
        "type": "string",
        "description": "Project session identifier (defaults to 'default').",
    }
}

_GUI_SOCK_PROP = {
    "socket_path": {
        "type": "string",
        "description": "Optional meshx-gui UNIX socket path (defaults to active discovered GUI).",
    }
}

_PT_PROP = {
    "type": "array",
    "items": {"type": "number"},
    "minItems": 3,
    "maxItems": 3,
}


def build_tool_specs() -> list[dict[str, Any]]:
    """Return MCP tool definitions compatible with tools/list."""
    return [
        {
            "name": "meshx_inspect_file",
            "description": "Inspect a CAD or mesh file without mutating any project session.",
            "inputSchema": _schema({"filepath": {"type": "string"}}, ["filepath"]),
        },
        {
            "name": "meshx_capabilities",
            "description": "Report MeshX runtime capabilities (Gmsh availability, active sessions).",
            "inputSchema": _schema({}),
        },
        {
            "name": "meshx_new_session",
            "description": "Create or reset a MeshX project session with given working length units.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "units": {
                        "type": "string",
                        "enum": ["mm", "cm", "m", "in", "ft"],
                        "default": "cm",
                    },
                }
            ),
        },
        {
            "name": "meshx_list_sessions",
            "description": "List active MeshX project sessions and entity counts.",
            "inputSchema": _schema({}),
        },
        {
            "name": "meshx_get_state",
            "description": "Return full project state: volumes, surfaces, sidesets, nodesets, mesh sizes, bbox.",
            "inputSchema": _schema({**_SESSION_PROP}),
        },
        {
            "name": "meshx_checkpoint",
            "description": "Capture an immutable undo checkpoint and return checkpoint_id.",
            "inputSchema": _schema({**_SESSION_PROP}),
        },
        {
            "name": "meshx_restore_checkpoint",
            "description": "Restore a project to a previously captured checkpoint_id.",
            "inputSchema": _schema(
                {**_SESSION_PROP, "checkpoint_id": {"type": "integer", "minimum": 1}},
                ["checkpoint_id"],
            ),
        },
        {
            "name": "meshx_save_project",
            "description": "Save the project directory (BREP + project.json) to disk.",
            "inputSchema": _schema(
                {**_SESSION_PROP, "project_dir": {"type": "string"}}, ["project_dir"]
            ),
        },
        {
            "name": "meshx_load_project",
            "description": "Load a saved MeshX project directory from disk into the session.",
            "inputSchema": _schema(
                {**_SESSION_PROP, "project_dir": {"type": "string"}}, ["project_dir"]
            ),
        },
        {
            "name": "meshx_import_cad",
            "description": "Import a CAD or faceted file (.step/.stp/.iges/.brep/.stl/.obj/.ply/.msh/.vtk).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "filepath": {"type": "string"},
                    "source_unit": {"type": "string"},
                },
                ["filepath"],
            ),
        },
        {
            "name": "meshx_import_python_script",
            "description": "Execute a ParaStell/Paramak/CadQuery/build123d Python script or ParaStell YAML config file (or inline script_code) and import its solids.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "script_path": {"type": "string"},
                    "script_code": {"type": "string"},
                    "python_executable": {"type": "string"},
                    "target_name": {"type": "string"},
                    "source_unit": {"type": "string"},
                }
            ),
        },
        {
            "name": "meshx_heal",
            "description": "Run geometry healing and optional face unification on the session CAD.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "tolerance": {"type": "number", "default": 1e-6},
                    "unify_faces": {"type": "boolean", "default": False},
                }
            ),
        },
        {
            "name": "meshx_imprint",
            "description": "Imprint and merge shared faces across adjacent CAD volumes (critical for conformal DAGMC/FEM interfaces).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "fuzzy": {"type": "number", "default": 0.0},
                    "overlaps": {
                        "type": "string",
                        "enum": ["error", "ignore", "priority", "split"],
                        "default": "error",
                    },
                }
            ),
        },
        {
            "name": "meshx_delete_volumes",
            "description": "Delete volumes (e.g., redundant plasma/void volumes in Paramak/CAD models) by volume ID.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "volume_ids": {"type": "array", "items": {"type": "integer"}},
                },
                ["volume_ids"],
            ),
        },
        {
            "name": "meshx_rename_volume",
            "description": "Rename a CAD volume by volume_id.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "volume_id": {"type": "integer"},
                    "new_name": {"type": "string"},
                },
                ["volume_id", "new_name"],
            ),
        },
        {
            "name": "meshx_assign_from_cad_names",
            "description": "Derive DAGMC material tags automatically from CAD volume names.",
            "inputSchema": _schema({**_SESSION_PROP}),
        },
        {
            "name": "meshx_assign_material_glob",
            "description": "Assign a material tag to volumes whose names match a glob pattern.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "pattern": {"type": "string"},
                    "material": {"type": "string"},
                    "overwrite": {"type": "boolean", "default": True},
                },
                ["pattern", "material"],
            ),
        },
        {
            "name": "meshx_assign_materials",
            "description": "Assign material tags using a map of {volume_id_or_name: material}.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "materials": {
                        "type": "object",
                        "additionalProperties": {"type": "string"},
                    },
                    "overwrite": {"type": "boolean", "default": True},
                },
                ["materials"],
            ),
        },
        {
            "name": "meshx_set_surface_bc",
            "description": "Assign DAGMC boundary conditions ('Reflecting', 'Vacuum', 'White', etc.) to surface IDs.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "surface_ids": {"type": "array", "items": {"type": "integer"}},
                    "kind": {"type": "string", "default": "Reflecting"},
                },
                ["surface_ids"],
            ),
        },
        {
            "name": "meshx_assign_bc_by_plane",
            "description": "Assign a DAGMC surface BC to planar surfaces lying on (point, normal).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "point": _PT_PROP,
                    "normal": _PT_PROP,
                    "kind": {"type": "string", "default": "Reflecting"},
                    "tol": {"type": "number", "default": 1e-4},
                },
                ["point", "normal"],
            ),
        },
        {
            "name": "meshx_configure_graveyard",
            "description": "Enable or disable the synthetic DAGMC graveyard shell around the bounding box.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "enabled": {"type": "boolean", "default": True},
                    "margin_fraction": {"type": "number", "default": 0.20},
                    "margin_abs": {"type": "number", "default": 0.0},
                    "thickness": {"type": "number", "default": 5.0},
                }
            ),
        },
        {
            "name": "meshx_facet",
            "description": "Facet the CAD model using OCCT or Gmsh for DAGMC verification and H5M export.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "deflection": {"type": "number", "default": 0.0},
                    "angular_deg": {"type": "number", "default": 15.0},
                    "min_mesh_size": {"type": "number", "default": 0.0},
                    "max_mesh_size": {"type": "number", "default": 0.0},
                    "mesher": {"type": "string", "enum": ["occt", "gmsh"], "default": "occt"},
                    "volume_tets": {"type": "boolean", "default": False},
                    "gmsh_algorithm_2d": {"type": "integer", "default": 5},
                    "gmsh_algorithm_3d": {"type": "integer", "default": 10},
                }
            ),
        },
        {
            "name": "meshx_verify",
            "description": "Verify DAGMC watertightness, open edges, ray leaks, overlaps, and materials; returns full issues list.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "ray_samples": {"type": "integer", "default": 1000},
                    "overlap_samples": {"type": "integer", "default": 500},
                    "require_materials": {"type": "boolean", "default": True},
                }
            ),
        },
        {
            "name": "meshx_verify_openmc",
            "description": "Validate current faceted model inside OpenMC for lost particles and stochastic material volumes.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "particles": {"type": "integer", "default": 10000},
                    "volume_samples": {"type": "integer", "default": 50000},
                    "python_hint": {"type": "string"},
                }
            ),
        },
        {
            "name": "meshx_export_dagmc",
            "description": "Export verified DAGMC model to H5M (and optional VTK/JSON/MSH/tet H5M).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "h5m_path": {"type": "string"},
                    "vtk_path": {"type": "string"},
                    "report_json_path": {"type": "string"},
                    "msh_path": {"type": "string"},
                    "tet_h5m_path": {"type": "string"},
                },
                ["h5m_path"],
            ),
        },
        {
            "name": "meshx_verify_h5m",
            "description": "Verify a standalone DAGMC .h5m file on disk without loading it into a CAD session.",
            "inputSchema": _schema(
                {
                    "h5m_path": {"type": "string"},
                    "ray_samples": {"type": "integer", "default": 1000},
                    "report_json_path": {"type": "string"},
                },
                ["h5m_path"],
            ),
        },
        {
            "name": "meshx_set_volume_block",
            "description": "Assign FEM Exodus element block ID and optional name to CAD volume IDs.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "volume_ids": {"type": "array", "items": {"type": "integer"}},
                    "block_id": {"type": "integer"},
                    "block_name": {"type": "string", "default": ""},
                },
                ["volume_ids", "block_id"],
            ),
        },
        {
            "name": "meshx_create_sideset",
            "description": "Create an FEM sideset from surface_ids or planar (plane_point, plane_normal) selection.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "surface_ids": {"type": "array", "items": {"type": "integer"}},
                    "plane_point": _PT_PROP,
                    "plane_normal": _PT_PROP,
                    "sideset_id": {"type": "integer", "default": 0},
                    "name": {"type": "string", "default": ""},
                    "bc_type": {"type": "string", "default": ""},
                    "tol": {"type": "number", "default": 1e-4},
                }
            ),
        },
        {
            "name": "meshx_create_nodeset",
            "description": "Create an FEM nodeset from surface_ids or explicit node_indices.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "surface_ids": {"type": "array", "items": {"type": "integer"}},
                    "node_indices": {"type": "array", "items": {"type": "integer"}},
                    "nodeset_id": {"type": "integer", "default": 0},
                    "name": {"type": "string", "default": ""},
                }
            ),
        },
        {
            "name": "meshx_set_mesh_size",
            "description": "Set local FEM mesh size override on a volume, surface, or curve ID, or clear all overrides.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "volume_id": {"type": "integer"},
                    "surface_id": {"type": "integer"},
                    "curve_id": {"type": "integer"},
                    "min_size": {"type": "number", "default": 0.0},
                    "max_size": {"type": "number", "default": 0.0},
                    "clear_all": {"type": "boolean", "default": False},
                }
            ),
        },
        {
            "name": "meshx_mesh_fem",
            "description": "Generate volumetric FEM tetrahedral mesh (TET4 or TET10).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "max_size": {"type": "number", "default": 0.0},
                    "min_size": {"type": "number", "default": 0.0},
                    "order": {"type": "integer", "enum": [1, 2], "default": 1},
                    "mesher": {"type": "string", "enum": ["gmsh", "occt"], "default": "gmsh"},
                    "curvature_sizing": {"type": "boolean", "default": True},
                    "size_gradation": {"type": "number", "default": 1.0},
                }
            ),
        },
        {
            "name": "meshx_auto_refine_fem",
            "description": "Run global or targeted local FEM adaptive auto-refinement toward target scaled Jacobian and volume error.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "max_iters": {"type": "integer", "default": 4},
                    "min_jacobian": {"type": "number", "default": 0.15},
                    "max_rel_vol_error": {"type": "number", "default": 0.01},
                    "max_size": {"type": "number", "default": 0.0},
                    "order": {"type": "integer", "enum": [1, 2], "default": 1},
                    "target_volumes": {"type": "array", "items": {"type": "integer"}},
                    "target_surfaces": {"type": "array", "items": {"type": "integer"}},
                }
            ),
        },
        {
            "name": "meshx_check_fem_quality",
            "description": "Check volumetric FEM mesh quality (scaled Jacobian, dihedral angles, aspect ratio, volume error, per-block stats).",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "min_jacobian": {"type": "number", "default": 0.10},
                    "max_aspect_ratio": {"type": "number", "default": 20.0},
                    "max_rel_vol_error": {"type": "number", "default": 0.02},
                }
            ),
        },
        {
            "name": "meshx_export_exodus",
            "description": "Export volumetric FEM mesh and sets to Exodus II (.exo) with optional .msh/.vtu/JSON quality report.",
            "inputSchema": _schema(
                {
                    **_SESSION_PROP,
                    "exo_path": {"type": "string"},
                    "msh_path": {"type": "string"},
                    "vtu_path": {"type": "string"},
                    "report_json_path": {"type": "string"},
                },
                ["exo_path"],
            ),
        },
        {
            "name": "meshx_gui_discover",
            "description": "Find live open meshx-gui desktop windows with their UNIX socket paths and status.",
            "inputSchema": _schema({**_GUI_SOCK_PROP}),
        },
        {
            "name": "meshx_gui_get_state",
            "description": "Inspect live state from a running meshx-gui window (volumes, surfaces, selection, console output).",
            "inputSchema": _schema({**_GUI_SOCK_PROP}),
        },
        {
            "name": "meshx_gui_execute",
            "description": "Run MeshX console command(s) live inside an open meshx-gui window and update its 3D viewport.",
            "inputSchema": _schema(
                {
                    **_GUI_SOCK_PROP,
                    "command": {"type": "string"},
                    "commands": {"type": "array", "items": {"type": "string"}},
                    "wait": {"type": "boolean", "default": True},
                }
            ),
        },
        {
            "name": "meshx_gui_select",
            "description": "Select and highlight volume IDs in the live meshx-gui viewport and Explorer.",
            "inputSchema": _schema(
                {
                    **_GUI_SOCK_PROP,
                    "volume_ids": {"type": "array", "items": {"type": "integer"}},
                },
                ["volume_ids"],
            ),
        },
        {
            "name": "meshx_gui_set_workbench",
            "description": "Switch the active workbench ('dagmc' or 'fem') in the live meshx-gui window.",
            "inputSchema": _schema(
                {
                    **_GUI_SOCK_PROP,
                    "workbench": {"type": "string", "enum": ["dagmc", "fem"]},
                },
                ["workbench"],
            ),
        },
        {
            "name": "meshx_gui_screenshot",
            "description": "Capture the live 3D OpenGL viewport framebuffer of meshx-gui to a PNG image file.",
            "inputSchema": _schema(
                {**_GUI_SOCK_PROP, "path": {"type": "string"}}, ["path"]
            ),
        },
        {
            "name": "meshx_gui_get_script",
            "description": "Read the current text and mode ('auto'|'python'|'cli') inside the meshx-gui Script tab editor.",
            "inputSchema": _schema({**_GUI_SOCK_PROP}),
        },
        {
            "name": "meshx_gui_set_script",
            "description": "Update the meshx-gui Script tab editor with Python CAD or CLI script code and optionally execute it live.",
            "inputSchema": _schema(
                {
                    **_GUI_SOCK_PROP,
                    "text": {"type": "string"},
                    "mode": {"type": "string", "enum": ["auto", "python", "cli"]},
                    "run": {"type": "boolean", "default": False},
                    "wait": {"type": "boolean", "default": True},
                    "show_tab": {"type": "boolean", "default": False},
                },
                ["text"],
            ),
        },
        {
            "name": "meshx_read_script_file",
            "description": "Read a text script/recipe file (.py, .mx, .txt, .jou, .yaml, .yml, .json) from disk.",
            "inputSchema": _schema({"path": {"type": "string"}}, ["path"]),
        },
        {
            "name": "meshx_write_script_file",
            "description": "Create or overwrite a text script/recipe file (.py, .mx, .txt, .jou, .yaml, .yml, .json) on disk.",
            "inputSchema": _schema(
                {"path": {"type": "string"}, "content": {"type": "string"}},
                ["path", "content"],
            ),
        },
        {
            "name": "meshx_inspect_python_api",
            "description": "Inspect the installed Python CAD library (e.g., 'paramak', 'parastell', 'cadquery', 'build123d') for exact version, symbols, enums, and function signatures before writing scripts.",
            "inputSchema": _schema(
                {
                    "module": {"type": "string", "default": "paramak"},
                    "symbols": {"type": "array", "items": {"type": "string"}},
                    "python_executable": {"type": "string"},
                }
            ),
        },
        {
            "name": "meshx_get_cookbook",
            "description": "Return a verified MeshX scripting cookbook for 'parastell', 'paramak', 'cadquery', 'dagmc', or 'fem'.",
            "inputSchema": _schema({"topic": {"type": "string", "default": "parastell"}}),
        },
        {
            "name": "meshx_validate_python_script",
            "description": "Dry-run and validate a Python CAD script (ParaStell/Paramak/CadQuery/build123d) in an isolated temporary Project without editing or affecting the live GUI. ALWAYS call this and get valid=true before calling meshx_gui_set_script.",
            "inputSchema": _schema(
                {
                    "script_code": {"type": "string"},
                    "python_executable": {"type": "string"},
                    "source_unit": {"type": "string"},
                    "allow_file_export": {"type": "boolean", "default": False},
                },
                ["script_code"],
            ),
        },
        {
            "name": "meshx_build_paramak_tokamak_script",
            "description": "Generate a verified Paramak `paramak.tokamak_from_plasma` Python script (with LayerType.GAP/SOLID/PLASMA radial build and `result = ...`, zero unwanted file exports) ready to validate or customize.",
            "inputSchema": _schema(
                {
                    "plasma_thickness": {"type": "number", "default": 300.0},
                    "inner_gap": {"type": "number", "default": 10.0},
                    "solenoid_thickness": {"type": "number", "default": 30.0},
                    "tf_coil_thickness": {"type": "number", "default": 50.0},
                    "inner_vessel_thickness": {"type": "number", "default": 10.0},
                    "inboard_blanket_thickness": {"type": "number", "default": 120.0},
                    "first_wall_thickness": {"type": "number", "default": 20.0},
                    "scrape_off_gap": {"type": "number", "default": 60.0},
                    "outboard_blanket_thickness": {"type": "number", "default": 120.0},
                    "outer_vessel_thickness": {"type": "number", "default": 10.0},
                    "elongation": {"type": "number", "default": 2.0},
                    "triangularity": {"type": "number", "default": 0.55},
                    "rotation_angle": {"type": "number", "default": 360.0},
                }
            ),
        },
        {
            "name": "meshx_build_parastell_stellarator_script",
            "description": "Generate a verified ParaStell `parastell.Stellarator` Python script (`cm` radial build, `use_pydagmc=False`, `result = stellarator`, zero unwanted file exports) ready to validate or customize.",
            "inputSchema": _schema(
                {
                    "vmec_file": {"type": "string", "default": "wout_vmec.nc"},
                    "toroidal_extent": {"type": "number", "default": 90.0},
                    "num_toroidal": {"type": "integer", "default": 5},
                    "num_poloidal": {"type": "integer", "default": 17},
                    "wall_s": {"type": "number", "default": 1.1},
                    "repeat": {"type": "integer", "default": 0},
                    "num_ribs": {"type": "integer", "default": 21},
                    "num_rib_pts": {"type": "integer", "default": 31},
                    "first_wall_cm": {"type": "number", "default": 5.0},
                    "blanket_cm": {"type": "number", "default": 40.0},
                    "shield_cm": {"type": "number", "default": 25.0},
                    "coils_file": {"type": "string"},
                    "coil_width_cm": {"type": "number", "default": 20.0},
                    "coil_thickness_cm": {"type": "number", "default": 25.0},
                    "case_thickness_cm": {"type": "number", "default": 0.0},
                }
            ),
        },
    ]


def dispatch_tool(
    store: SessionStore, name: str, args: dict[str, Any]
) -> dict[str, Any]:
    """Execute one MCP tool against SessionStore and return structured JSON dict."""
    if name == "meshx_inspect_file":
        return inspect_file(args["filepath"])
    if name == "meshx_read_script_file":
        return _read_script_file(args["path"])
    if name == "meshx_write_script_file":
        return _write_script_file(args["path"], args["content"])
    if name == "meshx_inspect_python_api":
        return inspect_python_cad_api(
            str(args.get("module") or "paramak"),
            symbols=args.get("symbols"),
            python_executable=args.get("python_executable"),
        )
    if name == "meshx_get_cookbook":
        topic = str(args.get("topic") or "parastell")
        return {"topic": topic, "cookbook": get_domain_cookbook(topic)}
    if name == "meshx_validate_python_script":
        return validate_python_cad_script(
            str(args.get("script_code") or ""),
            python_executable=args.get("python_executable"),
            source_unit=args.get("source_unit"),
            allow_file_export=bool(args.get("allow_file_export", False)),
        )
    if name == "meshx_build_paramak_tokamak_script":
        script = render_paramak_tokamak_script(
            plasma_thickness=float(args.get("plasma_thickness", 300.0)),
            inner_gap=float(args.get("inner_gap", 10.0)),
            solenoid_thickness=float(args.get("solenoid_thickness", 30.0)),
            tf_coil_thickness=float(args.get("tf_coil_thickness", 50.0)),
            inner_vessel_thickness=float(args.get("inner_vessel_thickness", 10.0)),
            inboard_blanket_thickness=float(args.get("inboard_blanket_thickness", 120.0)),
            first_wall_thickness=float(args.get("first_wall_thickness", 20.0)),
            scrape_off_gap=float(args.get("scrape_off_gap", 60.0)),
            outboard_blanket_thickness=float(args.get("outboard_blanket_thickness", 120.0)),
            outer_vessel_thickness=float(args.get("outer_vessel_thickness", 10.0)),
            elongation=float(args.get("elongation", 2.0)),
            triangularity=float(args.get("triangularity", 0.55)),
            rotation_angle=float(args.get("rotation_angle", 360.0)),
        )
        return {"script_code": script}
    if name == "meshx_build_parastell_stellarator_script":
        script = render_parastell_stellarator_script(
            vmec_file=str(args.get("vmec_file") or "wout_vmec.nc"),
            toroidal_extent=float(args.get("toroidal_extent", 90.0)),
            num_toroidal=int(args.get("num_toroidal", 5)),
            num_poloidal=int(args.get("num_poloidal", 17)),
            wall_s=float(args.get("wall_s", 1.1)),
            repeat=int(args.get("repeat", 0)),
            num_ribs=int(args.get("num_ribs", 21)),
            num_rib_pts=int(args.get("num_rib_pts", 31)),
            first_wall_cm=float(args.get("first_wall_cm", 5.0)),
            blanket_cm=float(args.get("blanket_cm", 40.0)),
            shield_cm=float(args.get("shield_cm", 25.0)),
            coils_file=args.get("coils_file") or None,
            coil_width_cm=float(args.get("coil_width_cm", 20.0)),
            coil_thickness_cm=float(args.get("coil_thickness_cm", 25.0)),
            case_thickness_cm=float(args.get("case_thickness_cm", 0.0)),
        )
        return {"script_code": script}
    if name == "meshx_capabilities":
        return {"gmsh_available": is_gmsh_available(), "sessions": store.summary_list()}
    if name == "meshx_new_session":
        sid = _sid(args)
        units = str(args.get("units") or "cm")
        proj = store.create(sid, units)
        return {"session_id": sid, "units": units, "state": proj.state_dict()}
    if name == "meshx_list_sessions":
        return {"sessions": store.summary_list()}
    if name == "meshx_verify_h5m":
        rep = verify_h5m(
            args["h5m_path"],
            int(args.get("ray_samples", 1000)),
            args.get("report_json_path"),
        )
        return {
            "passed": rep.passed,
            "watertight": rep.watertight,
            "total_volumes": rep.total_volumes,
            "total_surfaces": rep.total_surfaces,
            "total_triangles": rep.total_triangles,
            "total_open_edges": rep.total_open_edges,
            "total_ray_leaks": rep.total_ray_leaks,
            "total_faceted_overlaps": rep.total_faceted_overlaps,
        }
    if name.startswith("meshx_gui_"):
        return _dispatch_gui_tool(name, args)

    proj = store.get(_sid(args))
    if name == "meshx_get_state":
        return proj.state_dict()
    if name == "meshx_checkpoint":
        return {"checkpoint_id": proj.capture_checkpoint()}
    if name == "meshx_restore_checkpoint":
        proj.restore_checkpoint(int(args["checkpoint_id"]))
        return proj.state_dict()
    if name == "meshx_save_project":
        proj.save(args["project_dir"])
        return {"saved_to": args["project_dir"]}
    if name == "meshx_load_project":
        proj.load(args["project_dir"])
        return proj.state_dict()
    if name == "meshx_import_cad":
        proj.import_cad(args["filepath"], source_unit=args.get("source_unit"))
        return proj.state_dict()
    if name == "meshx_import_python_script":
        return _handle_import_python(proj, args)
    if name == "meshx_heal":
        proj.heal(
            tolerance=float(args.get("tolerance", 1e-6)),
            unify_faces=bool(args.get("unify_faces", False)),
        )
        return proj.state_dict()
    if name == "meshx_imprint":
        proj.imprint(
            fuzzy=float(args.get("fuzzy", 0.0)),
            overlaps=str(args.get("overlaps", "error")),
        )
        return proj.state_dict()
    if name == "meshx_delete_volumes":
        deleted = proj.delete_volumes([int(v) for v in args["volume_ids"]])
        return {"deleted": deleted, "state": proj.state_dict()}
    if name == "meshx_rename_volume":
        ok = proj.rename_volume(int(args["volume_id"]), str(args["new_name"]))
        return {"renamed": ok, "state": proj.state_dict()}
    if name == "meshx_assign_from_cad_names":
        n = proj.assign_from_cad_names()
        return {"assigned": n, "state": proj.state_dict()}
    if name == "meshx_assign_material_glob":
        n = proj.assign_material_by_glob(
            args["pattern"],
            args["material"],
            overwrite=bool(args.get("overwrite", True)),
        )
        return {"assigned": n, "state": proj.state_dict()}
    if name == "meshx_assign_materials":
        raw_map: dict[int | str, str] = {}
        for k, v in dict(args["materials"]).items():
            key: int | str = int(k) if str(k).isdigit() else str(k)
            raw_map[key] = str(v)
        n = proj.assign_materials(raw_map, overwrite=bool(args.get("overwrite", True)))
        return {"assigned": n, "state": proj.state_dict()}
    if name == "meshx_set_surface_bc":
        n = proj.set_surface_bc(
            [int(s) for s in args["surface_ids"]], str(args.get("kind", "Reflecting"))
        )
        return {"assigned": n, "state": proj.state_dict()}
    if name == "meshx_assign_bc_by_plane":
        n = proj.assign_bc_by_plane(
            tuple(float(x) for x in args["point"]),  # type: ignore[arg-type]
            tuple(float(x) for x in args["normal"]),  # type: ignore[arg-type]
            kind=str(args.get("kind", "Reflecting")),
            tol=float(args.get("tol", 1e-4)),
        )
        return {"assigned": n, "state": proj.state_dict()}
    if name == "meshx_configure_graveyard":
        if args.get("enabled", True):
            proj.enable_graveyard(
                margin_fraction=float(args.get("margin_fraction", 0.20)),
                margin_abs=float(args.get("margin_abs", 0.0)),
                thickness=float(args.get("thickness", 5.0)),
            )
        else:
            proj.disable_graveyard()
        return {"graveyard_enabled": bool(args.get("enabled", True))}
    if name == "meshx_facet":
        proj.facet(
            deflection=float(args.get("deflection", 0.0)),
            angular_deg=float(args.get("angular_deg", 15.0)),
            min_mesh_size=float(args.get("min_mesh_size", 0.0)),
            max_mesh_size=float(args.get("max_mesh_size", 0.0)),
            mesher=str(args.get("mesher", "occt")),
            volume_tets=bool(args.get("volume_tets", False)),
            gmsh_algorithm_2d=int(args.get("gmsh_algorithm_2d", 5)),
            gmsh_algorithm_3d=int(args.get("gmsh_algorithm_3d", 10)),
        )
        return proj.state_dict()
    if name == "meshx_verify":
        return proj.verify_details(
            ray_samples=int(args.get("ray_samples", 1000)),
            overlap_samples=int(args.get("overlap_samples", 500)),
            require_materials=bool(args.get("require_materials", True)),
        )
    if name == "meshx_verify_openmc":
        return proj.verify_openmc(
            particles=int(args.get("particles", 10000)),
            volume_samples=int(args.get("volume_samples", 50000)),
            python_hint=args.get("python_hint"),
        )
    if name == "meshx_export_dagmc":
        proj.export_dagmc(
            h5m_path=args.get("h5m_path"),
            vtk_path=args.get("vtk_path"),
            report_json_path=args.get("report_json_path"),
            msh_path=args.get("msh_path"),
            tet_h5m_path=args.get("tet_h5m_path"),
        )
        return {"exported_h5m": args.get("h5m_path")}
    return _dispatch_fem_tool(proj, name, args)


def _handle_import_python(proj: Project, args: dict[str, Any]) -> dict[str, Any]:
    script_path = args.get("script_path")
    script_code = args.get("script_code")
    if not script_path and not script_code:
        raise ValueError("Provide either 'script_path' or 'script_code'.")
    tmp_path: Path | None = None
    try:
        if script_code and not script_path:
            fd, raw = tempfile.mkstemp(prefix="meshx_mcp_", suffix=".py")
            os.close(fd)
            tmp_path = Path(raw)
            tmp_path.write_text(str(script_code), encoding="utf-8")
            target_file = str(tmp_path)
        else:
            target_file = str(script_path)
        info = proj.import_python_script(
            target_file,
            python_executable=args.get("python_executable"),
            target_name=args.get("target_name"),
            source_unit=args.get("source_unit"),
        )
        info["state"] = proj.state_dict()
        return info
    finally:
        if tmp_path is not None and tmp_path.exists():
            tmp_path.unlink()


def _dispatch_fem_tool(
    proj: Project, name: str, args: dict[str, Any]
) -> dict[str, Any]:
    if name == "meshx_set_volume_block":
        assigned = proj.set_volume_block(
            [int(v) for v in args["volume_ids"]],
            int(args["block_id"]),
            block_name=str(args.get("block_name", "")),
        )
        return {"assigned": assigned, "state": proj.state_dict()}
    if name == "meshx_create_sideset":
        if args.get("surface_ids") is not None:
            sid = proj.create_sideset(
                [int(s) for s in args["surface_ids"]],
                sideset_id=int(args.get("sideset_id", 0)),
                name=str(args.get("name", "")),
                bc_type=str(args.get("bc_type", "")),
            )
        elif args.get("plane_point") and args.get("plane_normal"):
            sid = proj.create_sideset_by_plane(
                tuple(float(x) for x in args["plane_point"]),  # type: ignore[arg-type]
                tuple(float(x) for x in args["plane_normal"]),  # type: ignore[arg-type]
                sideset_id=int(args.get("sideset_id", 0)),
                name=str(args.get("name", "")),
                bc_type=str(args.get("bc_type", "")),
                tol=float(args.get("tol", 1e-4)),
            )
        else:
            raise ValueError("Provide 'surface_ids' or both 'plane_point' and 'plane_normal'.")
        return {"sideset_id": sid, "state": proj.state_dict()}
    if name == "meshx_create_nodeset":
        if args.get("surface_ids") is not None:
            nid = proj.create_nodeset_by_surfaces(
                [int(s) for s in args["surface_ids"]],
                nodeset_id=int(args.get("nodeset_id", 0)),
                name=str(args.get("name", "")),
            )
        elif args.get("node_indices") is not None:
            nid = proj.create_nodeset(
                [int(n) for n in args["node_indices"]],
                nodeset_id=int(args.get("nodeset_id", 0)),
                name=str(args.get("name", "")),
            )
        else:
            raise ValueError("Provide 'surface_ids' or 'node_indices'.")
        return {"nodeset_id": nid, "state": proj.state_dict()}
    if name == "meshx_set_mesh_size":
        if args.get("clear_all"):
            proj.clear_mesh_sizes()
        if args.get("volume_id") is not None:
            proj.set_volume_mesh_size(
                int(args["volume_id"]),
                float(args.get("min_size", 0.0)),
                float(args.get("max_size", 0.0)),
            )
        if args.get("surface_id") is not None:
            proj.set_surface_mesh_size(
                int(args["surface_id"]),
                float(args.get("min_size", 0.0)),
                float(args.get("max_size", 0.0)),
            )
        if args.get("curve_id") is not None:
            proj.set_curve_mesh_size(
                int(args["curve_id"]),
                float(args.get("min_size", 0.0)),
                float(args.get("max_size", 0.0)),
            )
        return proj.state_dict()
    if name == "meshx_mesh_fem":
        proj.mesh_fem(
            max_size=float(args.get("max_size", 0.0)),
            min_size=float(args.get("min_size", 0.0)),
            order=int(args.get("order", 1)),
            mesher=str(args.get("mesher", "gmsh")),
            curvature_sizing=bool(args.get("curvature_sizing", True)),
            size_gradation=float(args.get("size_gradation", 1.0)),
        )
        return {"tet_count": proj.tet_count, "quality": proj.fem_quality_details()}
    if name == "meshx_auto_refine_fem":
        tvols = [int(v) for v in (args.get("target_volumes") or ())]
        tsurfs = [int(s) for s in (args.get("target_surfaces") or ())]
        if tvols or tsurfs:
            proj.local_auto_refine_fem(
                target_volumes=tvols,
                target_surfaces=tsurfs,
                max_iters=int(args.get("max_iters", 4)),
                min_jacobian=float(args.get("min_jacobian", 0.15)),
                max_rel_vol_error=float(args.get("max_rel_vol_error", 0.01)),
                max_size=float(args.get("max_size", 0.0)),
                order=int(args.get("order", 1)),
            )
        else:
            proj.auto_refine_fem(
                max_iters=int(args.get("max_iters", 4)),
                min_jacobian=float(args.get("min_jacobian", 0.15)),
                max_rel_vol_error=float(args.get("max_rel_vol_error", 0.01)),
                max_size=float(args.get("max_size", 0.0)),
                order=int(args.get("order", 1)),
            )
        return {"tet_count": proj.tet_count, "quality": proj.fem_quality_details()}
    if name == "meshx_check_fem_quality":
        return proj.fem_quality_details(
            min_jacobian=float(args.get("min_jacobian", 0.10)),
            max_aspect_ratio=float(args.get("max_aspect_ratio", 20.0)),
            max_rel_vol_error=float(args.get("max_rel_vol_error", 0.02)),
        )
    if name == "meshx_export_exodus":
        proj.export_exodus(
            args["exo_path"],
            msh_path=args.get("msh_path"),
            vtu_path=args.get("vtu_path"),
            report_json_path=args.get("report_json_path"),
        )
        return {"exported_exo": args["exo_path"]}
    raise KeyError(f"Unknown tool '{name}'")


def _dispatch_gui_tool(name: str, args: dict[str, Any]) -> dict[str, Any]:
    sock = args.get("socket_path")
    if name == "meshx_gui_discover":
        return {"sessions": discover_gui_sessions(sock)}
    client = connect_gui(sock)
    if name == "meshx_gui_get_state":
        return client.get_state()
    if name == "meshx_gui_execute":
        return client.execute_command(
            args.get("command"),
            commands=args.get("commands"),
            wait=bool(args.get("wait", True)),
        )
    if name == "meshx_gui_select":
        return client.select_volumes([int(v) for v in args["volume_ids"]])
    if name == "meshx_gui_set_workbench":
        return client.set_workbench(str(args["workbench"]))
    if name == "meshx_gui_screenshot":
        return client.capture_screenshot(args["path"])
    if name == "meshx_gui_get_script":
        return client.get_script()
    if name == "meshx_gui_set_script":
        return client.set_script(
            str(args["text"]),
            mode=args.get("mode"),
            run=bool(args.get("run", False)),
            wait=bool(args.get("wait", True)),
            show_tab=bool(args.get("show_tab", False)),
        )
    raise KeyError(f"Unknown GUI tool '{name}'")


_ALLOWED_SCRIPT_EXTS = {".py", ".mx", ".txt", ".jou", ".yaml", ".yml", ".json"}


def _validate_script_path(raw_path: str) -> Path:
    p = Path(str(raw_path))
    if p.suffix.lower() not in _ALLOWED_SCRIPT_EXTS:
        raise ValueError(
            f"Unsupported script file extension '{p.suffix}'. "
            f"Allowed: {', '.join(sorted(_ALLOWED_SCRIPT_EXTS))}"
        )
    return p


def _read_script_file(raw_path: str) -> dict[str, Any]:
    p = _validate_script_path(raw_path)
    if not p.is_file():
        raise FileNotFoundError(f"Script file not found: {p}")
    if p.stat().st_size > 1_048_576:
        raise ValueError("Script file exceeds 1 MiB limit")
    text = p.read_text(encoding="utf-8")
    return {"path": str(p), "line_count": len(text.splitlines()), "content": text}


def _write_script_file(raw_path: str, content: str) -> dict[str, Any]:
    p = _validate_script_path(raw_path)
    p.parent.mkdir(parents=True, exist_ok=True)
    text = str(content)
    p.write_text(text, encoding="utf-8")
    return {"path": str(p), "line_count": len(text.splitlines()), "bytes": len(text.encode("utf-8"))}
