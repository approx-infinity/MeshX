# SPDX-License-Identifier: BSD-3-Clause
cmake_minimum_required(VERSION 3.22)
project(meshx VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MESHX_WITH_GUI    "Build Qt6 desktop GUI"            OFF)
option(MESHX_WITH_PYTHON "Build Python bindings (nanobind)" OFF)
option(MESHX_WITH_MOAB   "Enable optional MOAB H5M backend" OFF)
option(MESHX_WITH_EXODUS "Enable system NetCDF Exodus II I/O when available" ON)
option(MESHX_BUILD_TESTS "Build unit and integration tests" ON)

# Required core external dependencies (verified via CONFIG/Find modules)
find_package(OpenCASCADE CONFIG REQUIRED)
find_package(HDF5 REQUIRED COMPONENTS C)
find_package(nlohmann_json QUIET)
if(MESHX_WITH_EXODUS)
  find_path(NETCDF_INCLUDE_DIR NAMES netcdf.h)
  find_library(NETCDF_LIBRARY NAMES netcdf)
endif()

# Workaround for Debian/Ubuntu OCCT packages that list optional dev libs
# (libtbb.so, fontconfig) in INTERFACE_LINK_LIBRARIES when only runtime libs exist.
foreach(_occt_tgt IN LISTS OpenCASCADE_LIBRARIES)
  if(TARGET ${_occt_tgt})
    get_target_property(_libs ${_occt_tgt} INTERFACE_LINK_LIBRARIES)
    if(_libs)
      set(_cleaned_libs "")
      foreach(_lib IN LISTS _libs)
        if(_lib MATCHES "libtbb.*\\.so$" AND NOT EXISTS "${_lib}")
          continue()
        endif()
        if(_lib STREQUAL "fontconfig" OR _lib STREQUAL "freetype" OR _lib STREQUAL "X11")
          continue()
        endif()
        list(APPEND _cleaned_libs "${_lib}")
      endforeach()
      set_target_properties(${_occt_tgt} PROPERTIES INTERFACE_LINK_LIBRARIES "${_cleaned_libs}")
    endif()
  endif()
endforeach()

# Compiler warning flags (kept simple and portable)
add_library(meshx_warnings INTERFACE)
if(MSVC)
  target_compile_options(meshx_warnings INTERFACE /W4)
else()
  target_compile_options(meshx_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Core library (no OCCT / HDF5 dependency)
add_library(meshx_core STATIC
  src/core/logger.cpp
  src/core/bvh.cpp
)
add_library(meshx::core ALIAS meshx_core)
target_include_directories(meshx_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)
target_link_libraries(meshx_core PRIVATE meshx_warnings)

set(MESHX_OCCT_DE_LIBS "")
foreach(_de_tgt IN ITEMS
    TKXSBase TKDESTEP TKDEIGES
    TKSTEPBase TKSTEPAttr TKSTEP209 TKSTEP TKXDESTEP TKIGES TKXDEIGES)
  if(TARGET ${_de_tgt})
    list(APPEND MESHX_OCCT_DE_LIBS ${_de_tgt})
  endif()
endforeach()

# OCCT-first geometry model, import, healing, imprint, queries, and persistence
add_library(meshx_geom STATIC
  src/geom/model.cpp
  src/geom/queries.cpp
  src/geom/persistence.cpp
  src/geom/cad_import.cpp
  src/geom/healer.cpp
  src/geom/imprint.cpp
  src/geom/imprint_queries.cpp
  src/geom/shape_bvh.cpp
)
add_library(meshx::geom ALIAS meshx_geom)
target_include_directories(meshx_geom SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(meshx_geom
  PUBLIC meshx::core
  PRIVATE
    TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKGeomAlgo TKTopAlgo TKBO TKBool TKShHealing TKMesh
    TKCDF TKLCAF TKCAF TKXCAF ${MESHX_OCCT_DE_LIBS}
    meshx_warnings
)

# Shared-edge watertight OCCT faceting + Gmsh backend + faceted file import
add_library(meshx_facet STATIC
  src/facet/faceted_model.cpp
  src/facet/shared_edge_facet.cpp
  src/facet/gmsh_facet.cpp
  src/facet/gmsh_sizing.cpp
  src/facet/gmsh_msh_io.cpp
  src/facet/facet_import.cpp
  src/facet/faceting.cpp
)
add_library(meshx::facet ALIAS meshx_facet)
target_include_directories(meshx_facet SYSTEM PUBLIC ${OpenCASCADE_INCLUDE_DIR})
target_link_libraries(meshx_facet
  PUBLIC meshx::geom
  PRIVATE TKernel TKMath TKBRep TKG2d TKG3d TKGeomBase TKTopAlgo TKMesh meshx_warnings
)

# DAGMC data model, materials/BCs/graveyard, H5M + companion I/O
add_library(meshx_dagmc STATIC
  src/dagmc/dagmc_model.cpp
  src/dagmc/materials.cpp
  src/dagmc/h5m_writer.cpp
  src/dagmc/h5m_reader.cpp
  src/dagmc/companion_io.cpp
  src/dagmc/companion_vtu.cpp
)
add_library(meshx::dagmc ALIAS meshx_dagmc)
target_link_libraries(meshx_dagmc
  PUBLIC meshx::facet
  PRIVATE TKernel TKMath TKBRep TKG3d TKGeomBase HDF5::HDF5 meshx_warnings
)

# FEM 3D tet optimization, conformal auto-refinement, and Exodus II I/O
add_library(meshx_fem STATIC
  src/fem/tet_optimize.cpp
  src/fem/tet_cavity_repair.cpp
  src/fem/fem_adaptive_repair.cpp
  src/fem/fem_refine.cpp
  src/fem/exodus_cdf.cpp
  src/fem/exodus_netcdf.cpp
  src/fem/exodus_io.cpp
  src/fem/exodus_reader.cpp
)
add_library(meshx::fem ALIAS meshx_fem)
target_link_libraries(meshx_fem
  PUBLIC meshx::dagmc
  PRIVATE TKernel TKMath TKBRep TKG3d TKGeomBase TKGeomAlgo meshx_warnings
)
if(MESHX_WITH_EXODUS AND NETCDF_INCLUDE_DIR AND NETCDF_LIBRARY)
  target_include_directories(meshx_fem SYSTEM PRIVATE ${NETCDF_INCLUDE_DIR})
  target_link_libraries(meshx_fem PRIVATE ${NETCDF_LIBRARY})
  target_compile_definitions(meshx_fem PUBLIC MESHX_HAS_NETCDF=1)
endif()

# Verification & reporting (watertight, orientation, ray-parity, overlaps, OpenMC)
add_library(meshx_verify STATIC
  src/verify/verify.cpp
  src/verify/fem_verify.cpp
  src/verify/fem_verify_report.cpp
  src/verify/openmc_verify.cpp
)
add_library(meshx::verify ALIAS meshx_verify)
target_link_libraries(meshx_verify
  PUBLIC meshx::dagmc
  PRIVATE meshx_warnings
)

# Facade API (OCCT handles never cross this boundary)
add_library(meshx_api STATIC
  src/api/inspect.cpp
  src/api/project.cpp
  src/api/project_curves.cpp
  src/api/project_edit.cpp
  src/api/project_fem.cpp
  src/api/project_fem_refine.cpp
  src/api/python_cad.cpp
  src/api/python_cad_script.cpp
  src/api/recipe.cpp
)
add_library(meshx::api ALIAS meshx_api)
set_target_properties(meshx_api PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_target_properties(meshx_core meshx_geom meshx_facet meshx_dagmc meshx_fem meshx_verify
  PROPERTIES POSITION_INDEPENDENT_CODE ON
)
target_link_libraries(meshx_api
  PUBLIC meshx::core
  PRIVATE meshx::verify meshx::fem meshx_warnings
)

# ABI-stable C shared library for Python (and any FFI)
add_library(meshx_c SHARED
  src/api/c_api.cpp
  src/api/c_api_agent.cpp
)
target_link_libraries(meshx_c PRIVATE meshx::api meshx_warnings)

# CLI executable (calls only meshx::api)
add_executable(meshx src/cli/main.cpp)
target_link_libraries(meshx PRIVATE meshx::api meshx_warnings)

# Toolkit-independent 3D camera / render helpers (depends only on core)
add_library(meshx_render STATIC
  src/render/camera.cpp
)
add_library(meshx::render ALIAS meshx_render)
target_link_libraries(meshx_render
  PUBLIC meshx::core
  PRIVATE meshx_warnings
)

if(MESHX_WITH_MOAB)
  find_package(MOAB REQUIRED)
endif()

if(MESHX_WITH_GUI)
  find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets Network)
  set(CMAKE_AUTOMOC ON)
  set(CMAKE_AUTORCC ON)
  add_library(meshx_gui_lib STATIC
    resources/gui.qrc
    include/meshx/gui/agent_bridge.hpp
    include/meshx/gui/app_state.hpp
    include/meshx/gui/design_tokens.hpp
    include/meshx/gui/icons.hpp
    include/meshx/gui/theme.hpp
    include/meshx/gui/ui_components.hpp
    include/meshx/gui/pipeline_state.hpp
    include/meshx/gui/pipeline_worker.hpp
    include/meshx/gui/project_snapshot.hpp
    include/meshx/gui/project_tree_model.hpp
    include/meshx/gui/collapsible_card.hpp
    include/meshx/gui/diagnostics_panel.hpp
    include/meshx/gui/fem_explorer_panel.hpp
    include/meshx/gui/fem_local_region_widget.hpp
    include/meshx/gui/fem_pipeline_panel.hpp
    include/meshx/gui/materials_panel.hpp
    include/meshx/gui/properties_panel.hpp
    include/meshx/gui/command_dock.hpp
    include/meshx/gui/command_exec.hpp
    include/meshx/gui/viewport_hud.hpp
    include/meshx/gui/viewport_overlay.hpp
    include/meshx/gui/viewport_scene.hpp
    include/meshx/gui/viewport_widget.hpp
    include/meshx/gui/terminal_panel.hpp
    include/meshx/gui/vscode_bridge.hpp
    include/meshx/gui/main_window.hpp
    src/gui/design_tokens.cpp
    src/gui/icons.cpp
    src/gui/icons_cad.cpp
    src/gui/theme.cpp
    src/gui/ui_components.cpp
    src/gui/project_tree_model.cpp
    src/gui/diagnostics_panel.cpp
    src/gui/materials_panel.cpp
    src/gui/properties_panel.cpp
    src/gui/properties_panel_edge.cpp
    src/gui/command_dock.cpp
    src/gui/command_exec.cpp
    src/gui/command_exec_fem.cpp
    src/gui/viewport_hud.cpp
    src/gui/viewport_overlay.cpp
    src/gui/viewport_viewcube.cpp
    src/gui/viewport_scene.cpp
    src/gui/viewport_scene_fem.cpp
    src/gui/viewport_edge.cpp
    src/gui/viewport_region.cpp
    src/gui/viewport_region_gl.cpp
    src/gui/viewport_input.cpp
    src/gui/viewport_widget.cpp
    src/gui/fem_explorer_panel.cpp
    src/gui/fem_local_region_widget.cpp
    src/gui/fem_pipeline_panel.cpp
    src/gui/fem_pipeline_panel_local.cpp
    src/gui/main_window_menus.cpp
    src/gui/main_window_docks.cpp
    src/gui/main_window_edit.cpp
    src/gui/main_window_export.cpp
    src/gui/main_window_workbench.cpp
    src/gui/main_window_regions.cpp
    src/gui/python_cad_ui.cpp
    src/gui/agent_bridge.cpp
    src/gui/terminal_canvas.cpp
    src/gui/terminal_input.cpp
    src/gui/terminal_panel.cpp
    src/gui/vscode_bridge.cpp
    src/gui/vt_screen.cpp
    src/gui/main_window.cpp
  )
  target_link_libraries(meshx_gui_lib
    PUBLIC meshx::api meshx::render Qt6::Widgets Qt6::OpenGLWidgets Qt6::Network
    PRIVATE meshx_warnings
  )
  add_executable(meshx-gui src/gui/main.cpp)
  target_link_libraries(meshx-gui PRIVATE meshx_gui_lib meshx_warnings)
endif()

if(MESHX_WITH_PYTHON)
  find_package(Python REQUIRED COMPONENTS Interpreter Development.Module)
  find_package(nanobind CONFIG REQUIRED)
endif()

if(MESHX_BUILD_TESTS)
  enable_testing()
  find_package(Catch2 3 QUIET)
  add_subdirectory(tests)
endif()

if(NOT SKBUILD)
  # Benchmark binary (Phase 12.4)
  add_executable(bench_pipeline benchmarks/bench_pipeline.cpp)
  target_link_libraries(bench_pipeline
    PRIVATE meshx::verify TKPrim TKBRep TKMath TKernel meshx_warnings
  )
endif()

# Install rules & native Ubuntu .deb packaging via CPack (ADR-4)
if(SKBUILD)
  install(TARGETS meshx_c
    LIBRARY DESTINATION meshx
  )
  install(TARGETS meshx
    RUNTIME DESTINATION ${SKBUILD_SCRIPTS_DIR}
  )
else()
  include(GNUInstallDirs)
  install(TARGETS meshx meshx_c
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  )
  if(MESHX_WITH_GUI)
    install(TARGETS meshx-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/deb/meshx.desktop
      DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
    )
    install(FILES resources/icons/meshx.svg
      DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps
    )
  endif()
  install(DIRECTORY python/meshx
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/python3/dist-packages
  )

  set(CPACK_PACKAGE_NAME "meshx")
  set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
  set(CPACK_PACKAGE_CONTACT "approx-infinity")
  set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Convert CAD geometry into watertight DAGMC .h5m and FEM Exodus II .exo meshes")
  set(CPACK_GENERATOR "DEB")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "gmsh")
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  include(CPack)
endif()
