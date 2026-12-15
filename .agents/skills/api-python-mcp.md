# Skill: C API, Python SDK & MCP Server

**Scope:** `include/meshx/api/`, `src/api/`, `python/meshx/`, `src/cli/`

## Architecture Boundary
- `meshx::api::Project` and `ProjectSnapshot` are the sole public C++ facade (`ADR-7`).
- Never let OpenCASCADE (`TopoDS_*`, `BRep*`, `Handle(...)`) or NetCDF types cross `include/meshx/api/` into `cli`, `gui`, or `python`.
- Internal `api` helpers belong in `include/meshx/api/` (never `src/api/*.hpp`).

## Extending C ABI & Python Bindings
Keep these three layers synchronized whenever adding or changing API operations:
1. **C ABI header:** `include/meshx/api/c_api.h` using plain C structs/handles (`mx_project_t`) and `mx_status_t`.
2. **C ABI implementation:** `src/api/c_api.cpp` or `src/api/c_api_agent.cpp`, converting C++ `Result<T>` errors into `mx_status_t` + `mx_last_error`.
3. **Python ctypes wrapper:** `python/meshx/project.py` (`argtypes`, `restype`, UTF-8 bytes handling).
4. **MCP / Agent exposure (when useful):** register tool spec and dispatcher in `python/meshx/mcp_tools.py`.

## Mandatory Build/Test Gotcha (`EXP-008`)
- Python tests (`python_api_tests`, `mcp_server_tests`) dynamically load `libmeshx_c.so` via `MESHX_LIB`. Always rebuild `meshx_c` (and `meshx` CLI for `mcp_server_tests`) before running Python/MCP tests.
