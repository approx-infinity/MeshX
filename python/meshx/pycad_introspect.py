# SPDX-License-Identifier: BSD-3-Clause
"""Introspect installed Paramak / CadQuery / build123d Python APIs for AI agents."""

from __future__ import annotations

import ast
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Sequence

from .project import Project, discover_python_cad_envs

_MOD_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_.]*$")
_EXPORT_CALL_RE = re.compile(
    r"(?:\.export_step\s*\(|exporters\.export\s*\(|\.(?:save|to_step|write_step|export_stl)\s*\()"
)

_PROBE_SCRIPT = """
import enum, importlib, inspect, json, sys

mod_name = sys.argv[1]
req_syms = json.loads(sys.argv[2])
mod = importlib.import_module(mod_name)
_PRIORITY = {
    "tokamak_from_plasma", "ball_reactor", "tokamak", "spherical_tokamak", "submersion_tokamak",
    "center_column_shield_cylinder", "layertype", "reactor",
    "workplane", "assembly", "importers", "solid", "part", "compound", "box", "cylinder",
}
pub = sorted(
    (k for k in dir(mod) if not k.startswith("_")),
    key=lambda k: (0 if k.lower() in _PRIORITY else (1 if k[0].islower() else 2), k.lower()),
)
targets = req_syms or pub[:45]
details = {}
for name in targets:
    if not hasattr(mod, name):
        continue
    obj = getattr(mod, name)
    entry = {"kind": type(obj).__name__}
    if isinstance(obj, type) and issubclass(obj, enum.Enum):
        entry["kind"] = "enum"
        entry["members"] = [m.name for m in obj]
    elif callable(obj):
        entry["kind"] = "class" if inspect.isclass(obj) else "function"
        try:
            entry["signature"] = f"{name}{inspect.signature(obj)}"
        except Exception:
            pass
    doc = inspect.getdoc(obj) or ""
    if doc:
        entry["doc"] = " ".join(doc.splitlines()[:3])[:260]
    details[name] = entry

print(json.dumps({
    "module": mod_name,
    "version": getattr(mod, "__version__", ""),
    "public_symbols": pub,
    "details": details,
}))
"""


def _pick_python(module_name: str, python_executable: str | None) -> tuple[str, list[dict[str, Any]]]:
    if python_executable:
        return python_executable, []
    try:
        envs = discover_python_cad_envs()
    except Exception:  # noqa: BLE001
        envs = []
    root = module_name.split(".", 1)[0]
    if root == "paramak":
        for e in envs:
            if e.get("has_paramak"):
                return str(e["python_path"]), envs
    elif root == "cadquery":
        for e in envs:
            if e.get("has_cadquery"):
                return str(e["python_path"]), envs
    elif root == "build123d":
        for e in envs:
            if e.get("has_build123d"):
                return str(e["python_path"]), envs
    if envs:
        return str(envs[0]["python_path"]), envs
    return sys.executable, envs


def inspect_python_cad_api(
    module: str = "paramak",
    *,
    symbols: Sequence[str] | None = None,
    python_executable: str | None = None,
) -> dict[str, Any]:
    """Return installed module version, public symbols, and exact signatures."""
    mod_name = str(module or "paramak").strip()
    if not _MOD_RE.match(mod_name):
        raise ValueError(f"Invalid Python module name: {mod_name!r}")

    py_bin, envs = _pick_python(mod_name, python_executable)
    req_syms = [str(s) for s in (symbols or ())]
    proc = subprocess.run(
        [py_bin, "-c", _PROBE_SCRIPT, mod_name, json.dumps(req_syms)],
        text=True,
        capture_output=True,
        timeout=20,
    )
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout).strip()
        raise RuntimeError(f"Failed to inspect '{mod_name}' via {py_bin}: {err}")
    data = json.loads(proc.stdout.strip())
    data["python"] = py_bin
    data["discovered_envs"] = envs
    data["meshx_script_contract"] = (
        "Assign geometry to `result = ...` (or call `show_object(result)`). "
        "MeshX extracts solids directly from memory; do NOT call .export_step() or cq.exporters.export()."
    )
    return data


_PARAMAK_COOKBOOK = """Verified Paramak Tokamak Pattern (exact API in this MeshX build):
```python
import paramak

result = paramak.tokamak_from_plasma(
    radial_build=[
        (paramak.LayerType.GAP, 10),
        (paramak.LayerType.SOLID, 30),   # central solenoid / inner column
        (paramak.LayerType.SOLID, 50),   # inner TF leg / shield
        (paramak.LayerType.SOLID, 10),   # inner first wall / vessel
        (paramak.LayerType.SOLID, 120),  # inboard blanket
        (paramak.LayerType.SOLID, 20),   # first wall
        (paramak.LayerType.GAP, 60),     # scrape-off layer gap
        (paramak.LayerType.PLASMA, 300), # plasma core (only one PLASMA layer)
        (paramak.LayerType.GAP, 60),
        (paramak.LayerType.SOLID, 20),   # outboard first wall
        (paramak.LayerType.SOLID, 120),  # outboard blanket
        (paramak.LayerType.SOLID, 10),   # outer vacuum vessel
    ],
    elongation=2,
    triangularity=0.55,
    rotation_angle=360,  # use 180 for half-sector FEM studies
)
```
Rules:
- NEVER invent `paramak.Tokamak` or `paramak.ToroidalFieldCoilSquare` — use `paramak.tokamak_from_plasma` with `paramak.LayerType.GAP|SOLID|PLASMA`, or call `meshx_build_paramak_tokamak_script`.
- Always assign to `result = ...` and NEVER call `.export_step()` or `cq.exporters.export()`.
- Always validate your script with `meshx_validate_python_script` BEFORE proposing `meshx_gui_set_script` to the user."""

_CADQUERY_COOKBOOK = """Verified CadQuery / build123d Pattern for MeshX:
```python
import cadquery as cq

assy = cq.Assembly()
assy.add(cq.Workplane("XY").cylinder(100, 30), name="core")
assy.add(cq.Workplane("XY").cylinder(120, 60).cut(cq.Workplane("XY").cylinder(130, 45)), name="shell")
result = assy
```
Rules: Assign final shape/assembly to `result = ...`. Do NOT export `.step`/`.stl` files unless explicitly asked. Validate with `meshx_validate_python_script` first."""

_DAGMC_COOKBOOK = """Verified DAGMC Pipeline Steps:
1. Check overlaps & geometry (`check`, `heal tolerance=1e-6`, `imprint`).
2. Assign material names (`assign volume <id|name> material <mat>` or GUI CLI `assign vol <id> mat <name>`).
3. Wrap geometry in a `graveyard` volume with material `Graveyard` if absent.
4. Facet surfaces (`facet`) -> verify (`verify`) -> export `.h5m` (`export_dagmc`)."""

_FEM_COOKBOOK = """Verified FEM / Exodus II Pipeline Steps:
1. Remove non-solid cavities if meshing only solids (e.g., `delete volume plasma`).
2. `heal tolerance=1e-6` then `imprint` shared interfaces for conformal meshes.
3. Define blocks (`block <id> add vol <id|name>`) & BCs (`sideset` / `nodeset`).
4. Mesh (`mesh_fem` / CLI `mesh` commands), check element quality (Jacobian), then export `.exo`/`.msh`/`.vtu`."""


def get_domain_cookbook(topic: str = "paramak") -> str:
    """Return a concise, verified MeshX recipe for a domain topic."""
    t = str(topic or "").strip().lower()
    if any(k in t for k in ("tokamak", "paramak", "plasma", "reactor", "fusion")):
        return _PARAMAK_COOKBOOK
    if any(k in t for k in ("fem", "exodus", "tet", "sideset", "nodeset", "block", "gmsh")):
        return _FEM_COOKBOOK
    if any(k in t for k in ("dagmc", "openmc", "graveyard", "h5m", "watertight", "facet")):
        return _DAGMC_COOKBOOK
    return _CADQUERY_COOKBOOK


def render_paramak_tokamak_script(
    *,
    plasma_thickness: float = 300.0,
    inner_gap: float = 10.0,
    solenoid_thickness: float = 30.0,
    tf_coil_thickness: float = 50.0,
    inner_vessel_thickness: float = 10.0,
    inboard_blanket_thickness: float = 120.0,
    first_wall_thickness: float = 20.0,
    scrape_off_gap: float = 60.0,
    outboard_blanket_thickness: float = 120.0,
    outer_vessel_thickness: float = 10.0,
    elongation: float = 2.0,
    triangularity: float = 0.55,
    rotation_angle: float = 360.0,
    extra_radial_build: list[dict[str, Any]] | None = None,
) -> str:
    """Build a verified `paramak.tokamak_from_plasma` script ready for MeshX."""
    if extra_radial_build:
        layers: list[tuple[str, float]] = []
        for item in extra_radial_build:
            kind = str(item.get("type", "SOLID")).strip().upper()
            if kind not in {"GAP", "SOLID", "PLASMA"}:
                raise ValueError(f"Unsupported LayerType '{kind}'; expected GAP, SOLID, or PLASMA")
            val = float(item["thickness"])
            if val <= 0:
                raise ValueError("Layer thickness must be positive")
            layers.append((kind, val))
    else:
        candidates = [
            ("GAP", inner_gap),
            ("SOLID", solenoid_thickness),
            ("SOLID", tf_coil_thickness),
            ("SOLID", inner_vessel_thickness),
            ("SOLID", inboard_blanket_thickness),
            ("SOLID", first_wall_thickness),
            ("GAP", scrape_off_gap),
            ("PLASMA", plasma_thickness),
            ("GAP", scrape_off_gap),
            ("SOLID", first_wall_thickness),
            ("SOLID", outboard_blanket_thickness),
            ("SOLID", outer_vessel_thickness),
        ]
        for kind, val in candidates:
            if float(val) <= 0:
                raise ValueError(f"{kind} thickness must be positive, got {val}")
        layers = [(k, float(v)) for k, v in candidates]

    def _fmt_num(x: float) -> str:
        return str(int(x)) if float(x).is_integer() else f"{float(x):g}"

    lines = [
        "# SPDX-License-Identifier: BSD-3-Clause",
        "import paramak",
        "",
        "result = paramak.tokamak_from_plasma(",
        "    radial_build=[",
    ]
    for kind, val in layers:
        lines.append(f"        (paramak.LayerType.{kind}, {_fmt_num(val)}),")
    lines.extend(
        [
            "    ],",
            f"    elongation={_fmt_num(float(elongation))},",
            f"    triangularity={_fmt_num(float(triangularity))},",
            f"    rotation_angle={_fmt_num(float(rotation_angle))},",
            ")",
        ]
    )
    return "\n".join(lines) + "\n"


def _detect_script_module(code: str) -> str:
    lower = code.lower()
    if "paramak" in lower:
        return "paramak"
    if "build123d" in lower:
        return "build123d"
    if "cadquery" in lower:
        return "cadquery"
    return "paramak"


def _error_hint(err: str, code: str) -> str:
    low_err = err.lower()
    low_code = code.lower()
    if "tokamak" in low_code or "paramak" in low_code:
        if (
            "has no attribute" in low_err
            or "tokamak(" in low_code
            or "toroidalfieldcoil" in low_code
            or "centercolumnshield" in low_code
        ):
            return (
                "This Paramak installation uses `paramak.tokamak_from_plasma("
                "radial_build=[(paramak.LayerType.GAP|SOLID|PLASMA, thickness), ...], "
                "elongation=..., triangularity=..., rotation_angle=...)` assigned to `result`. "
                "Call `meshx_build_paramak_tokamak_script` to generate a verified baseline script."
            )
    if "no cad shape" in low_err or "result" in low_err:
        return (
            "Assign your final solid, compound, reactor, or Assembly to `result = ...` "
            "(or call `show_object(result)`)."
        )
    if "no python cad environment" in low_err or "no python environment" in low_err or "no module named" in low_err:
        return (
            "Call `meshx_inspect_python_api` first to discover the working Python executable "
            "and installed packages (`discovered_envs`)."
        )
    return "Fix the script error shown above and re-run `meshx_validate_python_script` before editing the GUI script."


def validate_python_cad_script(
    script_code: str,
    *,
    python_executable: str | None = None,
    source_unit: str | None = None,
    allow_file_export: bool = False,
) -> dict[str, Any]:
    """Dry-run a Python CAD script on an isolated temporary Project without touching the GUI."""
    code = str(script_code or "")
    if not code.strip():
        return {
            "valid": False,
            "error": "Script is empty.",
            "hint": "Provide valid Python code assigning geometry to `result = ...`.",
        }

    try:
        ast.parse(code)
    except SyntaxError as exc:
        return {
            "valid": False,
            "error": f"SyntaxError at line {exc.lineno}, col {exc.offset}: {exc.msg}",
            "hint": "Fix Python syntax before validating.",
        }

    warnings: list[str] = []
    if not allow_file_export and _EXPORT_CALL_RE.search(code):
        warnings.append(
            "Script contains file-export calls (.export_step / exporters.export / .save). "
            "Remove them unless the user explicitly asked to export files; MeshX extracts `result` directly from memory."
        )

    mod_hint = _detect_script_module(code)
    chosen_py = python_executable
    if not chosen_py:
        py_candidate, envs = _pick_python(mod_hint, None)
        if envs or os.path.basename(py_candidate) != os.path.basename(sys.executable):
            chosen_py = py_candidate

    with tempfile.TemporaryDirectory(prefix="meshx_dryrun_") as tmpdir:
        tmp_path = Path(tmpdir) / "validate_model.py"
        tmp_path.write_text(code, encoding="utf-8")
        proj = Project(units="cm")
        try:
            res = proj.import_python_script(
                str(tmp_path),
                python_executable=chosen_py,
                source_unit=source_unit,
            )
            st = proj.state_dict()
        except Exception as exc:  # noqa: BLE001
            err = str(exc)
            return {
                "valid": False,
                "python": chosen_py or "",
                "warnings": warnings,
                "error": err,
                "hint": _error_hint(err, code),
            }

    vols = st.get("volumes") or []
    return {
        "valid": True,
        "python": chosen_py or "",
        "warnings": warnings,
        "volume_count": st.get("volume_count", len(vols)),
        "volumes": [
            {"id": v.get("id"), "name": v.get("name"), "volume": v.get("volume")}
            for v in vols[:20]
        ],
        "log": res.get("log", [])[-10:] if isinstance(res, dict) else [],
    }
