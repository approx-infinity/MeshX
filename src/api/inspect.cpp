// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/inspect.hpp"

#include <sstream>

#include "meshx/core/json.hpp"
#include "meshx/facet/facet_import.hpp"
#include "meshx/geom/cad_import.hpp"

namespace meshx::api {

Result<InspectSummary> inspect_file(std::string_view filepath) {
  const geom::CadFormat fmt = geom::probe_cad_format(filepath);
  InspectSummary out;
  out.filepath = std::string(filepath);
  out.format = geom::cad_format_name(fmt);

  if (fmt == geom::CadFormat::Stl || fmt == geom::CadFormat::Obj ||
      fmt == geom::CadFormat::Ply || fmt == geom::CadFormat::Off ||
      fmt == geom::CadFormat::Msh || fmt == geom::CadFormat::Vtk) {
    auto res = import_faceted_file(filepath);
    if (res.is_err()) {
      return Result<InspectSummary>::err(res.error().code, res.error().message);
    }
    const FacetModel& m = res.value();
    out.faceted_input = true;
    out.working_unit = "cm";
    out.source_unit = "cm";
    out.volume_count = m.volumes.size();
    out.surface_count = m.surfaces.size();
    out.vertex_count = m.nodes.size();
    for (const Vec3& p : m.nodes) {
      out.bbox.expand(p);
    }
    for (std::uint32_t vi = 0; vi < m.volumes.size(); ++vi) {
      out.volumes.push_back(InspectVolume{
          m.volumes[vi].global_id,
          m.volumes[vi].name,
          volume_signed_volume(m, vi),
          Rgb{},
          count_volume_open_edges(m, vi),
      });
    }
    return Result<InspectSummary>::ok(std::move(out));
  }

  auto res = geom::import_cad(filepath);
  if (res.is_err()) {
    return Result<InspectSummary>::err(res.error().code, res.error().message);
  }
  const geom::Model& m = res.value();
  out.working_unit = std::string(unit_name(m.working_unit()));
  out.source_unit = std::string(unit_name(m.source_unit()));
  out.unit_scale = m.unit_scale();
  out.volume_count = m.volumes().size();
  out.surface_count = m.surfaces().size();
  out.curve_count = m.curves().size();
  out.vertex_count = m.vertices().size();
  out.bbox = m.bbox();
  for (const auto& v : m.volumes()) {
    out.volumes.push_back(
        InspectVolume{v.id.value, v.name, v.volume, v.color, 0});
  }
  return Result<InspectSummary>::ok(std::move(out));
}

std::string inspect_to_json(const InspectSummary& s) {
  std::ostringstream out;
  out << "{\n"
      << "  \"filepath\": ";
  core::write_json_str(out, s.filepath);
  out << ",\n  \"format\": ";
  core::write_json_str(out, s.format);
  out << ",\n  \"working_unit\": ";
  core::write_json_str(out, s.working_unit);
  out << ",\n  \"source_unit\": ";
  core::write_json_str(out, s.source_unit);
  out << ",\n  \"unit_scale\": ";
  core::write_json_num(out, s.unit_scale);
  out << ",\n  \"faceted_input\": " << (s.faceted_input ? "true" : "false")
      << ",\n  \"volume_count\": " << s.volume_count
      << ",\n  \"surface_count\": " << s.surface_count
      << ",\n  \"curve_count\": " << s.curve_count
      << ",\n  \"vertex_count\": " << s.vertex_count
      << ",\n  \"bbox\": ";
  core::write_json_bbox(out, s.bbox);
  out << ",\n  \"volumes\": [\n";
  for (std::size_t i = 0; i < s.volumes.size(); ++i) {
    const auto& v = s.volumes[i];
    out << "    {\"id\": " << v.id << ", \"name\": ";
    core::write_json_str(out, v.name);
    out << ", \"volume\": ";
    core::write_json_num(out, v.volume);
    out << ", \"color\": [";
    core::write_json_num(out, v.color.r);
    out << ", ";
    core::write_json_num(out, v.color.g);
    out << ", ";
    core::write_json_num(out, v.color.b);
    out << "], \"open_edges\": " << v.open_edges << "}";
    if (i + 1 < s.volumes.size()) out << ',';
    out << '\n';
  }
  out << "  ]\n}\n";
  return out.str();
}

}  // namespace meshx::api
