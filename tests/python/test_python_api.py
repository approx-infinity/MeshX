#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Phase 10 Python API end-to-end tests."""

from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))
import meshx
from meshx.cad_extract import (
    ExtractedSolid,
    apply_material_tags,
    extract_solids,
)


def test_end_to_end():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "cube.off"
        off_path.write_text(
            "OFF\n8 6 0\n"
            "0 0 0\n2 0 0\n2 2 0\n0 2 0\n"
            "0 0 2\n2 0 2\n2 2 2\n0 2 2\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n",
            encoding="utf-8",
        )
        h5m_v1 = tmp_dir / "cube_v1.h5m"
        h5m_v2 = tmp_dir / "cube_v2.h5m"
        vtk_path = tmp_dir / "cube.vtk"

        p = meshx.Project(units="cm")
        p.import_cad(off_path)
        rep = p.verify(ray_samples=500, require_materials=False)
        assert rep.watertight and rep.total_open_edges == 0
        p.export_dagmc(h5m_v1, vtk_path=vtk_path)
        assert h5m_v1.exists() and vtk_path.exists()

        # Verify standalone H5M and retag
        rep2 = meshx.verify_h5m(h5m_v1, ray_samples=500)
        assert rep2.watertight and rep2.total_volumes == 1

        meshx.retag(h5m_v1, h5m_v2, "vacuum", "steel")
        rep3 = meshx.verify_h5m(h5m_v2, ray_samples=500)
        assert rep3.passed and rep3.watertight

        # Verify Python FEM setup + Exodus export + re-import bindings
        exo_path = tmp_dir / "cube.exo"
        vtu_path = tmp_dir / "cube.vtu"
        p.set_volume_block([1], 10, "cube_block")
        p.set_volume_mesh_size(1, 0.2, 1.0)
        p.create_sideset([1], sideset_id=5, name="bc_outer", bc_type="Neumann")
        p.create_nodeset([0, 1], nodeset_id=7, name="pin_nodes")
        p.export_exodus(exo_path, vtu_path=vtu_path)
        assert exo_path.exists() and vtu_path.exists()
        p_exo = meshx.Project(units="cm").import_cad(exo_path)
        assert len(p_exo.volumes) == 1 and p_exo.volumes[0].name == "cube_block"
        print("Phase 10 + Phase F4 Python API test PASSED!")


def test_cad_extract_and_unit_scaling():
    # Verify volume rename API and invalid unit validation via C ABI
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "box.off"
        off_path.write_text(
            "OFF\n8 6 0\n"
            "0 0 0\n10 0 0\n10 10 0\n0 10 0\n"
            "0 0 10\n10 0 10\n10 10 10\n0 10 10\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n",
            encoding="utf-8",
        )
        p = meshx.Project(units="cm").import_cad(off_path)
        assert p.rename_volume(1, "blanket")
        p.assign_material([1], "Li4SiO4")
        assert p.volumes[0].name == "blanket"
        assert p.volumes[0].material == "Li4SiO4"
        try:
            p.import_brep_bytes(b"", source_unit="invalid_unit")
            raise AssertionError("Expected RuntimeError on invalid source_unit")
        except RuntimeError:
            pass

    # Verify Paramak Reactor & CadQuery Assembly extraction rules
    FakeReactor = type(
        "Reactor",
        (),
        {"__module__": "paramak.parametric_reactors.ball_reactor"},
    )
    FakeCqShape = type(
        "Solid",
        (),
        {"__module__": "cadquery.occ_impl.shapes"},
    )
    FakeAssy = type(
        "Assembly",
        (),
        {"__module__": "cadquery.assembly"},
    )

    class MockShape(FakeCqShape):
        __module__ = "cadquery.occ_impl.shapes"

        def __init__(self, tag):
            self.wrapped = tag

        def Solids(self):
            return [self]

        def solids(self):
            # Newer CadQuery Compound/Shape exposes .solids() which must NOT route to build123d
            raise AssertionError("CadQuery shape should use Solids(), not solids()")

        def moved(self, loc):
            return self

    class MockPmComp:
        def __init__(self, name, mat, col, tag):
            self.name = name
            self.material_tag = mat
            self.color = col
            self.solid = MockShape(tag)

    reactor = FakeReactor()
    reactor.shapes_and_components = [
        MockPmComp("plasma", "vacuum", (0.9, 0.2, 0.8), "S1"),
        MockPmComp("firstwall", "tungsten", (0.5, 0.5, 0.5), "S2"),
    ]
    entries, ngroups = extract_solids(reactor)
    assert ngroups == 2 and len(entries) == 2
    assert entries[0].name == "plasma" and entries[0].material == "vacuum"
    assert entries[1].name == "firstwall" and entries[1].material == "tungsten"

    # Verify dict glob overrides and list length validation
    apply_material_tags(entries, ngroups, {"first*": "eurofer", "plasma": "void"})
    assert [e.material for e in entries] == ["void", "eurofer"]
    apply_material_tags(entries, ngroups, ["dt", "be"])
    assert [e.material for e in entries] == ["dt", "be"]
    try:
        apply_material_tags(entries, ngroups, ["only_one"])
        raise AssertionError("Expected ValueError on mismatched tag count")
    except ValueError:
        pass

    # Verify CadQuery Assembly traversal with nested child locations/metadata
    class MockChild(FakeAssy):
        __module__ = "cadquery.assembly"

        def __init__(self, name, obj, mat, col):
            self.name = name
            self.obj = obj
            self.loc = 1
            self.metadata = {"material": mat}
            self.color = col
            self.children = []
            self.traverse = lambda: None

    root = FakeAssy()
    root.name = "root"
    root.obj = None
    root.loc = 1
    root.metadata = {}
    root.color = None
    root.traverse = lambda: None
    root.children = [
        MockChild("coil", MockShape("C1"), "copper", (200, 100, 50)),
        MockChild("shield", MockShape("C2"), "", (0.1, 0.2, 0.3)),
    ]
    a_entries, a_groups = extract_solids(root)
    assert a_groups == 2 and len(a_entries) == 2
    assert a_entries[0].material == "copper"
    assert abs(a_entries[0].color[0] - 200 / 255.0) < 1e-6

    # Verify paramak.Assembly subclass (e.g. returned by paramak.tokamak_from_plasma)
    PmAssy = type(
        "Assembly",
        (),
        {"__module__": "paramak.assembly"},
    )

    class MockPmAssy(PmAssy):
        __module__ = "paramak.assembly"

        def __init__(self):
            self.name = "tokamak"
            self.obj = None
            self.loc = None
            self.metadata = {}
            self.color = None
            self.traverse = lambda: None
            self.toCompound = lambda: None
            self.children = [
                MockChild("plasma", MockShape("P1"), "vacuum", (0.9, 0.2, 0.8)),
                MockChild("blanket", MockShape("P2"), "Li4SiO4", (0.2, 0.7, 0.3)),
            ]

    pm_entries, pm_groups = extract_solids(MockPmAssy())
    assert pm_groups == 2 and len(pm_entries) == 2
    assert pm_entries[0].name == "plasma" and pm_entries[0].material == "vacuum"
    assert pm_entries[1].name == "blanket" and pm_entries[1].material == "Li4SiO4"

    # Verify build123d Compound / Paramak v2+ Compound with children, labels, and to_tuple() colors
    class B123dColor:
        def __init__(self, r, g, b):
            self._rgba = (r, g, b, 1.0)

        def to_tuple(self):
            return self._rgba

    class B123dSolid:
        def __init__(self, label, tag, col):
            self.label = label
            self.wrapped = tag
            self.color = col
            self.children = ()

        def solids(self):
            return [self]

    class B123dCompound:
        __module__ = "build123d.topology.composite"

        def __init__(self, kids):
            self.label = "tokamak"
            self.children = kids
            self.wrapped = "COMP"

        def solids(self):
            return self.children

    bd = B123dCompound([
        B123dSolid("inboard_shield", "B1", B123dColor(0.2, 0.3, 0.8)),
        B123dSolid("plasma", "B2", B123dColor(0.9, 0.2, 0.7)),
    ])
    bd_entries, _ = extract_solids(bd)
    assert len(bd_entries) == 2
    assert bd_entries[0].name == "inboard_shield" and bd_entries[0].color == (0.2, 0.3, 0.8)
    assert bd_entries[1].name == "plasma" and bd_entries[1].color == (0.9, 0.2, 0.7)

    # Verify ParaStell Stellarator / InVesselBuild / MagnetSet extraction rules
    FakeStellarator = type(
        "Stellarator", (), {"__module__": "parastell.parastell"}
    )
    FakeRadialBuild = type(
        "RadialBuild", (), {"__module__": "parastell.invessel_build"}
    )
    FakeInVessel = type(
        "InVesselBuild", (), {"__module__": "parastell.invessel_build"}
    )
    FakeMagnets = type(
        "MagnetSetFromFilaments", (), {"__module__": "parastell.magnet_coils"}
    )

    rb = FakeRadialBuild()
    rb.radial_build = {
        "first_wall": {"mat_tag": "tungsten"},
        "blanket": {"mat_tag": "Li4SiO4"},
    }
    ivb = FakeInVessel()
    ivb.use_pydagmc = False
    ivb.radial_build = rb
    ivb.Components = {
        "first_wall": MockShape("FW"),
        "blanket": MockShape("BLK"),
    }
    ivb.extract_solids_and_mat_tags = lambda: (
        [ivb.Components["first_wall"], ivb.Components["blanket"]],
        ["tungsten", "Li4SiO4"],
    )
    ivb.construct_invessel_build = None

    mags = FakeMagnets()
    mags.mat_tag = ("steel", "copper")
    mags.coil_solids = [[MockShape("COIL1_CASE"), MockShape("COIL1_WIND")]]
    mags.all_coil_solids = mags.coil_solids[0]

    stell = FakeStellarator()
    stell.invessel_build = ivb
    stell.magnet_set = mags
    stell.construct_invessel_build = lambda *a, **k: None

    ps_entries, ps_groups = extract_solids(stell)
    assert ps_groups == 4 and len(ps_entries) == 4
    assert [(e.name, e.material) for e in ps_entries] == [
        ("first_wall", "tungsten"),
        ("blanket", "Li4SiO4"),
        ("coil_01_case", "steel"),
        ("coil_01_winding", "copper"),
    ]

    empty_ivb = FakeInVessel()
    empty_ivb.use_pydagmc = True
    empty_ivb.Components = {}
    empty_ivb.extract_solids_and_mat_tags = lambda: ([], [])
    try:
        extract_solids(empty_ivb)
        raise AssertionError("Expected ValueError for use_pydagmc=True InVesselBuild")
    except ValueError:
        pass

    # Verify Phase 5 ParaStell YAML loader schema & wrapper synthesis
    from meshx.parastell_loader import (
        build_stellarator_from_yaml,
        generate_parastell_yaml_wrapper_code,
        is_parastell_yaml_dict,
    )

    assert is_parastell_yaml_dict({"vmec_file": "wout.nc", "invessel_build": {}})
    assert not is_parastell_yaml_dict({"input": "a.step", "output": "b.h5m"})
    code_y = generate_parastell_yaml_wrapper_code("/tmp/sub/parastell_cfg.yaml")
    assert "parastell.Stellarator" in code_y and "_kw['use_pydagmc'] = False" in code_y

    # Verify build_stellarator_from_yaml resolves relative paths & forces use_pydagmc=False
    import sys as _sys
    import types as _types

    with tempfile.TemporaryDirectory() as ytmp:
        yp = Path(ytmp) / "model.yaml"
        yp.write_text(
            "vmec_file: eq/wout.nc\n"
            "invessel_build:\n"
            "  toroidal_angles: [0.0, 90.0]\n"
            "  poloidal_angles: [0.0, 360.0]\n"
            "  wall_s: 1.1\n"
            "  radial_build: {}\n"
            "  use_pydagmc: true\n"
            "magnet_coils:\n"
            "  coils_file: eq/coils.txt\n"
            "  width: 10.0\n"
            "  thickness: 15.0\n"
            "  toroidal_extent: 90.0\n",
            encoding="utf-8",
        )
        seen_calls = {}
        fake_ps = _types.ModuleType("parastell")

        class _MockStell:
            def __init__(self, vf):
                seen_calls["vmec"] = vf

            def construct_invessel_build(self, *a, **kw):
                seen_calls["ivb"] = kw

            def construct_magnets_from_filaments(self, coils_file, **kw):
                seen_calls["coils"] = coils_file

        fake_ps.Stellarator = _MockStell
        fake_yaml = _types.ModuleType("yaml")
        fake_yaml.safe_load = lambda txt: {
            "vmec_file": "eq/wout.nc",
            "invessel_build": {"wall_s": 1.1, "use_pydagmc": True},
            "magnet_coils": {"coils_file": "eq/coils.txt", "width": 10.0, "thickness": 15.0, "toroidal_extent": 90.0},
        }
        old_ps, old_ym = _sys.modules.get("parastell"), _sys.modules.get("yaml")
        _sys.modules["parastell"] = fake_ps
        _sys.modules["yaml"] = fake_yaml
        try:
            st_obj = build_stellarator_from_yaml(yp)
            assert isinstance(st_obj, _MockStell)
            assert seen_calls["vmec"] == str((Path(ytmp) / "eq/wout.nc").resolve())
            assert seen_calls["coils"] == str((Path(ytmp) / "eq/coils.txt").resolve())
            assert seen_calls["ivb"]["use_pydagmc"] is False
        finally:
            if old_ps is None:
                _sys.modules.pop("parastell", None)
            else:
                _sys.modules["parastell"] = old_ps
            if old_ym is None:
                _sys.modules.pop("yaml", None)
            else:
                _sys.modules["yaml"] = old_ym
    print("cad_extract & Paramak/ParaStell/CadQuery tests PASSED!")


def test_volume_rename_and_material_mapping():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "two_boxes.off"
        # Two disjoint axis-aligned cubes in one OFF mesh -> 2 volumes (ids 1, 2)
        off_path.write_text(
            "OFF\n16 12 0\n"
            "0 0 0\n1 0 0\n1 1 0\n0 1 0\n"
            "0 0 1\n1 0 1\n1 1 1\n0 1 1\n"
            "5 0 0\n6 0 0\n6 1 0\n5 1 0\n"
            "5 0 1\n6 0 1\n6 1 1\n5 1 1\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n"
            "4 8 11 10 9\n4 12 13 14 15\n4 8 9 13 12\n"
            "4 10 11 15 14\n4 8 12 15 11\n4 9 10 14 13\n",
            encoding="utf-8",
        )

        p = meshx.Project(units="cm").import_cad(off_path)
        assert len(p.volumes) == 2

        # Rename using ID mapping
        assert p.rename_volumes({1: "first_wall", 2: "blanket"}) == 2
        assert [v.name for v in p.volumes] == ["first_wall", "blanket"]

        # Rename using current volume name (single & mapping)
        assert p.rename_volume("first_wall", "fw")
        assert p.rename_volumes({"fw": "inner_wall", "blanket": "outer_blanket"}) == 2
        assert [v.name for v in p.volumes] == ["inner_wall", "outer_blanket"]

        # Assign materials using mixed ID and volume name mapping
        assert p.assign_materials({1: "tungsten", "outer_blanket": "Li4SiO4"}) == 2
        assert [v.material for v in p.volumes] == ["tungsten", "Li4SiO4"]

        # Single name/ID & ordered sequence assignment
        assert p.assign_material("inner_wall", "eurofer") == 1
        assert p.volumes[0].material == "eurofer"
        assert p.assign_materials(["copper", "steel"]) == 2
        assert [v.material for v in p.volumes] == ["copper", "steel"]

        # Delete volume by name
        assert p.delete_volumes("outer_blanket") == 1
        assert [v.name for v in p.volumes] == ["inner_wall"]
        print("Volume rename & material mapping tests PASSED!")


def test_agent_c_api_extensions():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "cube.off"
        off_path.write_text(
            "OFF\n8 6 0\n"
            "0 0 0\n2 0 0\n2 2 0\n0 2 0\n"
            "0 0 2\n2 0 2\n2 2 2\n0 2 2\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n",
            encoding="utf-8",
        )
        inspected = meshx.inspect_file(off_path)
        assert inspected["volume_count"] == 1
        assert inspected["surface_count"] >= 1
        assert inspected["bbox"]["min"] == [0.0, 0.0, 0.0]

        p = meshx.Project(units="cm").import_cad(off_path)
        cp = p.capture_checkpoint()
        assert p.assign_material_by_glob("*", "steel") == 1
        st = p.state_dict()
        assert st["volumes"][0]["material"] == "steel"
        assert len(st["surfaces"]) == inspected["surface_count"]
        assert st["has_facets"] is True

        ver = p.verify_details(ray_samples=200, overlap_samples=100, require_materials=True)
        assert ver["passed"] is True
        assert ver["watertight"] is True
        assert isinstance(ver["issues"], list)

        # OpenMC check works whether OpenMC is installed or raises a structured error
        try:
            omc = p.verify_openmc(particles=100, volume_samples=500)
            assert "openmc_available" in omc and "passed" in omc
        except RuntimeError as exc:
            assert "OpenMC" in str(exc)

        # Delete & restore via checkpoint
        assert p.delete_volumes([1]) == 1
        assert len(p.volumes) == 0
        p.restore_checkpoint(cp)
        assert len(p.volumes) == 1
        assert p.state_dict()["volumes"][0]["material"] == ""
        assert p.assign_material_by_glob("*", "steel") == 1

        # Save & reload into a fresh Project
        proj_dir = tmp_dir / "saved_proj"
        p.save(proj_dir)
        p2 = meshx.Project(units="cm").load(proj_dir)
        assert len(p2.volumes) == 1
        assert p2.state_dict()["volumes"][0]["material"] == "steel"

        # Python CAD environment discovery returns valid list of dicts
        envs = meshx.discover_python_cad_envs()
        assert isinstance(envs, list)
        print("Agent C API extensions tests PASSED!")


if __name__ == "__main__":
    test_end_to_end()
    test_cad_extract_and_unit_scaling()
    test_volume_rename_and_material_mapping()
    test_agent_c_api_extensions()
