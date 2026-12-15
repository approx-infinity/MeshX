# SPDX-License-Identifier: BSD-3-Clause
"""In-memory extraction of OCCT solids, names, colors, and material tags from
CadQuery, Paramak, build123d, and raw OCP geometry objects."""

from __future__ import annotations

from dataclasses import dataclass
from fnmatch import fnmatch
import io
import tempfile
from typing import Any, Mapping, Sequence


@dataclass
class ExtractedSolid:
    """Single OCCT solid paired with optional name, material, color, and source item index."""

    ocp_solid: Any
    name: str = ""
    material: str = ""
    color: tuple[float, float, float] | None = None
    group_index: int = 0


def _mod(obj: Any) -> str:
    return getattr(type(obj), "__module__", "") or ""


def is_cq_assembly(obj: Any) -> bool:
    return hasattr(obj, "traverse") and hasattr(obj, "children") and (
        hasattr(obj, "toCompound") or hasattr(obj, "objects") or "cadquery" in _mod(obj) or "paramak" in _mod(obj)
    )


def is_cq_workplane(obj: Any) -> bool:
    return hasattr(obj, "vals") and hasattr(obj, "newObject")


def is_cq_shape(obj: Any) -> bool:
    return hasattr(obj, "wrapped") and hasattr(obj, "Solids") and (
        "cadquery" in _mod(obj) or not hasattr(obj, "solids")
    )


def is_paramak_reactor(obj: Any) -> bool:
    return (not is_cq_assembly(obj)) and hasattr(obj, "shapes_and_components") and (
        "paramak" in _mod(obj) or hasattr(obj, "solid")
    )


def is_paramak_shape(obj: Any) -> bool:
    return (not is_paramak_reactor(obj)) and (not is_cq_assembly(obj)) and hasattr(obj, "solid") and (
        "paramak" in _mod(obj) or hasattr(obj, "material_tag")
    )


def is_parastell_stellarator(obj: Any) -> bool:
    return (not is_cq_assembly(obj)) and hasattr(obj, "invessel_build") and hasattr(obj, "magnet_set") and (
        "parastell" in _mod(obj) or hasattr(obj, "construct_invessel_build")
    )


def is_parastell_invessel(obj: Any) -> bool:
    return (
        (not is_cq_assembly(obj))
        and (not is_parastell_stellarator(obj))
        and hasattr(obj, "Components")
        and hasattr(obj, "extract_solids_and_mat_tags")
    )


def is_parastell_magnets(obj: Any) -> bool:
    return (not is_cq_assembly(obj)) and hasattr(obj, "coil_solids") and hasattr(obj, "all_coil_solids")


def _parastell_default_color(tag: str) -> tuple[float, float, float]:
    k = tag.lower()
    if "plasma" in k:
        return (0.88, 0.25, 0.72)
    if "sol" in k or "chamber" in k or "vacuum" in k:
        return (0.55, 0.75, 0.92)
    if "first" in k or "wall" in k:
        return (0.62, 0.68, 0.76)
    if "blanket" in k or "breeder" in k:
        return (0.18, 0.65, 0.45)
    if "shield" in k:
        return (0.28, 0.45, 0.78)
    if "coil" in k or "magnet" in k or "case" in k or "winding" in k:
        return (0.82, 0.48, 0.18)
    return (0.45, 0.58, 0.72)


def is_build123d(obj: Any) -> bool:
    return (
        not is_cq_assembly(obj)
        and not is_cq_workplane(obj)
        and not is_cq_shape(obj)
        and (
            (hasattr(obj, "solids") and callable(obj.solids))
            or hasattr(obj, "part")
            or ("build123d" in _mod(obj) and hasattr(obj, "wrapped"))
        )
    )


def is_ocp_shape(obj: Any) -> bool:
    return (hasattr(obj, "ShapeType") and hasattr(obj, "IsNull")) or "OCP.TopoDS" in _mod(obj)


def _norm_color(col: Any) -> tuple[float, float, float] | None:
    if col is None:
        return None
    if hasattr(col, "toTuple"):
        col = col.toTuple()
    elif hasattr(col, "to_tuple"):
        col = col.to_tuple()
    if isinstance(col, (tuple, list)) and len(col) >= 3:
        rgb = [float(col[0]), float(col[1]), float(col[2])]
        if max(rgb) > 1.0:
            rgb = [c / 255.0 for c in rgb]
        return (rgb[0], rgb[1], rgb[2])
    return None


def _solids_from_ocp(ocp_shape: Any) -> list[Any]:
    try:
        from OCP.TopAbs import TopAbs_SHELL, TopAbs_SOLID
        from OCP.TopExp import TopExp_Explorer
        from OCP.TopoDS import TopoDS
    except ImportError:
        return [ocp_shape]

    if ocp_shape is None or (hasattr(ocp_shape, "IsNull") and ocp_shape.IsNull()):
        return []
    if not hasattr(ocp_shape, "ShapeType"):
        return [ocp_shape]
    out: list[Any] = []
    exp = TopExp_Explorer(ocp_shape, TopAbs_SOLID)
    while exp.More():
        s = TopoDS.Solid_s(exp.Current())
        if not s.IsNull():
            out.append(s)
        exp.Next()
    if not out:
        try:
            from OCP.ShapeFix import ShapeFix_Solid

            sexp = TopExp_Explorer(ocp_shape, TopAbs_SHELL)
            while sexp.More():
                sh = TopoDS.Shell_s(sexp.Current())
                solid = ShapeFix_Solid().SolidFromShell(sh)
                if not solid.IsNull():
                    out.append(solid)
                sexp.Next()
        except Exception:
            pass
    return out


def extract_solids(obj: Any) -> tuple[list[ExtractedSolid], int]:
    """Flatten `obj` into `(entries, num_logical_groups)`.

    Supports Paramak `Reactor`/`Shape`, CadQuery `Assembly`/`Workplane`/`Shape`,
    build123d `Shape`/`Part`/`Compound`, raw `OCP.TopoDS_Shape`, dicts, and lists.
    """
    entries: list[ExtractedSolid] = []
    group_counter = [0]

    def next_group() -> int:
        idx = group_counter[0]
        group_counter[0] += 1
        return idx

    def walk(cur: Any, *, name: str = "", material: str = "", color: Any = None, grp: int | None = None) -> None:
        if cur is None:
            return
        if is_parastell_stellarator(cur):
            ivb = getattr(cur, "invessel_build", None)
            mag = getattr(cur, "magnet_set", None)
            if ivb is None and mag is None:
                raise ValueError(
                    "ParaStell Stellarator has no constructed geometry; call "
                    "construct_invessel_build() and/or construct_magnets_from_filaments()."
                )
            if ivb is not None:
                walk(ivb, color=color)
            if mag is not None:
                walk(mag, color=color)
            return

        if is_parastell_invessel(cur):
            if getattr(cur, "use_pydagmc", False) and not getattr(cur, "Components", None):
                raise ValueError(
                    "ParaStell InVesselBuild with use_pydagmc=True skips CadQuery solids; "
                    "use use_pydagmc=False for MeshX extraction."
                )
            comps = getattr(cur, "Components", None) or {}
            rb = getattr(cur, "radial_build", None)
            rb_map = getattr(rb, "radial_build", None) or {}
            if isinstance(comps, Mapping) and comps:
                for comp_name, solid_obj in comps.items():
                    meta = rb_map.get(comp_name, {}) if isinstance(rb_map, Mapping) else {}
                    mat = (meta.get("mat_tag") if isinstance(meta, Mapping) else None) or str(comp_name)
                    col = color if color is not None else _parastell_default_color(f"{comp_name} {mat}")
                    walk(solid_obj, name=str(comp_name), material=str(mat), color=col, grp=next_group())
                return
            solids_list, mat_tags_list = cur.extract_solids_and_mat_tags()
            for idx, (solid_obj, mat) in enumerate(zip(solids_list, mat_tags_list), start=1):
                nm = f"invessel_{idx:02d}"
                col = color if color is not None else _parastell_default_color(str(mat))
                walk(solid_obj, name=nm, material=str(mat), color=col, grp=next_group())
            return

        if is_parastell_magnets(cur):
            coil_groups = list(getattr(cur, "coil_solids", None) or [])
            raw_mat = getattr(cur, "mat_tag", None) or material or "magnets"
            col = color if color is not None else _parastell_default_color("magnet")
            has_pair_tags = isinstance(raw_mat, (list, tuple)) and len(raw_mat) >= 2
            for idx, coil_item in enumerate(coil_groups, start=1):
                parts = list(coil_item) if isinstance(coil_item, (list, tuple)) else [coil_item]
                if len(parts) == 2 and has_pair_tags:
                    walk(parts[0], name=f"coil_{idx:02d}_case", material=str(raw_mat[0]), color=col, grp=next_group())
                    walk(parts[1], name=f"coil_{idx:02d}_winding", material=str(raw_mat[1]), color=col, grp=next_group())
                else:
                    tag = str(raw_mat[0] if isinstance(raw_mat, (list, tuple)) else raw_mat)
                    for part in parts:
                        walk(part, name=f"coil_{idx:02d}", material=tag, color=col, grp=next_group())
            return

        if is_paramak_reactor(cur):
            if not getattr(cur, "shapes_and_components", None) and hasattr(cur, "create_solids"):
                cur.create_solids()
            comps = list(getattr(cur, "shapes_and_components", []) or [])
            if comps:
                for comp in comps:
                    walk(
                        comp,
                        name=getattr(comp, "name", "") or name,
                        material=getattr(comp, "material_tag", "") or material,
                        color=getattr(comp, "color", None) or color,
                    )
                return
            walk(
                cur.solid,
                name=getattr(cur, "name", "") or name,
                material=getattr(cur, "material_tag", "") or material,
                color=color,
                grp=next_group(),
            )
            return

        if is_paramak_shape(cur):
            g = next_group() if grp is None else grp
            mat = getattr(cur, "material_tag", None) or material
            nm = getattr(cur, "name", None) or name
            col = getattr(cur, "color", None) or color
            walk(cur.solid, name=nm, material=mat, color=col, grp=g)
            return

        if is_cq_assembly(cur):
            def walk_assy(node: Any, parent_loc: Any) -> None:
                if parent_loc is not None and node.loc is not None:
                    loc = parent_loc * node.loc
                else:
                    loc = node.loc if node.loc is not None else parent_loc
                node_name = getattr(node, "name", "") or name
                meta = getattr(node, "metadata", None) or {}
                node_mat = meta.get("material") or meta.get("material_tag") or material
                node_col = getattr(node, "color", None) or color
                if node.obj is not None:
                    g = next_group()
                    raw_items = node.obj.vals() if hasattr(node.obj, "vals") else [node.obj]
                    for item in raw_items:
                        if hasattr(item, "moved") and loc is not None:
                            item = item.moved(loc)
                        walk(item, name=node_name, material=node_mat, color=node_col, grp=g)
                for child in getattr(node, "children", []):
                    walk_assy(child, loc)

            walk_assy(cur, None)
            return

        if is_cq_workplane(cur):
            g = next_group() if grp is None else grp
            for v in cur.vals():
                walk(v, name=name, material=material, color=color, grp=g)
            return

        if is_cq_shape(cur):
            g = next_group() if grp is None else grp
            rgb = _norm_color(color)
            for s in cur.Solids():
                entries.append(ExtractedSolid(s.wrapped, str(name or ""), str(material or ""), rgb, g))
            return

        if is_build123d(cur):
            g = next_group() if grp is None else grp
            nm = getattr(cur, "label", "") or getattr(cur, "name", "") or name
            mat = getattr(cur, "material_tag", "") or material
            col_raw = getattr(cur, "color", None) or color
            if hasattr(cur, "part") and cur.part is not None:
                walk(cur.part, name=nm, material=mat, color=col_raw, grp=g)
                return
            kids = list(getattr(cur, "children", []) or [])
            if kids:
                before_n = len(entries)
                for ch in kids:
                    walk(
                        ch,
                        name=getattr(ch, "label", "") or getattr(ch, "name", "") or nm,
                        material=getattr(ch, "material_tag", "") or mat,
                        color=getattr(ch, "color", None) or col_raw,
                    )
                if len(entries) > before_n:
                    return
            rgb = _norm_color(col_raw)
            if hasattr(cur, "solids"):
                for s in cur.solids():
                    for solid in _solids_from_ocp(s.wrapped):
                        entries.append(ExtractedSolid(solid, str(nm or ""), str(mat or ""), rgb, g))
            elif hasattr(cur, "wrapped"):
                for s in _solids_from_ocp(cur.wrapped):
                    entries.append(ExtractedSolid(s, str(nm or ""), str(mat or ""), rgb, g))
            return

        if is_ocp_shape(cur):
            g = next_group() if grp is None else grp
            rgb = _norm_color(color)
            for s in _solids_from_ocp(cur):
                entries.append(ExtractedSolid(s, str(name or ""), str(material or ""), rgb, g))
            return

        if isinstance(cur, Mapping):
            for k, v in cur.items():
                walk(v, name=str(k), material=str(k), color=color)
            return

        if isinstance(cur, (list, tuple)):
            if len(cur) == 2 and isinstance(cur[1], str) and not isinstance(cur[0], str):
                walk(cur[0], name=name or cur[1], material=cur[1], color=color)
            else:
                for item in cur:
                    walk(item, name=name, material=material, color=color)
            return

        if hasattr(cur, "to_cadquery"):
            walk(cur.to_cadquery(), name=name, material=material, color=color)
            return
        if hasattr(cur, "assembly"):
            walk(cur.assembly, name=name, material=material, color=color)
            return
        if hasattr(cur, "toCompound"):
            walk(cur.toCompound(), name=name, material=material, color=color)
            return

        raise TypeError(f"Unsupported CAD object type for meshx: {type(cur)!r}")

    walk(obj)
    if not entries:
        raise ValueError(f"No solids found in CAD object of type {type(obj).__name__}")
    return entries, group_counter[0]


def apply_material_tags(
    entries: list[ExtractedSolid],
    num_groups: int,
    material_tags: Sequence[str] | Mapping[str, str] | None,
) -> None:
    if material_tags is None:
        return
    if isinstance(material_tags, Mapping):
        for e in entries:
            if e.name in material_tags:
                e.material = str(material_tags[e.name])
                continue
            for pat, mat in material_tags.items():
                if fnmatch(e.name, pat):
                    e.material = str(mat)
                    break
        return
    tags = [str(t) for t in material_tags]
    if len(tags) == len(entries):
        for e, t in zip(entries, tags):
            e.material = t
        return
    if len(tags) == num_groups and num_groups > 0:
        for e in entries:
            e.material = tags[e.group_index]
        return
    raise ValueError(
        f"material_tags length ({len(tags)}) does not match solid count ({len(entries)})"
        + (f" or component count ({num_groups})" if num_groups != len(entries) else "")
    )


def solids_to_brep_bytes(entries: Sequence[ExtractedSolid]) -> bytes:
    """Serialize `entries` into a single OCCT BREP compound byte buffer in memory."""
    from OCP.BRep import BRep_Builder
    from OCP.TopoDS import TopoDS_Compound

    builder = BRep_Builder()
    comp = TopoDS_Compound()
    builder.MakeCompound(comp)
    for e in entries:
        builder.Add(comp, e.ocp_solid)

    try:
        from OCP.BRepTools import BRepTools
        from OCP.TopTools import TopTools_FormatVersion

        with tempfile.NamedTemporaryFile(suffix=".brep") as tmp:
            if hasattr(BRepTools, "Write_s") and BRepTools.Write_s(
                comp, tmp.name, False, False, TopTools_FormatVersion.TopTools_FormatVersion_VERSION_1
            ):
                return open(tmp.name, "rb").read()
    except Exception:
        pass

    try:
        import cadquery as cq

        buf = io.BytesIO()
        cq.Compound(comp).exportBrep(buf)
        return buf.getvalue()
    except ImportError:
        from OCP.BRepTools import BRepTools

        with tempfile.NamedTemporaryFile(suffix=".brep") as tmp:
            if hasattr(BRepTools, "Write_s"):
                BRepTools.Write_s(comp, tmp.name)
            else:
                BRepTools.Write(comp, tmp.name)
            return open(tmp.name, "rb").read()
