# SPDX-License-Identifier: BSD-3-Clause
add_executable(test_core unit/test_core.cpp)
target_link_libraries(test_core PRIVATE meshx::core meshx_warnings)

add_executable(test_geom unit/test_geom.cpp)
target_link_libraries(test_geom
  PRIVATE meshx::geom TKPrim TKBO TKBool TKTopAlgo TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_import_heal unit/test_import_heal.cpp)
target_link_libraries(test_import_heal
  PRIVATE meshx::facet TKPrim ${MESHX_OCCT_DE_LIBS} TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_imprint unit/test_imprint.cpp)
target_link_libraries(test_imprint
  PRIVATE meshx::geom TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_materials_tags unit/test_materials_tags.cpp)
target_link_libraries(test_materials_tags
  PRIVATE meshx::dagmc TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_faceting unit/test_faceting.cpp)
target_link_libraries(test_faceting
  PRIVATE meshx::facet meshx::fem TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_h5m_io unit/test_h5m_io.cpp)
target_link_libraries(test_h5m_io
  PRIVATE meshx::dagmc HDF5::HDF5 TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_exodus_io unit/test_exodus_io.cpp)
target_link_libraries(test_exodus_io
  PRIVATE meshx::verify meshx::fem TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_fem_refine unit/test_fem_refine.cpp)
target_link_libraries(test_fem_refine
  PRIVATE meshx::api meshx::verify meshx::fem TKPrim TKBO TKBool TKTopAlgo TKBRep TKMath TKernel meshx_warnings
)
target_include_directories(test_fem_refine SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})

add_executable(test_verify unit/test_verify.cpp)
target_link_libraries(test_verify
  PRIVATE meshx::verify TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_api_pipeline unit/test_api_pipeline.cpp)
target_link_libraries(test_api_pipeline
  PRIVATE meshx::api meshx_c TKPrim ${MESHX_OCCT_DE_LIBS} TKBRep TKMath TKernel meshx_warnings
)
target_include_directories(test_api_pipeline SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})

add_executable(test_golden_corpus unit/test_golden_corpus.cpp)
target_link_libraries(test_golden_corpus
  PRIVATE meshx::verify TKPrim TKBRep TKMath TKernel meshx_warnings
)

add_executable(test_phase1_spike unit/test_phase1_spike.cpp)
target_link_libraries(test_phase1_spike
  PRIVATE meshx::facet meshx::dagmc TKPrim TKBO TKBool TKTopAlgo TKBRep TKMath TKernel meshx_warnings
)

if(Catch2_FOUND)
  target_link_libraries(test_core PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_core PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_geom PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_geom PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_import_heal PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_import_heal PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_imprint PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_imprint PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_materials_tags PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_materials_tags PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_faceting PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_faceting PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_h5m_io PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_h5m_io PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_exodus_io PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_exodus_io PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_fem_refine PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_fem_refine PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_verify PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_verify PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_api_pipeline PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_api_pipeline PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_golden_corpus PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_golden_corpus PRIVATE MESHX_USE_CATCH2=1)
  target_link_libraries(test_phase1_spike PRIVATE Catch2::Catch2WithMain)
  target_compile_definitions(test_phase1_spike PRIVATE MESHX_USE_CATCH2=1)
endif()

add_test(NAME core_tests COMMAND test_core)
add_test(NAME geom_tests COMMAND test_geom)
add_test(NAME import_heal_tests COMMAND test_import_heal)
add_test(NAME imprint_tests COMMAND test_imprint)
add_test(NAME materials_tags_tests COMMAND test_materials_tags)
add_test(NAME faceting_tests COMMAND test_faceting)
add_test(NAME h5m_io_tests COMMAND test_h5m_io)
add_test(NAME exodus_io_tests COMMAND test_exodus_io)
add_test(NAME fem_refine_tests COMMAND test_fem_refine)
add_test(NAME verify_tests COMMAND test_verify)
add_test(NAME api_pipeline_tests COMMAND test_api_pipeline)
add_test(NAME golden_corpus_tests COMMAND test_golden_corpus)
add_test(NAME phase1_spike_tests COMMAND test_phase1_spike)

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME python_api_tests
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/python/test_python_api.py
  )
  set(_py_test_env "MESHX_LIB=$<TARGET_FILE:meshx_c>")
  if(CMAKE_CXX_FLAGS MATCHES "fsanitize=address")
    execute_process(
      COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libasan.so
      OUTPUT_VARIABLE _meshx_libasan
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(EXISTS "${_meshx_libasan}")
      list(APPEND _py_test_env "LD_PRELOAD=${_meshx_libasan}")
      # Python's own allocator retains objects at exit; disable LSan in the Python host process.
      list(APPEND _py_test_env "ASAN_OPTIONS=detect_leaks=0")
    endif()
  elseif(CMAKE_CXX_FLAGS MATCHES "fsanitize=thread")
    execute_process(
      COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=libtsan.so
      OUTPUT_VARIABLE _meshx_libtsan
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(EXISTS "${_meshx_libtsan}")
      list(APPEND _py_test_env "LD_PRELOAD=${_meshx_libtsan}")
    endif()
  endif()
  set_tests_properties(python_api_tests PROPERTIES
    ENVIRONMENT "${_py_test_env}"
  )

  add_test(NAME mcp_server_tests
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/python/test_mcp_server.py
  )
  set_tests_properties(mcp_server_tests PROPERTIES
    ENVIRONMENT "${_py_test_env};MESHX_CLI=$<TARGET_FILE:meshx>"
  )

  add_test(NAME repo_hygiene_tests
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check_repo_hygiene.py
  )
endif()

if(MESHX_WITH_GUI)
  add_executable(test_gui_widgets gui/test_gui_widgets.cpp)
  target_link_libraries(test_gui_widgets PRIVATE meshx_gui_lib meshx_warnings)
  add_test(NAME gui_widget_tests COMMAND test_gui_widgets)
  set_tests_properties(gui_widget_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_executable(test_fem_gui gui/test_fem_gui.cpp)
  target_link_libraries(test_fem_gui PRIVATE meshx_gui_lib TKPrim TKBRep TKMath TKernel meshx_warnings)
  target_include_directories(test_fem_gui SYSTEM PRIVATE ${OpenCASCADE_INCLUDE_DIR})
  add_test(NAME fem_gui_tests COMMAND test_fem_gui)
  set_tests_properties(fem_gui_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_executable(test_agent_bridge gui/test_agent_bridge.cpp)
  target_link_libraries(test_agent_bridge PRIVATE meshx_gui_lib meshx_warnings)
  add_test(NAME agent_bridge_tests COMMAND test_agent_bridge)
  set_tests_properties(agent_bridge_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_executable(test_pipeline_layout gui/test_pipeline_layout.cpp)
  target_link_libraries(test_pipeline_layout PRIVATE meshx_gui_lib meshx_warnings)
  add_test(NAME pipeline_layout_tests COMMAND test_pipeline_layout)
  set_tests_properties(pipeline_layout_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )
endif()
