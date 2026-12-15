# SPDX-License-Identifier: BSD-3-Clause
"""Python facade for meshx backed by libmeshx_c.so."""

from __future__ import annotations

import ctypes
import ctypes.util
from dataclasses import dataclass
from fnmatch import fnmatch
import json
import os
from pathlib import Path
import sys
from typing import Any, Mapping, Sequence


class _CVerifyResult(ctypes.Structure):
    _fields_ = [
        ("passed", ctypes.c_int),
        ("watertight", ctypes.c_int),
        ("total_volumes", ctypes.c_size_t),
        ("total_surfaces", ctypes.c_size_t),
        ("total_triangles", ctypes.c_size_t),
        ("total_open_edges", ctypes.c_size_t),
        ("total_ray_leaks", ctypes.c_size_t),
        ("total_faceted_overlaps", ctypes.c_size_t),
    ]


class _CFemVerifyResult(ctypes.Structure):
    _fields_ = [
        ("passed", ctypes.c_int),
        ("conformal_boundary", ctypes.c_int),
        ("elem_order", ctypes.c_int),
        ("total_blocks", ctypes.c_size_t),
        ("total_tets", ctypes.c_size_t),
        ("total_tet10", ctypes.c_size_t),
        ("inverted_tets", ctypes.c_size_t),
        ("poor_tets", ctypes.c_size_t),
        ("boundary_mismatches", ctypes.c_size_t),
        ("min_scaled_jacobian", ctypes.c_double),
        ("avg_scaled_jacobian", ctypes.c_double),
        ("max_aspect_ratio", ctypes.c_double),
        ("min_dihedral_deg", ctypes.c_double),
        ("max_dihedral_deg", ctypes.c_double),
        ("max_rel_volume_error", ctypes.c_double),
    ]


@dataclass
class VolumeInfo:
    id: int
    name: str
    material: str
    volume: float


@dataclass
class VerifyReport:
    passed: bool
    watertight: bool
    total_volumes: int
    total_surfaces: int
    total_triangles: int
    total_open_edges: int
    total_ray_leaks: int
    total_faceted_overlaps: int

    @classmethod
    def _from_c(cls, r: _CVerifyResult) -> "VerifyReport":
        return cls(
            passed=bool(r.passed),
            watertight=bool(r.watertight),
            total_volumes=r.total_volumes,
            total_surfaces=r.total_surfaces,
            total_triangles=r.total_triangles,
            total_open_edges=r.total_open_edges,
            total_ray_leaks=r.total_ray_leaks,
            total_faceted_overlaps=r.total_faceted_overlaps,
        )


@dataclass
class FemQualityReport:
    passed: bool
    conformal_boundary: bool
    elem_order: int
    total_blocks: int
    total_tets: int
    total_tet10: int
    inverted_tets: int
    poor_tets: int
    boundary_mismatches: int
    min_scaled_jacobian: float
    avg_scaled_jacobian: float
    max_aspect_ratio: float
    min_dihedral_deg: float
    max_dihedral_deg: float
    max_rel_volume_error: float

    @classmethod
    def _from_c(cls, r: _CFemVerifyResult) -> "FemQualityReport":
        return cls(
            passed=bool(r.passed),
            conformal_boundary=bool(r.conformal_boundary),
            elem_order=r.elem_order,
            total_blocks=r.total_blocks,
            total_tets=r.total_tets,
            total_tet10=r.total_tet10,
            inverted_tets=r.inverted_tets,
            poor_tets=r.poor_tets,
            boundary_mismatches=r.boundary_mismatches,
            min_scaled_jacobian=r.min_scaled_jacobian,
            avg_scaled_jacobian=r.avg_scaled_jacobian,
            max_aspect_ratio=r.max_aspect_ratio,
            min_dihedral_deg=r.min_dihedral_deg,
            max_dihedral_deg=r.max_dihedral_deg,
            max_rel_volume_error=r.max_rel_volume_error,
        )


def _find_library() -> Path:
    env_path = os.environ.get("MESHX_LIB")
    if env_path:
        return Path(env_path)
    pkg_dir = Path(__file__).resolve().parent
    repo_root = pkg_dir.parents[1]
    candidates = [
        pkg_dir / "libmeshx_c.so",
        repo_root / "build" / "gui" / "libmeshx_c.so",
        repo_root / "build" / "dev" / "libmeshx_c.so",
        repo_root / "build" / "release" / "libmeshx_c.so",
        repo_root / "build" / "libmeshx_c.so",
        Path("/usr/local/lib/libmeshx_c.so"),
        Path("/usr/lib/libmeshx_c.so"),
        Path("/usr/lib/x86_64-linux-gnu/libmeshx_c.so"),
        Path("/usr/lib/aarch64-linux-gnu/libmeshx_c.so"),
    ]
    for c in candidates:
        if c.exists():
            return c
    found = ctypes.util.find_library("meshx_c")
    if found:
        return Path(found)
    raise FileNotFoundError(
        "Could not locate libmeshx_c.so. Build meshx, install the .deb package, or set MESHX_LIB."
    )


_LIB: ctypes.CDLL | None = None


def _lib() -> ctypes.CDLL:
    global _LIB
    if _LIB is not None:
        return _LIB
    venv_gmsh = Path(sys.executable).resolve().parent / "gmsh"
    if venv_gmsh.is_file():
        exe_dir = str(venv_gmsh.parent)
        path_val = os.environ.get("PATH", "")
        if exe_dir not in path_val.split(os.pathsep):
            os.environ["PATH"] = f"{exe_dir}{os.pathsep}{path_val}" if path_val else exe_dir
        os.environ.setdefault("MESHX_GMSH_BIN", str(venv_gmsh))
    lib = ctypes.CDLL(str(_find_library()))
    c_vp = ctypes.c_void_p
    c_char_p = ctypes.c_char_p
    c_double = ctypes.c_double
    c_size = ctypes.c_size_t
    c_int = ctypes.c_int

    lib.meshx_project_new.argtypes = [c_char_p]
    lib.meshx_project_new.restype = c_vp
    lib.meshx_project_free.argtypes = [c_vp]
    lib.meshx_last_error.argtypes = [c_vp]
    lib.meshx_last_error.restype = c_char_p

    lib.meshx_import_cad.argtypes = [c_vp, c_char_p]
    lib.meshx_import_cad.restype = c_int
    lib.meshx_import_brep.argtypes = [c_vp, c_char_p, c_size]
    lib.meshx_import_brep.restype = c_int
    lib.meshx_import_brep_ex.argtypes = [c_vp, c_char_p, c_size, c_char_p]
    lib.meshx_import_brep_ex.restype = c_int
    lib.meshx_rename_volume.argtypes = [c_vp, ctypes.c_uint32, c_char_p]
    lib.meshx_rename_volume.restype = c_int
    lib.meshx_set_volume_color.argtypes = [
        c_vp, ctypes.c_uint32, ctypes.c_float, ctypes.c_float, ctypes.c_float
    ]
    lib.meshx_set_volume_color.restype = c_int
    lib.meshx_delete_volumes.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size
    ]
    lib.meshx_delete_volumes.restype = c_size
    lib.meshx_heal.argtypes = [c_vp, c_double, c_int]
    lib.meshx_heal.restype = c_int
    lib.meshx_imprint.argtypes = [c_vp, c_double, c_char_p]
    lib.meshx_imprint.restype = c_int

    lib.meshx_assign_from_cad_names.argtypes = [c_vp]
    lib.meshx_assign_from_cad_names.restype = c_size
    lib.meshx_assign_material_glob.argtypes = [c_vp, c_char_p, c_char_p, c_int]
    lib.meshx_assign_material_glob.restype = c_size
    lib.meshx_assign_material_ids.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, c_char_p, c_int
    ]
    lib.meshx_assign_material_ids.restype = c_size
    lib.meshx_assign_bc_plane.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_double, c_double,
        c_char_p, c_double,
    ]
    lib.meshx_assign_bc_plane.restype = c_size
    lib.meshx_enable_graveyard.argtypes = [c_vp, c_double, c_double, c_double]

    lib.meshx_facet.argtypes = [c_vp, c_double, c_double]
    lib.meshx_facet.restype = c_int
    lib.meshx_facet_with_mesher.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p
    ]
    lib.meshx_facet_with_mesher.restype = c_int
    lib.meshx_facet_mesh.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p, c_int
    ]
    lib.meshx_facet_mesh.restype = c_int
    lib.meshx_facet_mesh_algo.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_char_p, c_int, c_int, c_int
    ]
    lib.meshx_facet_mesh_algo.restype = c_int
    lib.meshx_is_gmsh_available.argtypes = []
    lib.meshx_is_gmsh_available.restype = c_int
    lib.meshx_tet_count.argtypes = [c_vp]
    lib.meshx_tet_count.restype = c_size
    lib.meshx_verify.argtypes = [
        c_vp, c_size, c_size, c_int, ctypes.POINTER(_CVerifyResult)
    ]
    lib.meshx_verify.restype = c_int
    lib.meshx_export_dagmc.argtypes = [c_vp, c_char_p, c_char_p, c_char_p]
    lib.meshx_export_dagmc.restype = c_int
    lib.meshx_export_dagmc_ex.argtypes = [c_vp, c_char_p, c_char_p, c_char_p, c_char_p]
    lib.meshx_export_dagmc_ex.restype = c_int
    lib.meshx_export_tet_h5m.argtypes = [c_vp, c_char_p]
    lib.meshx_export_tet_h5m.restype = c_int

    lib.meshx_set_volume_block.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, ctypes.c_uint32, c_char_p
    ]
    lib.meshx_set_volume_block.restype = c_size
    lib.meshx_create_sideset.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, ctypes.c_uint32, c_char_p, c_char_p
    ]
    lib.meshx_create_sideset.restype = ctypes.c_uint32
    lib.meshx_create_sideset_plane.argtypes = [
        c_vp, c_double, c_double, c_double, c_double, c_double, c_double,
        ctypes.c_uint32, c_char_p, c_char_p, c_double,
    ]
    lib.meshx_create_sideset_plane.restype = ctypes.c_uint32
    lib.meshx_create_nodeset.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, ctypes.c_uint32, c_char_p
    ]
    lib.meshx_create_nodeset.restype = ctypes.c_uint32
    lib.meshx_create_nodeset_surfaces.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, ctypes.c_uint32, c_char_p
    ]
    lib.meshx_create_nodeset_surfaces.restype = ctypes.c_uint32
    lib.meshx_set_volume_mesh_size.argtypes = [c_vp, ctypes.c_uint32, c_double, c_double]
    lib.meshx_set_surface_mesh_size.argtypes = [c_vp, ctypes.c_uint32, c_double, c_double]
    lib.meshx_set_curve_mesh_size.argtypes = [c_vp, ctypes.c_uint32, c_double, c_double]
    lib.meshx_generate_fem_mesh.argtypes = [
        c_vp, c_double, c_double, c_int, c_char_p, c_int, c_double
    ]
    lib.meshx_generate_fem_mesh.restype = c_int
    lib.meshx_auto_refine_fem.argtypes = [
        c_vp, c_int, c_double, c_double, c_double, c_int
    ]
    lib.meshx_auto_refine_fem.restype = c_int
    lib.meshx_verify_fem.argtypes = [
        c_vp, c_double, ctypes.POINTER(_CFemVerifyResult)
    ]
    lib.meshx_verify_fem.restype = c_int
    lib.meshx_export_exodus.argtypes = [c_vp, c_char_p, c_char_p, c_char_p, c_char_p]
    lib.meshx_export_exodus.restype = c_int

    lib.meshx_volume_count.argtypes = [c_vp]
    lib.meshx_volume_count.restype = c_size
    lib.meshx_volume_info.argtypes = [
        c_vp, c_size, ctypes.POINTER(ctypes.c_uint32),
        ctypes.c_char_p, c_size, ctypes.c_char_p, c_size,
        ctypes.POINTER(c_double),
    ]
    lib.meshx_volume_info.restype = c_int

    lib.meshx_mesh_counts.argtypes = [
        c_vp, ctypes.POINTER(c_size), ctypes.POINTER(c_size)
    ]
    lib.meshx_mesh_copy.argtypes = [
        c_vp, ctypes.POINTER(c_double), ctypes.POINTER(ctypes.c_uint32)
    ]
    lib.meshx_mesh_copy.restype = c_int

    lib.meshx_verify_h5m.argtypes = [
        c_char_p, c_size, c_char_p, ctypes.POINTER(_CVerifyResult)
    ]
    lib.meshx_verify_h5m.restype = c_int
    lib.meshx_retag_h5m.argtypes = [c_char_p, c_char_p, c_char_p, c_char_p]
    lib.meshx_retag_h5m.restype = c_int
    lib.meshx_run_recipe_file.argtypes = [c_char_p, ctypes.POINTER(_CVerifyResult)]
    lib.meshx_run_recipe_file.restype = c_int

    lib.meshx_json_buffer.argtypes = [c_vp]
    lib.meshx_json_buffer.restype = c_char_p
    lib.meshx_import_cad_ex.argtypes = [c_vp, c_char_p, c_char_p]
    lib.meshx_import_cad_ex.restype = c_int
    lib.meshx_import_python_script.argtypes = [
        c_vp, c_char_p, c_char_p, c_char_p, c_char_p
    ]
    lib.meshx_import_python_script.restype = c_int
    lib.meshx_set_surface_bc.argtypes = [
        c_vp, ctypes.POINTER(ctypes.c_uint32), c_size, c_char_p
    ]
    lib.meshx_set_surface_bc.restype = c_size
    lib.meshx_disable_graveyard.argtypes = [c_vp]
    lib.meshx_clear_mesh_sizes.argtypes = [c_vp]
    lib.meshx_local_auto_refine_fem.argtypes = [
        c_vp, c_int, c_double, c_double, c_double, c_int,
        ctypes.POINTER(ctypes.c_uint32), c_size,
        ctypes.POINTER(ctypes.c_uint32), c_size,
    ]
    lib.meshx_local_auto_refine_fem.restype = c_int
    lib.meshx_capture_checkpoint.argtypes = [c_vp]
    lib.meshx_capture_checkpoint.restype = c_size
    lib.meshx_restore_checkpoint.argtypes = [c_vp, c_size]
    lib.meshx_restore_checkpoint.restype = c_int
    lib.meshx_save_project.argtypes = [c_vp, c_char_p]
    lib.meshx_save_project.restype = c_int
    lib.meshx_load_project.argtypes = [c_vp, c_char_p]
    lib.meshx_load_project.restype = c_int
    lib.meshx_inspect_file_json.argtypes = [c_vp, c_char_p]
    lib.meshx_inspect_file_json.restype = c_int
    lib.meshx_project_state_json.argtypes = [c_vp]
    lib.meshx_project_state_json.restype = c_int
    lib.meshx_verify_json.argtypes = [c_vp, c_size, c_size, c_int]
    lib.meshx_verify_json.restype = c_int
    lib.meshx_verify_openmc_json.argtypes = [c_vp, c_size, c_size, c_char_p]
    lib.meshx_verify_openmc_json.restype = c_int
    lib.meshx_verify_fem_json.argtypes = [c_vp, c_double, c_double, c_double]
    lib.meshx_verify_fem_json.restype = c_int
    lib.meshx_python_cad_envs_json.argtypes = [c_vp]
    lib.meshx_python_cad_envs_json.restype = c_int

    _LIB = lib
    return lib


class Project:
    """High-level meshx conversion project."""

    def __init__(self, units: str = "cm"):
        self._lib = _lib()
        self._ptr = self._lib.meshx_project_new(units.encode())

    def __del__(self):
        if getattr(self, "_ptr", None):
            self._lib.meshx_project_free(self._ptr)
            self._ptr = None

    def _check(self, rc: int) -> None:
        if rc != 0:
            msg = self._lib.meshx_last_error(self._ptr).decode(errors="replace")
            raise RuntimeError(msg or "meshx operation failed")

    def _read_json_buf(self) -> dict[str, Any]:
        raw = self._lib.meshx_json_buffer(self._ptr).decode(errors="replace")
        return json.loads(raw) if raw else {}

    def import_cad(
        self, filepath: str | Path, source_unit: str | None = None
    ) -> "Project":
        if source_unit:
            self._check(
                self._lib.meshx_import_cad_ex(
                    self._ptr, str(filepath).encode(), source_unit.encode()
                )
            )
        else:
            self._check(
                self._lib.meshx_import_cad(self._ptr, str(filepath).encode())
            )
        return self

    def import_python_script(
        self,
        script_path: str | Path,
        *,
        python_executable: str | None = None,
        target_name: str | None = None,
        source_unit: str | None = None,
    ) -> dict[str, Any]:
        """Run a ParaStell/Paramak/CadQuery/build123d Python script and import generated solids."""
        rc = self._lib.meshx_import_python_script(
            self._ptr,
            str(script_path).encode(),
            python_executable.encode() if python_executable else b"",
            target_name.encode() if target_name else b"",
            source_unit.encode() if source_unit else b"",
        )
        info = self._read_json_buf()
        self._check(rc)
        return info

    def import_brep_bytes(self, data: bytes, source_unit: str | None = None) -> "Project":
        if source_unit:
            self._check(
                self._lib.meshx_import_brep_ex(
                    self._ptr, data, len(data), source_unit.encode()
                )
            )
        else:
            self._check(self._lib.meshx_import_brep(self._ptr, data, len(data)))
        return self

    @staticmethod
    def _match_volume_ids(
        volumes: Sequence[VolumeInfo], target: int | str
    ) -> list[int]:
        if isinstance(target, bool):
            raise TypeError("Expected volume id (int) or name (str), got bool")
        if isinstance(target, int):
            return [target]
        if isinstance(target, str):
            exact = [v.id for v in volumes if v.name == target]
            if exact:
                return exact
            if any(ch in target for ch in "*?["):
                return [v.id for v in volumes if fnmatch(v.name, target)]
            return []
        raise TypeError(
            f"Expected volume id (int) or name (str), got {type(target).__name__}"
        )

    def _resolve_volume_ids(
        self,
        targets: int | str | Sequence[int | str],
        volumes: Sequence[VolumeInfo] | None = None,
    ) -> list[int]:
        vols = self.volumes if volumes is None else volumes
        if isinstance(targets, (int, str, bool)):
            return self._match_volume_ids(vols, targets)
        if isinstance(targets, Sequence) and not isinstance(targets, (bytes, bytearray)):
            out: list[int] = []
            seen: set[int] = set()
            for item in targets:
                for vid in self._match_volume_ids(vols, item):
                    if vid not in seen:
                        seen.add(vid)
                        out.append(vid)
            return out
        raise TypeError(
            f"Expected volume id, name, or sequence of ids/names, got {type(targets).__name__}"
        )

    def rename_volume(self, volume: int | str, new_name: str) -> bool:
        """Rename a volume identified by numeric id or current volume name."""
        ids = self._resolve_volume_ids(volume)
        if not ids:
            return False
        encoded = new_name.encode()
        renamed = 0
        for vid in ids:
            if self._lib.meshx_rename_volume(self._ptr, vid, encoded) == 0:
                renamed += 1
        return renamed > 0

    def rename_volumes(
        self, mapping: Mapping[int | str, str] | Sequence[str]
    ) -> int:
        """Rename multiple volumes via a {id_or_name: new_name} map or ordered name list."""
        vols = self.volumes
        renamed = 0
        if isinstance(mapping, Mapping):
            for target, new_name in mapping.items():
                encoded = str(new_name).encode()
                for vid in self._resolve_volume_ids(target, vols):
                    if self._lib.meshx_rename_volume(self._ptr, vid, encoded) == 0:
                        renamed += 1
            return renamed
        if isinstance(mapping, Sequence) and not isinstance(mapping, (str, bytes, bytearray)):
            for vol, new_name in zip(vols, mapping):
                if self._lib.meshx_rename_volume(self._ptr, vol.id, str(new_name).encode()) == 0:
                    renamed += 1
            return renamed
        raise TypeError(
            f"Expected mapping or sequence of names, got {type(mapping).__name__}"
        )

    def set_volume_color(self, volume_id: int, rgb: tuple[float, float, float]) -> bool:
        return (
            self._lib.meshx_set_volume_color(
                self._ptr, volume_id, float(rgb[0]), float(rgb[1]), float(rgb[2])
            )
            == 0
        )

    def delete_volumes(
        self, volumes: int | str | Sequence[int | str]
    ) -> int:
        """Remove volume(s) identified by id, name/glob, or a mixed sequence."""
        ids = self._resolve_volume_ids(volumes)
        if not ids:
            return 0
        arr = (ctypes.c_uint32 * len(ids))(*ids)
        return int(self._lib.meshx_delete_volumes(self._ptr, arr, len(ids)))

    def _import_python_cad(
        self,
        cad_obj: Any,
        *,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        from .cad_extract import (
            apply_material_tags,
            extract_solids,
            solids_to_brep_bytes,
        )

        entries, num_groups = extract_solids(cad_obj)
        apply_material_tags(entries, num_groups, material_tags)
        brep_bytes = solids_to_brep_bytes(entries)
        self.import_brep_bytes(brep_bytes, source_unit=source_unit)

        vols = self.volumes
        if len(vols) != len(entries):
            raise RuntimeError(
                f"Imported solid count mismatch: expected {len(entries)}, got {len(vols)}"
            )
        for v, entry in zip(vols, entries):
            if entry.name:
                self.rename_volume(v.id, entry.name)
            if entry.material:
                self.assign_material([v.id], entry.material, overwrite=True)
            if entry.color is not None:
                self.set_volume_color(v.id, entry.color)
        if auto_assign_cad_names:
            self.assign_from_cad_names()
        return self

    def import_cadquery(
        self,
        cq_obj: Any,
        *,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        """Import a CadQuery Workplane, Shape, Assembly, or Paramak/OCP object via in-memory BREP."""
        return self._import_python_cad(
            cq_obj,
            material_tags=material_tags,
            source_unit=source_unit,
            auto_assign_cad_names=auto_assign_cad_names,
        )

    def import_paramak(
        self,
        pm_obj: Any,
        *,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        """Import a Paramak Reactor or Shape, preserving names, colors, and material_tag metadata."""
        return self._import_python_cad(
            pm_obj,
            material_tags=material_tags,
            source_unit=source_unit,
            auto_assign_cad_names=auto_assign_cad_names,
        )

    def import_build123d(
        self,
        b123d_obj: Any,
        *,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        """Import a build123d Shape, Part, or Compound via in-memory BREP."""
        return self._import_python_cad(
            b123d_obj,
            material_tags=material_tags,
            source_unit=source_unit,
            auto_assign_cad_names=auto_assign_cad_names,
        )

    def import_parastell(
        self,
        ps_obj: Any,
        *,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        """Import a ParaStell Stellarator, InVesselBuild, or MagnetSet via in-memory BREP."""
        return self._import_python_cad(
            ps_obj,
            material_tags=material_tags,
            source_unit=source_unit,
            auto_assign_cad_names=auto_assign_cad_names,
        )

    def import_parastell_yaml(
        self,
        yaml_path: str | Path,
        *,
        python_executable: str | None = None,
        material_tags: Sequence[str] | Mapping[str, str] | None = None,
        source_unit: str | None = None,
        auto_assign_cad_names: bool = True,
    ) -> "Project":
        """Load a ParaStell YAML config into this Project (in-process or via ParaStell Python env)."""
        try:
            from .parastell_loader import build_stellarator_from_yaml

            stell = build_stellarator_from_yaml(yaml_path)
            return self.import_parastell(
                stell,
                material_tags=material_tags,
                source_unit=source_unit,
                auto_assign_cad_names=auto_assign_cad_names,
            )
        except ImportError:
            self.import_python_script(
                yaml_path,
                python_executable=python_executable,
                source_unit=source_unit,
            )
            if material_tags is not None:
                if isinstance(material_tags, Mapping):
                    self.assign_materials(material_tags, overwrite=True)
                else:
                    self.assign_materials(list(material_tags), overwrite=True)
            return self

    def heal(self, tolerance: float = 1e-6, unify_faces: bool = False) -> "Project":
        self._check(self._lib.meshx_heal(self._ptr, tolerance, int(unify_faces)))
        return self

    def imprint(self, fuzzy: float = 0.0, overlaps: str = "error") -> "Project":
        self._check(self._lib.meshx_imprint(self._ptr, fuzzy, overlaps.encode()))
        return self

    def assign_from_cad_names(self) -> int:
        return int(self._lib.meshx_assign_from_cad_names(self._ptr))

    def assign_material_by_glob(
        self, pattern: str, material: str, overwrite: bool = True
    ) -> int:
        return int(
            self._lib.meshx_assign_material_glob(
                self._ptr, pattern.encode(), material.encode(), int(overwrite)
            )
        )

    def assign_material(
        self,
        volumes: int | str | Sequence[int | str],
        material: str,
        overwrite: bool = True,
    ) -> int:
        """Assign a material tag to volume(s) selected by id, name/glob, or a mixed sequence."""
        if isinstance(volumes, str):
            return self.assign_material_by_glob(volumes, material, overwrite=overwrite)
        ids = self._resolve_volume_ids(volumes)
        if not ids:
            return 0
        arr = (ctypes.c_uint32 * len(ids))(*ids)
        return int(
            self._lib.meshx_assign_material_ids(
                self._ptr, arr, len(ids), material.encode(), int(overwrite)
            )
        )

    def assign_materials(
        self,
        mapping: Mapping[int | str, str] | Sequence[str],
        overwrite: bool = True,
    ) -> int:
        """Assign material tags from a {id_or_name: material} map or ordered material list."""
        vols = self.volumes
        assigned = 0
        if isinstance(mapping, Mapping):
            for target, material in mapping.items():
                ids = self._resolve_volume_ids(target, vols)
                if not ids:
                    continue
                arr = (ctypes.c_uint32 * len(ids))(*ids)
                assigned += int(
                    self._lib.meshx_assign_material_ids(
                        self._ptr, arr, len(ids), str(material).encode(), int(overwrite)
                    )
                )
            return assigned
        if isinstance(mapping, Sequence) and not isinstance(mapping, (str, bytes, bytearray)):
            for vol, material in zip(vols, mapping):
                arr = (ctypes.c_uint32 * 1)(vol.id)
                assigned += int(
                    self._lib.meshx_assign_material_ids(
                        self._ptr, arr, 1, str(material).encode(), int(overwrite)
                    )
                )
            return assigned
        raise TypeError(
            f"Expected mapping or sequence of materials, got {type(mapping).__name__}"
        )

    def assign_bc_by_plane(
        self,
        point: tuple[float, float, float],
        normal: tuple[float, float, float],
        kind: str = "Reflecting",
        tol: float = 1e-4,
    ) -> int:
        return int(
            self._lib.meshx_assign_bc_plane(
                self._ptr,
                point[0], point[1], point[2],
                normal[0], normal[1], normal[2],
                kind.encode(), tol,
            )
        )

    def add_graveyard(
        self, margin_fraction: float = 0.20, margin_abs: float = 0.0,
        thickness: float = 5.0
    ) -> "Project":
        self._lib.meshx_enable_graveyard(
            self._ptr, margin_fraction, margin_abs, thickness
        )
        return self

    enable_graveyard = add_graveyard

    def disable_graveyard(self) -> "Project":
        self._lib.meshx_disable_graveyard(self._ptr)
        return self

    def set_surface_bc(
        self, surface_ids: Sequence[int], kind: str = "Reflecting"
    ) -> int:
        if not surface_ids:
            return 0
        arr = (ctypes.c_uint32 * len(surface_ids))(*surface_ids)
        return int(
            self._lib.meshx_set_surface_bc(
                self._ptr, arr, len(surface_ids), kind.encode()
            )
        )

    def facet(
        self,
        deflection: float = 0.0,
        angular_deg: float = 15.0,
        min_mesh_size: float = 0.0,
        max_mesh_size: float = 0.0,
        mesher: str = "occt",
        volume_tets: bool = False,
        gmsh_algorithm_2d: int = 5,
        gmsh_algorithm_3d: int = 10,
    ) -> "Project":
        self._check(
            self._lib.meshx_facet_mesh_algo(
                self._ptr, deflection, angular_deg, min_mesh_size, max_mesh_size,
                mesher.encode(), int(volume_tets),
                int(gmsh_algorithm_2d), int(gmsh_algorithm_3d),
            )
        )
        return self

    def verify(
        self,
        ray_samples: int = 1000,
        overlap_samples: int = 500,
        require_materials: bool = True,
    ) -> VerifyReport:
        res = _CVerifyResult()
        self._check(
            self._lib.meshx_verify(
                self._ptr, ray_samples, overlap_samples,
                int(require_materials), ctypes.byref(res),
            )
        )
        return VerifyReport._from_c(res)

    def verify_details(
        self,
        ray_samples: int = 1000,
        overlap_samples: int = 500,
        require_materials: bool = True,
    ) -> dict[str, Any]:
        """Run verification and return full JSON dict including issues and report text."""
        self._check(
            self._lib.meshx_verify_json(
                self._ptr, ray_samples, overlap_samples, int(require_materials)
            )
        )
        return self._read_json_buf()

    def verify_openmc(
        self,
        particles: int = 10000,
        volume_samples: int = 50000,
        python_hint: str | None = None,
    ) -> dict[str, Any]:
        """Run OpenMC transport/volume validation (or report availability) as dict."""
        self._check(
            self._lib.meshx_verify_openmc_json(
                self._ptr,
                particles,
                volume_samples,
                python_hint.encode() if python_hint else b"",
            )
        )
        return self._read_json_buf()

    def export_dagmc(
        self,
        h5m_path: str | Path | None = None,
        vtk_path: str | Path | None = None,
        report_json_path: str | Path | None = None,
        msh_path: str | Path | None = None,
        tet_h5m_path: str | Path | None = None,
    ) -> None:
        self._check(
            self._lib.meshx_export_dagmc_ex(
                self._ptr,
                str(h5m_path).encode() if h5m_path else None,
                str(vtk_path).encode() if vtk_path else None,
                str(report_json_path).encode() if report_json_path else None,
                str(msh_path).encode() if msh_path else None,
            )
        )
        if tet_h5m_path:
            self._check(self._lib.meshx_export_tet_h5m(self._ptr, str(tet_h5m_path).encode()))

    def set_volume_block(
        self, volume_ids: list[int], block_id: int, name: str = ""
    ) -> int:
        arr = (ctypes.c_uint32 * len(volume_ids))(*volume_ids)
        return int(
            self._lib.meshx_set_volume_block(
                self._ptr, arr, len(volume_ids), block_id, name.encode()
            )
        )

    def create_sideset(
        self,
        surface_ids: list[int],
        sideset_id: int = 0,
        name: str = "",
        bc_type: str = "",
    ) -> int:
        arr = (ctypes.c_uint32 * len(surface_ids))(*surface_ids)
        return int(
            self._lib.meshx_create_sideset(
                self._ptr, arr, len(surface_ids), sideset_id,
                name.encode(), bc_type.encode(),
            )
        )

    def create_sideset_by_plane(
        self,
        point: tuple[float, float, float],
        normal: tuple[float, float, float],
        sideset_id: int = 0,
        name: str = "",
        bc_type: str = "",
        tol: float = 1e-4,
    ) -> int:
        return int(
            self._lib.meshx_create_sideset_plane(
                self._ptr,
                point[0], point[1], point[2],
                normal[0], normal[1], normal[2],
                sideset_id, name.encode(), bc_type.encode(), tol,
            )
        )

    def create_nodeset(
        self, node_indices: list[int], nodeset_id: int = 0, name: str = ""
    ) -> int:
        arr = (ctypes.c_uint32 * len(node_indices))(*node_indices)
        return int(
            self._lib.meshx_create_nodeset(
                self._ptr, arr, len(node_indices), nodeset_id, name.encode()
            )
        )

    def create_nodeset_by_surfaces(
        self, surface_ids: list[int], nodeset_id: int = 0, name: str = ""
    ) -> int:
        arr = (ctypes.c_uint32 * len(surface_ids))(*surface_ids)
        return int(
            self._lib.meshx_create_nodeset_surfaces(
                self._ptr, arr, len(surface_ids), nodeset_id, name.encode()
            )
        )

    def set_volume_mesh_size(
        self, volume_id: int, min_size: float = 0.0, max_size: float = 0.0
    ) -> "Project":
        self._lib.meshx_set_volume_mesh_size(self._ptr, volume_id, min_size, max_size)
        return self

    def set_surface_mesh_size(
        self, surface_id: int, min_size: float = 0.0, max_size: float = 0.0
    ) -> "Project":
        self._lib.meshx_set_surface_mesh_size(self._ptr, surface_id, min_size, max_size)
        return self

    def set_curve_mesh_size(
        self, curve_id: int, min_size: float = 0.0, max_size: float = 0.0
    ) -> "Project":
        self._lib.meshx_set_curve_mesh_size(self._ptr, curve_id, min_size, max_size)
        return self

    def mesh_fem(
        self,
        max_size: float = 0.0,
        min_size: float = 0.0,
        order: int = 1,
        mesher: str = "gmsh",
        curvature_sizing: bool = True,
        size_gradation: float = 1.0,
    ) -> "Project":
        self._check(
            self._lib.meshx_generate_fem_mesh(
                self._ptr, max_size, min_size, int(order),
                mesher.encode(), int(curvature_sizing), size_gradation,
            )
        )
        return self

    def auto_refine_fem(
        self,
        max_iters: int = 4,
        min_jacobian: float = 0.15,
        max_rel_vol_error: float = 0.01,
        max_size: float = 0.0,
        order: int = 1,
    ) -> "Project":
        self._check(
            self._lib.meshx_auto_refine_fem(
                self._ptr, int(max_iters), min_jacobian, max_rel_vol_error,
                max_size, int(order),
            )
        )
        return self

    def local_auto_refine_fem(
        self,
        *,
        target_volumes: Sequence[int] = (),
        target_surfaces: Sequence[int] = (),
        max_iters: int = 4,
        min_jacobian: float = 0.15,
        max_rel_vol_error: float = 0.01,
        max_size: float = 0.0,
        order: int = 1,
    ) -> "Project":
        v_arr = (ctypes.c_uint32 * len(target_volumes))(*target_volumes) if target_volumes else None
        s_arr = (ctypes.c_uint32 * len(target_surfaces))(*target_surfaces) if target_surfaces else None
        self._check(
            self._lib.meshx_local_auto_refine_fem(
                self._ptr, int(max_iters), min_jacobian, max_rel_vol_error,
                max_size, int(order),
                v_arr, len(target_volumes), s_arr, len(target_surfaces),
            )
        )
        return self

    def clear_mesh_sizes(self) -> "Project":
        self._lib.meshx_clear_mesh_sizes(self._ptr)
        return self

    def check_quality(self, min_jacobian: float = 0.10) -> FemQualityReport:
        res = _CFemVerifyResult()
        self._check(
            self._lib.meshx_verify_fem(self._ptr, min_jacobian, ctypes.byref(res))
        )
        return FemQualityReport._from_c(res)

    def fem_quality_details(
        self,
        min_jacobian: float = 0.10,
        max_aspect_ratio: float = 20.0,
        max_rel_vol_error: float = 0.02,
    ) -> dict[str, Any]:
        """Run FEM quality check and return full JSON dict with per-block stats and issues."""
        self._check(
            self._lib.meshx_verify_fem_json(
                self._ptr, min_jacobian, max_aspect_ratio, max_rel_vol_error
            )
        )
        return self._read_json_buf()

    def capture_checkpoint(self) -> int:
        """Capture an in-memory project checkpoint and return its integer ID."""
        cp_id = int(self._lib.meshx_capture_checkpoint(self._ptr))
        if cp_id == 0:
            raise RuntimeError("Failed to capture project checkpoint")
        return cp_id

    def restore_checkpoint(self, checkpoint_id: int) -> "Project":
        """Restore a previously captured in-memory project checkpoint."""
        self._check(self._lib.meshx_restore_checkpoint(self._ptr, int(checkpoint_id)))
        return self

    def save(self, project_dir: str | Path) -> "Project":
        self._check(self._lib.meshx_save_project(self._ptr, str(project_dir).encode()))
        return self

    def load(self, project_dir: str | Path) -> "Project":
        self._check(self._lib.meshx_load_project(self._ptr, str(project_dir).encode()))
        return self

    def state_dict(self) -> dict[str, Any]:
        """Return full structured project state (volumes, surfaces, FEM sets, overrides, bbox)."""
        self._check(self._lib.meshx_project_state_json(self._ptr))
        return self._read_json_buf()

    def export_exodus(
        self,
        exo_path: str | Path,
        *,
        msh_path: str | Path | None = None,
        vtu_path: str | Path | None = None,
        report_json_path: str | Path | None = None,
    ) -> None:
        self._check(
            self._lib.meshx_export_exodus(
                self._ptr,
                str(exo_path).encode(),
                str(msh_path).encode() if msh_path else None,
                str(vtu_path).encode() if vtu_path else None,
                str(report_json_path).encode() if report_json_path else None,
            )
        )

    @property
    def tet_count(self) -> int:
        return int(self._lib.meshx_tet_count(self._ptr))

    @property
    def volumes(self) -> list[VolumeInfo]:
        count = self._lib.meshx_volume_count(self._ptr)
        out: list[VolumeInfo] = []
        for i in range(count):
            vid = ctypes.c_uint32()
            vol = ctypes.c_double()
            nbuf = ctypes.create_string_buffer(256)
            mbuf = ctypes.create_string_buffer(256)
            if self._lib.meshx_volume_info(
                self._ptr, i, ctypes.byref(vid),
                nbuf, 256, mbuf, 256, ctypes.byref(vol),
            ) == 0:
                out.append(
                    VolumeInfo(
                        id=vid.value,
                        name=nbuf.value.decode(),
                        material=mbuf.value.decode(),
                        volume=vol.value,
                    )
                )
        return out

    def triangles(self):
        """Return (nodes[N,3] float64, tris[M,3] uint32) as NumPy arrays."""
        import numpy as np

        n_nodes = ctypes.c_size_t()
        n_tris = ctypes.c_size_t()
        self._lib.meshx_mesh_counts(
            self._ptr, ctypes.byref(n_nodes), ctypes.byref(n_tris)
        )
        nodes = np.empty((n_nodes.value, 3), dtype=np.float64)
        tris = np.empty((n_tris.value, 3), dtype=np.uint32)
        if n_nodes.value > 0 and n_tris.value > 0:
            self._check(
                self._lib.meshx_mesh_copy(
                    self._ptr,
                    nodes.ctypes.data_as(ctypes.POINTER(ctypes.c_double)),
                    tris.ctypes.data_as(ctypes.POINTER(ctypes.c_uint32)),
                )
            )
        return nodes, tris


def from_brep_bytes(
    data: bytes, units: str = "cm", source_unit: str | None = None
) -> Project:
    return Project(units=units).import_brep_bytes(data, source_unit=source_unit)


def from_cadquery(
    cq_obj: Any,
    units: str = "cm",
    *,
    material_tags: Sequence[str] | Mapping[str, str] | None = None,
    source_unit: str | None = None,
    auto_assign_cad_names: bool = True,
) -> Project:
    """Create a Project from a CadQuery Workplane/Shape/Assembly (or Paramak object) via in-memory BREP."""
    return Project(units=units).import_cadquery(
        cq_obj,
        material_tags=material_tags,
        source_unit=source_unit,
        auto_assign_cad_names=auto_assign_cad_names,
    )


def from_paramak(
    pm_obj: Any,
    units: str = "cm",
    *,
    material_tags: Sequence[str] | Mapping[str, str] | None = None,
    source_unit: str | None = None,
    auto_assign_cad_names: bool = True,
) -> Project:
    """Create a Project from a Paramak Reactor or Shape via in-memory BREP."""
    return Project(units=units).import_paramak(
        pm_obj,
        material_tags=material_tags,
        source_unit=source_unit,
        auto_assign_cad_names=auto_assign_cad_names,
    )


def from_build123d(
    b123d_obj: Any,
    units: str = "cm",
    *,
    material_tags: Sequence[str] | Mapping[str, str] | None = None,
    source_unit: str | None = None,
    auto_assign_cad_names: bool = True,
) -> Project:
    """Create a Project from a build123d Shape/Part/Compound via BREP."""
    return Project(units=units).import_build123d(
        b123d_obj,
        material_tags=material_tags,
        source_unit=source_unit,
        auto_assign_cad_names=auto_assign_cad_names,
    )


def from_parastell(
    ps_obj: Any,
    units: str = "cm",
    *,
    material_tags: Sequence[str] | Mapping[str, str] | None = None,
    source_unit: str | None = None,
    auto_assign_cad_names: bool = True,
) -> Project:
    """Create a Project from a ParaStell Stellarator, InVesselBuild, or MagnetSet."""
    return Project(units=units).import_parastell(
        ps_obj,
        material_tags=material_tags,
        source_unit=source_unit,
        auto_assign_cad_names=auto_assign_cad_names,
    )


def from_parastell_yaml(
    yaml_path: str | Path,
    units: str = "cm",
    *,
    python_executable: str | None = None,
    material_tags: Sequence[str] | Mapping[str, str] | None = None,
    source_unit: str | None = None,
    auto_assign_cad_names: bool = True,
) -> Project:
    """Create a Project directly from a ParaStell YAML configuration file."""
    return Project(units=units).import_parastell_yaml(
        yaml_path,
        python_executable=python_executable,
        material_tags=material_tags,
        source_unit=source_unit,
        auto_assign_cad_names=auto_assign_cad_names,
    )


def verify_h5m(
    h5m_path: str | Path,
    ray_samples: int = 1000,
    report_json_path: str | Path | None = None,
) -> VerifyReport:
    res = _CVerifyResult()
    rc = _lib().meshx_verify_h5m(
        str(h5m_path).encode(),
        ray_samples,
        str(report_json_path).encode() if report_json_path else None,
        ctypes.byref(res),
    )
    if rc != 0:
        raise RuntimeError(f"Failed to verify {h5m_path}")
    return VerifyReport._from_c(res)


def retag(
    in_path: str | Path, out_path: str | Path, old_material: str, new_material: str
) -> None:
    rc = _lib().meshx_retag_h5m(
        str(in_path).encode(),
        str(out_path).encode(),
        old_material.encode(),
        new_material.encode(),
    )
    if rc != 0:
        raise RuntimeError(f"Failed to retag {in_path}")


def run_recipe(recipe_path: str | Path) -> VerifyReport:
    res = _CVerifyResult()
    rc = _lib().meshx_run_recipe_file(str(recipe_path).encode(), ctypes.byref(res))
    if rc != 0:
        raise RuntimeError(f"Failed to run recipe {recipe_path}")
    return VerifyReport._from_c(res)


def is_gmsh_available() -> bool:
    return bool(_lib().meshx_is_gmsh_available())


def inspect_file(filepath: str | Path) -> dict[str, Any]:
    """Inspect a CAD or mesh file without mutating an active project."""
    p = Project()
    p._check(p._lib.meshx_inspect_file_json(p._ptr, str(filepath).encode()))
    return p._read_json_buf()


def discover_python_cad_envs() -> list[dict[str, Any]]:
    """Return discovered Python interpreters with cadquery/paramak/build123d/parastell."""
    p = Project()
    p._check(p._lib.meshx_python_cad_envs_json(p._ptr))
    return list(p._read_json_buf().get("envs") or [])
