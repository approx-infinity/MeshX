// SPDX-License-Identifier: BSD-3-Clause
#include <string>

namespace meshx::api::detail {

std::string build_cad_extractor_py() {
  return R"PY(
import inspect
import runpy
import sys
from pathlib import Path

script_path = Path(sys.argv[1]).resolve()
out_dir = Path(sys.argv[2]).resolve()
target_name = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else ""

sys.path.insert(0, str(script_path.parent))
shown = []

def show_object(obj, name=None, options=None):
    shown.append((obj, name, options or {}))

ns = runpy.run_path(
    str(script_path),
    init_globals={"show_object": show_object},
    run_name="__main__",
)

def _mod(obj):
    return getattr(type(obj), "__module__", "") or ""

def _is_cq_assembly(o):
    return hasattr(o, "traverse") and hasattr(o, "children") and (
        hasattr(o, "toCompound") or hasattr(o, "objects") or "cadquery" in _mod(o) or "paramak" in _mod(o)
    )

def _is_cq_workplane(o):
    return hasattr(o, "vals") and hasattr(o, "newObject")

def _is_cq_shape(o):
    return hasattr(o, "wrapped") and hasattr(o, "Solids") and (
        "cadquery" in _mod(o) or not hasattr(o, "solids")
    )

def _is_paramak_reactor(o):
    return (not _is_cq_assembly(o)) and hasattr(o, "shapes_and_components") and (
        "paramak" in _mod(o) or hasattr(o, "solid")
    )

def _is_paramak_shape(o):
    return (not _is_paramak_reactor(o)) and (not _is_cq_assembly(o)) and hasattr(o, "solid") and (
        "paramak" in _mod(o) or hasattr(o, "material_tag")
    )

def _is_b123d(o):
    return (
        not _is_cq_assembly(o)
        and not _is_cq_workplane(o)
        and not _is_cq_shape(o)
        and (
            (hasattr(o, "solids") and callable(o.solids))
            or hasattr(o, "part")
            or ("build123d" in _mod(o) and hasattr(o, "wrapped"))
        )
    )

def _is_ocp_shape(o):
    return (hasattr(o, "ShapeType") and hasattr(o, "IsNull")) or "OCP.TopoDS" in _mod(o)

def _norm_color(col):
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

def _clean(val):
    if val is None:
        return ""
    return str(val).replace("|", "_").replace("\n", " ").replace("\r", " ").strip()

def _solids_from_ocp(ocp_shape):
    from OCP.TopExp import TopExp_Explorer
    from OCP.TopAbs import TopAbs_SOLID, TopAbs_SHELL
    from OCP.TopoDS import TopoDS
    out = []
    if ocp_shape is None or (hasattr(ocp_shape, "IsNull") and ocp_shape.IsNull()):
        return out
    if not hasattr(ocp_shape, "ShapeType"):
        return [ocp_shape]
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

entries = []  # (ocp_solid, name, material, color)

def _extract(obj, name="", material="", color=None):
    if obj is None:
        return
    if _is_paramak_reactor(obj):
        if not getattr(obj, "shapes_and_components", None) and hasattr(obj, "create_solids"):
            obj.create_solids()
        comps = list(getattr(obj, "shapes_and_components", []) or [])
        if comps:
            for comp in comps:
                _extract(comp, name=getattr(comp, "name", "") or name,
                         material=getattr(comp, "material_tag", "") or material,
                         color=getattr(comp, "color", None) or color)
            return
        _extract(obj.solid, name=getattr(obj, "name", "") or name,
                 material=getattr(obj, "material_tag", "") or material, color=color)
        return
    if _is_paramak_shape(obj):
        mat = getattr(obj, "material_tag", None) or material
        nm = getattr(obj, "name", None) or name
        col = getattr(obj, "color", None) or color
        _extract(obj.solid, name=nm, material=mat, color=col)
        return
    if _is_cq_assembly(obj):
        def walk(node, parent_loc):
            if parent_loc is not None and node.loc is not None:
                loc = parent_loc * node.loc
            else:
                loc = node.loc if node.loc is not None else parent_loc
            node_name = getattr(node, "name", "") or name
            meta = getattr(node, "metadata", None) or {}
            node_mat = meta.get("material") or meta.get("material_tag") or material
            node_col = getattr(node, "color", None) or color
            if node.obj is not None:
                raw_objs = node.obj.vals() if hasattr(node.obj, "vals") else [node.obj]
                for item in raw_objs:
                    if hasattr(item, "moved") and loc is not None:
                        item = item.moved(loc)
                    elif hasattr(item, "wrapped") and loc is not None:
                        item = item.locate(loc) if hasattr(item, "locate") else item
                    _extract(item, name=node_name, material=node_mat, color=node_col)
            for child in getattr(node, "children", []):
                walk(child, loc)
        walk(obj, None)
        return
    if _is_cq_workplane(obj):
        for v in obj.vals():
            _extract(v, name=name, material=material, color=color)
        return
    if _is_cq_shape(obj):
        col = _norm_color(color)
        for s in obj.Solids():
            entries.append((s.wrapped, _clean(name), _clean(material), col))
        return
    if _is_b123d(obj):
        nm = getattr(obj, "label", "") or getattr(obj, "name", "") or name
        mat = getattr(obj, "material_tag", "") or material
        col_raw = getattr(obj, "color", None) or color
        if hasattr(obj, "part") and obj.part is not None:
            _extract(obj.part, name=nm, material=mat, color=col_raw)
            return
        kids = list(getattr(obj, "children", []) or [])
        if kids:
            before_n = len(entries)
            for ch in kids:
                _extract(ch, name=getattr(ch, "label", "") or getattr(ch, "name", "") or nm,
                         material=getattr(ch, "material_tag", "") or mat,
                         color=getattr(ch, "color", None) or col_raw)
            if len(entries) > before_n:
                return
        col = _norm_color(col_raw)
        if hasattr(obj, "solids"):
            for s in obj.solids():
                for solid in _solids_from_ocp(s.wrapped):
                    if not hasattr(solid, "IsNull") or not solid.IsNull():
                        entries.append((solid, _clean(nm), _clean(mat), col))
        elif hasattr(obj, "wrapped"):
            for s in _solids_from_ocp(obj.wrapped):
                if not hasattr(s, "IsNull") or not s.IsNull():
                    entries.append((s, _clean(nm), _clean(mat), col))
        return
    if _is_ocp_shape(obj):
        col = _norm_color(color)
        for s in _solids_from_ocp(obj):
            entries.append((s, _clean(name), _clean(material), col))
        return
    if isinstance(obj, dict):
        for k, v in obj.items():
            _extract(v, name=str(k), material=str(k), color=color)
        return
    if isinstance(obj, (list, tuple)):
        if len(obj) == 2 and isinstance(obj[1], str) and not isinstance(obj[0], str):
            _extract(obj[0], name=name or obj[1], material=obj[1], color=color)
        else:
            for item in obj:
                _extract(item, name=name, material=material, color=color)
        return
    if hasattr(obj, "to_cadquery"):
        _extract(obj.to_cadquery(), name=name, material=material, color=color)
        return
    if hasattr(obj, "assembly"):
        _extract(obj.assembly, name=name, material=material, color=color)
        return
    if hasattr(obj, "toCompound"):
        _extract(obj.toCompound(), name=name, material=material, color=color)

def _is_cad_candidate(v):
    return (
        _is_paramak_reactor(v) or _is_cq_assembly(v) or _is_paramak_shape(v)
        or _is_cq_workplane(v) or _is_cq_shape(v) or _is_b123d(v)
        or _is_ocp_shape(v) or hasattr(v, "to_cadquery") or hasattr(v, "assembly")
        or hasattr(v, "toCompound")
        or (isinstance(v, (list, tuple)) and any(_is_cad_candidate(i) for i in v))
    )

primary_obj = None
if target_name:
    if target_name not in ns:
        raise RuntimeError(f"Target variable '{target_name}' not found in {script_path.name}")
    primary_obj = ns[target_name]
    _extract(primary_obj, name=target_name)
elif shown:
    primary_obj = shown[-1][0]
    for obj, nm, opts in shown:
        _extract(obj, name=nm or "", material=(opts or {}).get("material", ""),
                 color=(opts or {}).get("color"))
else:
    candidates = [
        (k, v) for k, v in ns.items()
        if not k.startswith("_") and not inspect.isclass(v) and not inspect.isfunction(v)
        and not inspect.ismodule(v)
    ]
    reactors = [(k, v) for k, v in candidates if _is_paramak_reactor(v)]
    assemblies = [(k, v) for k, v in candidates if _is_cq_assembly(v)]
    if reactors:
        k, v = reactors[-1]
        primary_obj = v
        _extract(v, name=k)
    elif assemblies:
        k, v = assemblies[-1]
        primary_obj = v
        _extract(v, name=k)
    else:
        named = {k: v for k, v in candidates}
        picked = False
        for key in ("reactor", "assembly", "assy", "model", "result", "shape", "part", "geom", "solid"):
            if key in named and _is_cad_candidate(named[key]):
                primary_obj = named[key]
                _extract(primary_obj, name=getattr(primary_obj, "name", "") or key)
                picked = True
                break
        if not picked:
            ancestors = set()
            for _, v in candidates:
                cur_p = getattr(v, "parent", None) if _is_cq_workplane(v) else None
                while cur_p is not None:
                    ancestors.add(id(cur_p))
                    cur_p = getattr(cur_p, "parent", None)
            for k, v in candidates:
                if id(v) in ancestors:
                    continue
                if _is_cad_candidate(v):
                    primary_obj = v
                    _extract(v, name=getattr(v, "name", "") or k)

if not entries and primary_obj is not None:
    if hasattr(primary_obj, "build") and callable(primary_obj.build):
        try:
            primary_obj.build()
            _extract(primary_obj)
        except Exception:
            pass
    if not entries and hasattr(primary_obj, "shapes"):
        try:
            _extract(primary_obj.shapes)
        except Exception:
            pass
    if not entries:
        for fn_name, fname, msg in (
            ("export_step", "model.step", "MESHX_EXPORTED_STEP"),
            ("export_stp", "model.step", "MESHX_EXPORTED_STEP"),
            ("save", "model.step", "MESHX_EXPORTED_STEP"),
            ("export_brep", "model.brep", "MESHX_EXPORTED_BREP"),
        ):
            fn = getattr(primary_obj, fn_name, None)
            if callable(fn):
                fout = out_dir / fname
                try:
                    fn(str(fout))
                    if fout.exists() and fout.stat().st_size > 0:
                        print(f"{msg}|{fout}")
                        sys.exit(0)
                except Exception:
                    pass

if not entries:
    cand_info = [
        f"{k}: {_mod(v)}.{type(v).__name__}"
        for k, v in ns.items()
        if not k.startswith("_") and not inspect.isclass(v) and not inspect.isfunction(v)
        and not inspect.ismodule(v)
    ]
    diag = ""
    if primary_obj is not None:
        methods = [a for a in ("traverse", "toCompound", "save", "export_stp", "export_step", "solids", "wrapped") if hasattr(primary_obj, a)]
        c_diag = ""
        kids = list(getattr(primary_obj, "children", []) or [])
        if kids:
            k0 = kids[0]
            o0 = getattr(k0, "obj", None)
            w0 = getattr(o0, "wrapped", None)
            c_diag = f"; kid0={type(k0).__name__}, obj={type(o0).__name__}, wrapped={type(w0).__name__}"
            if hasattr(w0, "ShapeType"):
                c_diag += f"({w0.ShapeType()}, null={w0.IsNull()})"
        diag = f" [methods={methods}{c_diag}]"
    raise RuntimeError(
        f"No CadQuery / Paramak / build123d solids found in {script_path.name} "
        f"(top-level vars: {', '.join(cand_info) or 'none'}).{diag}"
    )

from OCP.BRep import BRep_Builder
from OCP.BRepTools import BRepTools
from OCP.TopoDS import TopoDS_Compound

builder = BRep_Builder()
comp = TopoDS_Compound()
builder.MakeCompound(comp)
lines = []
for idx, (solid, nm, mat, col) in enumerate(entries, start=1):
    builder.Add(comp, solid)
    if col is not None:
        lines.append(f"VOL|{idx}|{nm}|{mat}|{col[0]:.6f}|{col[1]:.6f}|{col[2]:.6f}|1")
    else:
        lines.append(f"VOL|{idx}|{nm}|{mat}|0|0|0|0")

brep_file = out_dir / "model.brep"
step_mode = len(sys.argv) > 4 and sys.argv[4] == "--step"
if step_mode:
    from OCP.STEPControl import STEPControl_Writer, STEPControl_AsIs
    from OCP.Interface import Interface_Static
    Interface_Static.SetCVal_s("write.step.unit", "CM")
    w = STEPControl_Writer()
    w.Transfer(comp, STEPControl_AsIs)
    w.Write(str(out_dir / "model.step"))
else:
    wrote_v1 = False
    try:
        from OCP.TopTools import TopTools_FormatVersion
        if hasattr(BRepTools, "Write_s"):
            wrote_v1 = bool(BRepTools.Write_s(
                comp, str(brep_file), False, False, TopTools_FormatVersion.TopTools_FormatVersion_VERSION_1
            ))
    except Exception:
        wrote_v1 = False
    if not wrote_v1:
        if hasattr(BRepTools, "Write_s"):
            BRepTools.Write_s(comp, str(brep_file))
        else:
            BRepTools.Write(comp, str(brep_file))
(out_dir / "manifest.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
print(f"MESHX_EXTRACTED|{len(entries)}")
)PY";
}

}  // namespace meshx::api::detail
