# SPDX-License-Identifier: BSD-3-Clause
"""Load declarative ParaStell YAML configurations into in-memory Stellarator models."""

from __future__ import annotations

import os
from pathlib import Path
from typing import Any


def is_parastell_yaml_dict(data: Any) -> bool:
    """Return True if a parsed YAML mapping matches ParaStell's config schema."""
    if not isinstance(data, dict):
        return False
    if "input" in data and ("output" in data or "output_exo" in data):
        return False
    return "vmec_file" in data or (
        "invessel_build" in data or "magnet_coils" in data
    )


def _resolve_rel(yaml_dir: Path, raw_path: str) -> str:
    p = Path(str(raw_path))
    if not p.is_absolute():
        return str((yaml_dir / p).resolve())
    return str(p)


def build_stellarator_from_yaml(yaml_path: str | Path) -> Any:
    """Parse a ParaStell YAML config and construct `Stellarator` geometry in memory."""
    import importlib
    import parastell
    import yaml

    if not hasattr(parastell, "Stellarator"):
        parastell.Stellarator = importlib.import_module("parastell.parastell").Stellarator

    cfg_path = Path(yaml_path).resolve()
    yaml_dir = cfg_path.parent
    raw = cfg_path.read_text(encoding="utf-8")
    data = yaml.safe_load(raw)
    if not is_parastell_yaml_dict(data):
        raise ValueError(
            f"{cfg_path.name} is not a ParaStell YAML configuration "
            "(expected 'vmec_file' and 'invessel_build' or 'magnet_coils')."
        )

    vmec_raw = data.get("vmec_file")
    if not vmec_raw:
        raise ValueError(f"ParaStell YAML '{cfg_path.name}' is missing required 'vmec_file'.")
    vmec_path = _resolve_rel(yaml_dir, vmec_raw)

    stell = parastell.Stellarator(vmec_path)

    ivb_raw = data.get("invessel_build")
    if isinstance(ivb_raw, dict) and ivb_raw:
        ivb_cfg = dict(ivb_raw)
        scale_val = ivb_cfg.get("scale")
        if scale_val is not None and abs(float(scale_val) - 100.0) > 1e-6:
            print(
                f"[parastell_loader] Note: invessel_build.scale={scale_val} "
                "(MeshX assumes default m->cm scale=100 unless source_unit is set)."
            )
        ivb_cfg["use_pydagmc"] = False
        if not ivb_cfg.get("split_chamber"):
            ivb_cfg.pop("plasma_mat_tag", None)
            ivb_cfg.pop("sol_mat_tag", None)
        stell.construct_invessel_build(**ivb_cfg)

    mc_raw = data.get("magnet_coils")
    if isinstance(mc_raw, dict) and mc_raw:
        mc_cfg = dict(mc_raw)
        if "coils_file" in mc_cfg and mc_cfg["coils_file"]:
            mc_cfg["coils_file"] = _resolve_rel(yaml_dir, mc_cfg["coils_file"])
            stell.construct_magnets_from_filaments(**mc_cfg)
        elif "geometry_file" in mc_cfg and mc_cfg["geometry_file"]:
            mc_cfg["geometry_file"] = _resolve_rel(yaml_dir, mc_cfg["geometry_file"])
            stell.add_magnets_from_geometry(**mc_cfg)

    return stell


def generate_parastell_yaml_wrapper_code(yaml_path: str | Path) -> str:
    """Render a self-contained Python snippet that constructs a Stellarator from YAML."""
    cfg_abs = str(Path(yaml_path).resolve())
    return (
        "import importlib\n"
        "from pathlib import Path\n"
        "import yaml\n"
        "import parastell\n"
        "if not hasattr(parastell, 'Stellarator'):\n"
        "    parastell.Stellarator = importlib.import_module('parastell.parastell').Stellarator\n"
        f"_cfg = Path({cfg_abs!r})\n"
        "_dir = _cfg.parent\n"
        "_data = yaml.safe_load(_cfg.read_text(encoding='utf-8'))\n"
        "def _res(v):\n"
        "    p = Path(str(v))\n"
        "    return str((_dir / p).resolve()) if not p.is_absolute() else str(p)\n"
        "_vmec = _res(_data['vmec_file'])\n"
        "stellarator = parastell.Stellarator(_vmec)\n"
        "_ivb = _data.get('invessel_build')\n"
        "if isinstance(_ivb, dict) and _ivb:\n"
        "    _kw = dict(_ivb)\n"
        "    _kw['use_pydagmc'] = False\n"
        "    if not _kw.get('split_chamber'):\n"
        "        _kw.pop('plasma_mat_tag', None)\n"
        "        _kw.pop('sol_mat_tag', None)\n"
        "    stellarator.construct_invessel_build(**_kw)\n"
        "_mc = _data.get('magnet_coils')\n"
        "if isinstance(_mc, dict) and _mc:\n"
        "    _mkw = dict(_mc)\n"
        "    if _mkw.get('coils_file'):\n"
        "        _mkw['coils_file'] = _res(_mkw['coils_file'])\n"
        "        stellarator.construct_magnets_from_filaments(**_mkw)\n"
        "    elif _mkw.get('geometry_file'):\n"
        "        _mkw['geometry_file'] = _res(_mkw['geometry_file'])\n"
        "        stellarator.add_magnets_from_geometry(**_mkw)\n"
        "result = stellarator\n"
    )
