// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <cmath>

#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"

using namespace meshx;
using namespace meshx::geom;

namespace {
Model make_two_solid_model(const TopoDS_Shape& a, const TopoDS_Shape& b) {
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  builder.Add(comp, a);
  builder.Add(comp, b);
  Model m;
  (void)m.set_shape(comp);
  m.volumes_mut()[0].name = "vol_A";
  m.volumes_mut()[0].material = "steel";
  m.volumes_mut()[1].name = "vol_B";
  m.volumes_mut()[1].material = "water";
  return m;
}
}  // namespace

MESHX_TEST("Phase 4.1 & 4.2: Two touching cubes merge 1 shared face and keep IDs") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 2.0, 2.0, 2.0).Shape();
  Model m = make_two_solid_model(a, b);
  const VolumeId id_a = m.volumes()[0].id;
  const VolumeId id_b = m.volumes()[1].id;

  auto res = imprint_and_merge(m);
  MESHX_REQUIRE(res.is_ok());
  const ImprintReport& rep = res.value();
  MESHX_CHECK(rep.volumes_out == 2);
  MESHX_CHECK(rep.shared_surfaces == 1);
  MESHX_CHECK(m.surfaces().size() == 11);  // 6 + 6 - 1 shared face
  MESHX_CHECK(rep.overlaps.empty());
  MESHX_CHECK(rep.near_miss_gaps.empty());

  MESHX_REQUIRE(m.find_volume(id_a) != nullptr);
  MESHX_REQUIRE(m.find_volume(id_b) != nullptr);
  MESHX_CHECK(m.find_volume(id_a)->material == "steel");
  MESHX_CHECK(m.find_volume(id_b)->material == "water");
}

MESHX_TEST("Phase 4.7: Concentric cylinder-in-cube merges curved interface") {
  TopoDS_Shape cube = BRepPrimAPI_MakeBox(gp_Pnt(-5, -5, -5), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape cyl =
      BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -5), gp_Dir(0, 0, 1)), 2.0, 10.0)
          .Shape();
  // Cylinder has higher priority (index 0), so it cuts a hole through the cube.
  Model m = make_two_solid_model(cyl, cube);

  ImprintOptions opts;
  opts.overlaps = OverlapPolicy::Priority;
  auto res = imprint_and_merge(m, opts);
  MESHX_REQUIRE(res.is_ok());
  MESHX_CHECK(res.value().volumes_out == 2);
  MESHX_CHECK(res.value().shared_surfaces >= 1);
}

MESHX_TEST("Phase 4.3: 20% overlap policies (Error, Priority, Split)") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10.0, 10.0, 10.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(8, 0, 0), 10.0, 10.0, 10.0).Shape();

  // 1. Default Error policy rejects the overlap
  {
    Model m = make_two_solid_model(a, b);
    auto ovs = detect_overlaps(m);
    MESHX_REQUIRE(ovs.size() == 1);
    MESHX_APPROX(ovs[0].overlap_volume, 200.0, 1e-4);

    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Error;
    MESHX_CHECK(imprint_and_merge(m, opts).is_err());
  }

  // 2. Priority policy: vol_A keeps 1000, vol_B cut to 800, 1 shared face
  {
    Model m = make_two_solid_model(a, b);
    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Priority;
    auto res = imprint_and_merge(m, opts);
    MESHX_REQUIRE(res.is_ok());
    MESHX_REQUIRE(m.volumes().size() == 2);
    MESHX_CHECK(res.value().shared_surfaces == 1);
    MESHX_APPROX(m.volumes()[0].volume + m.volumes()[1].volume, 1800.0, 1e-4);
  }

  // 3. Split policy: 3 non-overlapping volumes (800, 200, 800)
  {
    Model m = make_two_solid_model(a, b);
    ImprintOptions opts;
    opts.overlaps = OverlapPolicy::Split;
    auto res = imprint_and_merge(m, opts);
    MESHX_REQUIRE(res.is_ok());
    MESHX_CHECK(m.volumes().size() == 3);
    MESHX_CHECK(res.value().shared_surfaces == 2);
  }
}

MESHX_TEST("Phase 4.4 & 4.5: 1e-5 gap is reported as a near-miss interface") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(2.0 + 1e-5, 0, 0), 2.0, 2.0, 2.0).Shape();
  Model m = make_two_solid_model(a, b);

  ImprintOptions opts;
  opts.fuzzy = 1e-7;
  opts.gap_tol = 1e-4;
  auto res = imprint_and_merge(m, opts);
  MESHX_REQUIRE(res.is_ok());
  MESHX_CHECK(res.value().shared_surfaces == 0);
  MESHX_REQUIRE(!res.value().near_miss_gaps.empty());
  MESHX_APPROX(res.value().near_miss_gaps.front().distance, 1e-5, 1e-7);
}

MESHX_TEST("Phase F1.4: SplitContact mode preserves touching surfaces and reports contact pairs") {
  TopoDS_Shape a = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2.0, 2.0, 2.0).Shape();
  TopoDS_Shape b = BRepPrimAPI_MakeBox(gp_Pnt(2.0, 0, 0), 2.0, 2.0, 2.0).Shape();
  Model m = make_two_solid_model(a, b);

  ImprintOptions opts;
  opts.interfaces = InterfaceMode::SplitContact;
  auto res = imprint_and_merge(m, opts);
  MESHX_REQUIRE(res.is_ok());
  MESHX_CHECK(res.value().shared_surfaces == 0);
  MESHX_CHECK(m.surfaces().size() == 12);
  MESHX_REQUIRE(res.value().contact_pairs.size() == 1);
  MESHX_CHECK(res.value().contact_pairs[0].vol_a != res.value().contact_pairs[0].vol_b);
}
