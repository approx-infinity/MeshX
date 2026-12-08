# Integrating AI Agents with MeshX (MCP & Structured CLI)

MeshX exposes four zero-extra-dependency interfaces for AI coding agents and cloud/local models:

1. **Structured JSON CLI & Python API** (`meshx inspect --json`, `meshx.Project`)
2. **Model Context Protocol (MCP) stdio Server** (`meshx-mcp` / `python3 -m meshx.mcp_server`)
3. **Live Desktop GUI Bridge (`meshx-gui` Local Socket)** — inspect and drive a user's open `meshx-gui` 3D viewport directly from Python (`meshx.GuiClient`) or MCP (`meshx_gui_*`)
4. **In-App `Terminal` Tab (`meshx-gui`)** — built into the bottom Console dock: interactive PTY terminal launching **Shell**, **Codex**, **Gemini CLI**, or **Claude Code** directly with `MESHX_GUI_SOCKET`, `MESHX_LIB`, `PYTHONPATH`, `meshx-gui-ctl`, and live MeshX MCP control preconfigured.

---

## Quick Verification

Configure Codex, Gemini CLI, and Claude Code automatically (safe idempotent merge into `~/.codex/config.toml`, `~/.gemini/settings.json`, and `~/.claude.json`):

```bash
PYTHONPATH=python python3 -m meshx.cli_setup
```

Or click **MCP Setup -> Connect All CLIs** in the `meshx-gui` Terminal tab.

Control a running `meshx-gui` session directly from shell via `meshx-gui-ctl` (`python3 -m meshx.gui_bridge`):

```bash
meshx-gui-ctl state
meshx-gui-ctl set-script --mode python --file model.py
meshx-gui-ctl exec "heal 1e-6"
```

Test structured CLI inspection directly from the build tree:

```bash
./build/gui/meshx inspect tests/data/nested_spheres.step --json
```

Test the MCP server directly over stdio:

```bash
printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05"}}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n' \
  | PYTHONPATH=python MESHX_LIB=./build/gui/libmeshx_c.so python3 -m meshx.mcp_server
```

---

## Connecting Clients to `meshx-mcp`

If MeshX is installed (`pip install -e .`), you can use `"command": "meshx-mcp"`.
When running straight out of a build tree, point directly to `python/meshx/mcp_server.py` and set `MESHX_LIB`.

### Claude Code / Claude Desktop / Cursor / Gemini CLI (`mcpServers` JSON)

If installed via `pip install -e .` (or system package):

```json
{
  "mcpServers": {
    "meshx": {
      "command": "meshx-mcp"
    }
  }
}
```

Or running directly from a source checkout (replace `/path/to/meshx` with your clone path):

```json
{
  "mcpServers": {
    "meshx": {
      "command": "python3",
      "args": ["/path/to/meshx/python/meshx/mcp_server.py"],
      "env": {
        "MESHX_LIB": "/path/to/meshx/build/gui/libmeshx_c.so"
      }
    }
  }
}
```

### OpenAI Codex CLI (`~/.codex/config.toml`)

```toml
[mcp_servers.meshx]
command = "python3"
args = ["/path/to/meshx/python/meshx/mcp_server.py"]
env_vars = ["MESHX_GUI_SOCKET", "MESHX_LIB", "PYTHONPATH"]

[mcp_servers.meshx.env]
MESHX_LIB = "/path/to/meshx/build/gui/libmeshx_c.so"
PYTHONPATH = "/path/to/meshx/python"
```

---

## Available MCP Tools Summary

- **Session & Undo:** `meshx_inspect_file`, `meshx_capabilities`, `meshx_new_session`, `meshx_list_sessions`, `meshx_get_state`, `meshx_checkpoint`, `meshx_restore_checkpoint`, `meshx_save_project`, `meshx_load_project`
- **CAD Import & Prep:** `meshx_import_cad`, `meshx_import_python_script` (file path or inline `script_code`), `meshx_heal`, `meshx_imprint`, `meshx_delete_volumes`, `meshx_rename_volume`
- **DAGMC Workflow:** `meshx_assign_from_cad_names`, `meshx_assign_material_glob`, `meshx_assign_materials`, `meshx_set_surface_bc`, `meshx_assign_bc_by_plane`, `meshx_configure_graveyard`, `meshx_facet`, `meshx_verify`, `meshx_verify_openmc`, `meshx_export_dagmc`, `meshx_verify_h5m`
- **FEM Workflow:** `meshx_set_volume_block`, `meshx_create_sideset`, `meshx_create_nodeset`, `meshx_set_mesh_size`, `meshx_mesh_fem`, `meshx_auto_refine_fem`, `meshx_check_fem_quality`, `meshx_export_exodus`
- **Live Desktop GUI Bridge:** `meshx_gui_discover`, `meshx_gui_get_state`, `meshx_gui_execute`, `meshx_gui_select`, `meshx_gui_set_workbench`, `meshx_gui_screenshot`, `meshx_gui_get_script`, `meshx_gui_set_script`
- **Script & Recipe Files:** `meshx_read_script_file`, `meshx_write_script_file` (`.py`, `.mx`, `.txt`, `.jou`, `.yaml`, `.yml`, `.json`), `meshx_inspect_python_api`, `meshx_validate_python_script`, `meshx_build_paramak_tokamak_script`
- **Resources & Prompts:** `meshx://guide`, `meshx://sessions`, `prepare_dagmc_model`, `prepare_fem_model`
