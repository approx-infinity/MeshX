MCP Server & AI Agent Integration
==================================

MeshX provides built-in Model Context Protocol (``meshx-mcp``) support, a live
desktop UNIX-socket bridge (``AgentBridge`` / ``meshx-gui-ctl``), and an
embedded PTY **Terminal** tab inside ``meshx-gui`` so external AI coding
agents—including **OpenAI Codex CLI**, **Gemini CLI**, and **Claude Code**—can
inspect models, validate Paramak/CadQuery scripts, edit the **Script** panel,
and drive DAGMC/FEM workflows live.

.. contents:: On this page
   :local:
   :depth: 2

Overview
--------

Four pure-stdlib interfaces work out of the box without extra Python runtime
dependencies:

1. **MCP stdio Server**: ``meshx-mcp`` (or ``python3 -m meshx.mcp_server``),
   exposing CAD, DAGMC, FEM, Python introspection/validation, and live GUI
   tools over JSON-RPC 2.0 (protocol versions ``2024-11-05`` and ``2025-03-26``).
2. **Live Desktop GUI Bridge**: ``AgentBridge`` inside ``meshx-gui`` listens on
   a user-private UNIX domain socket (registered under
   ``/tmp/meshx-gui-<uid>/sessions.json`` unless ``MESHX_GUI_SOCKET=off``).
3. **Desktop Terminal Tab**: Built into the bottom dock of ``meshx-gui`` beside
   Console/Script, hosting a VT100/xterm-256color PTY shell preconfigured with
   ``MESHX_GUI_SOCKET``, ``MESHX_LIB``, ``PYTHONPATH``, and ``meshx-gui-ctl``.
4. **Python GUI Client & CLI**: ``meshx.GuiClient``, ``discover_gui_sessions``,
   and the ``meshx-gui-ctl`` CLI (``python3 -m meshx.gui_bridge``).

Embedded Desktop Terminal & One-Click CLI Launchers
---------------------------------------------------

Inside ``meshx-gui``, open the bottom **Terminal** tab (toggle dock with
``F12``):

- **Launcher Pills**: Switch cleanly between ``Shell``, ``Codex``,
  ``Gemini CLI``, and ``Claude Code``. Interactive bash loads your ``~/.bashrc``
  first and then keeps MeshX's session helper wrappers at the front of ``PATH``,
  so typing ``codex`` or ``claude`` manually inside ``Shell`` also receives live
  MCP wiring.
- **MCP: Live Indicator & Setup**: Confirms active ``MESHX_GUI_SOCKET``
  connectivity and opens the **MCP Setup** dialog with **Connect All CLIs**
  and one-click JSON/TOML copy buttons.
- **Non-Disruptive GUI Updates**: ``meshx_gui_set_script`` and
  ``meshx-gui-ctl set-script`` default ``show_tab`` to ``false`` so background
  agent edits populate the **Script** editor without pulling focus away from
  your active **Terminal** session (pass ``show_tab=true`` or ``--show-tab`` to
  switch tabs explicitly).
- **Scrolling & Shortcuts**: Supports a synchronized vertical scrollbar, smooth
  mouse-wheel and touchpad scrolling, ``Shift+PageUp`` / ``Shift+PageDown`` /
  ``Shift+Home`` / ``Shift+End`` in shell scrollback, and xterm/SGR mouse-wheel
  forwarding inside full-screen alternate-screen TUIs (such as Codex and Claude
  Code). Single-letter viewport shortcuts (``F``, ``W``, ``X``, ``T``) and
  ``Tab`` / ``Esc`` route directly to the terminal when focused.

Connecting External Clients to ``meshx-mcp``
--------------------------------------------

Auto-Configure All Clients
^^^^^^^^^^^^^^^^^^^^^^^^^^

Run the idempotent setup utility (or click **MCP Setup -> Connect All CLIs** in
``meshx-gui``) to register ``meshx`` without overwriting existing settings or
other MCP servers:

.. code-block:: bash

   PYTHONPATH=python python3 -m meshx.cli_setup

This updates ``~/.codex/config.toml``, ``~/.gemini/settings.json``, and
``~/.claude.json``.

Claude Code, Gemini CLI & Cursor (``mcpServers`` JSON)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

If installed via ``pip install -e .`` or system package:

.. code-block:: json

   {
     "mcpServers": {
       "meshx": {
         "command": "meshx-mcp"
       }
     }
   }

Or running directly from a source build checkout:

.. code-block:: json

   {
     "mcpServers": {
       "meshx": {
         "command": "python3",
         "args": ["/path/to/meshx/python/meshx/mcp_server.py"],
         "env": {
           "MESHX_LIB": "/path/to/meshx/build/gui/libmeshx_c.so",
           "PYTHONPATH": "/path/to/meshx/python"
         }
       }
     }
   }

OpenAI Codex CLI (``~/.codex/config.toml``)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Include ``env_vars`` so Codex forwards live session environment variables to
the spawned MCP server process:

.. code-block:: toml

   [mcp_servers.meshx]
   command = "python3"
   args = ["/path/to/meshx/python/meshx/mcp_server.py"]
   env_vars = ["MESHX_GUI_SOCKET", "MESHX_LIB", "PYTHONPATH"]

   [mcp_servers.meshx.env]
   MESHX_LIB = "/path/to/meshx/build/gui/libmeshx_c.so"
   PYTHONPATH = "/path/to/meshx/python"

VS Code (``.vscode/mcp.json``)
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

In ``meshx-gui``, select **VS Code** from the top workbench dropdown (or
**Tools -> Open Workspace in VS Code**) to:

- Sync ``<cwd>/.vscode/mcp.json`` (for VS Code Copilot MCP) and update
  ``~/.codex/config.toml``, ``~/.gemini/settings.json``, and ``~/.claude.json``
  so the **OpenAI Codex VS Code extension**, **Codex CLI**, **Claude Code**,
  and **Gemini CLI** inside VS Code connect immediately.
- Launch VS Code directly in your current working directory with
  ``MESHX_GUI_SOCKET``, ``MESHX_LIB``, ``PYTHONPATH``, and ``meshx-gui-ctl``
  on ``PATH``.

You can also sync any workspace from the CLI:

.. code-block:: bash

   PYTHONPATH=python python3 -m meshx.cli_setup --workspace /path/to/project

The workspace file uses VS Code's ``servers`` schema (preserving any other
servers already defined in ``.vscode/mcp.json``):

.. code-block:: json

   {
     "servers": {
       "meshx": {
         "type": "stdio",
         "command": "python3",
         "args": ["/path/to/meshx/python/meshx/mcp_server.py"],
         "env": {
           "PYTHONPATH": "/path/to/meshx/python",
           "MESHX_LIB": "/path/to/meshx/build/gui/libmeshx_c.so",
           "MESHX_GUI_SOCKET": "/tmp/meshx-gui-<uid>/meshx-gui-<pid>.sock"
         }
       }
     }
   }

Quick Stdio Smoke Check
^^^^^^^^^^^^^^^^^^^^^^^

.. code-block:: bash

   printf '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05"}}\n{"jsonrpc":"2.0","id":2,"method":"tools/list"}\n' \
     | PYTHONPATH=python MESHX_LIB=./build/gui/libmeshx_c.so python3 -m meshx.mcp_server

Live GUI Bridge CLI (``meshx-gui-ctl``)
---------------------------------------

In addition to MCP tools, agents or shell scripts can inspect and control a
running ``meshx-gui`` window via ``meshx-gui-ctl`` (available automatically
inside the GUI Terminal tab, or invoked via ``python3 -m meshx.gui_bridge``):

.. code-block:: bash

   meshx-gui-ctl discover
   meshx-gui-ctl state
   meshx-gui-ctl get-script
   meshx-gui-ctl set-script --mode python --file model.py
   meshx-gui-ctl set-script --mode python --run --show-tab --text "import paramak; result = ..."
   meshx-gui-ctl exec "heal 1e-6"
   meshx-gui-ctl workbench fem
   meshx-gui-ctl select 1 2
   meshx-gui-ctl screenshot /tmp/viewport.png

Paramak & Python CAD Agent Workflow
-----------------------------------

MeshX's MCP ``initialize`` instructions and Python tooling guide agents toward
reliable, dry-run-validated scripts:

- Use ``meshx_inspect_python_api`` to inspect installed symbols and
  ``meshx_build_paramak_tokamak_script`` to generate a verified Paramak
  ``paramak.tokamak_from_plasma`` radial build.
- Assign the final shape, assembly, or reactor to ``result = ...`` (or
  ``show_object(result)``) and avoid calling ``.export_step()`` unless file
  export was explicitly requested.
- Dry-run validate with ``meshx_validate_python_script`` in an isolated
  temporary ``Project`` before writing into the live GUI **Script** editor via
  ``meshx_gui_set_script``.

Available MCP Tools, Resources & Prompts
----------------------------------------

Session, State & Undo
^^^^^^^^^^^^^^^^^^^^^

- ``meshx_inspect_file`` — Fast JSON metadata summary of CAD or mesh files
- ``meshx_capabilities`` — Report Gmsh availability and open sessions
- ``meshx_new_session``, ``meshx_list_sessions``, ``meshx_get_state`` — Create, list, and inspect in-memory sessions
- ``meshx_checkpoint``, ``meshx_restore_checkpoint`` — Capture and restore undo checkpoints
- ``meshx_save_project``, ``meshx_load_project`` — Save and reload ``.meshx`` folders

CAD Import & Preparation
^^^^^^^^^^^^^^^^^^^^^^^^

- ``meshx_import_cad`` — Import STEP, IGES, BRep, OFF, STL, or MSH geometry with explicit units
- ``meshx_import_python_script`` — Execute a Python CAD script (file path or inline ``script_code``) into memory
- ``meshx_heal`` — Repair tolerant edges, small gaps, and orientation issues
- ``meshx_imprint`` — Single-pass ``BOPAlgo_Builder`` conformal shared-interface imprint
- ``meshx_delete_volumes``, ``meshx_rename_volume`` — Remove cavities (e.g., plasma void) or rename volumes

DAGMC Neutronics Pipeline
^^^^^^^^^^^^^^^^^^^^^^^^^

- ``meshx_assign_from_cad_names`` — Auto-map STEP/XCAF or Paramak volume names to DAGMC materials
- ``meshx_assign_material_glob``, ``meshx_assign_materials`` — Assign material names by glob pattern or volume IDs
- ``meshx_set_surface_bc``, ``meshx_assign_bc_by_plane`` — Tag reflecting/vacuum surface boundary conditions
- ``meshx_configure_graveyard`` — Configure outer graveyard bounding box and thickness
- ``meshx_facet``, ``meshx_verify``, ``meshx_verify_openmc`` — Shared-edge facet, verify watertightness, and run OpenMC ray-fire checks
- ``meshx_export_dagmc``, ``meshx_verify_h5m`` — Write and audit standalone ``.h5m`` files

FEM Meshing & Exodus II Pipeline
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

- ``meshx_set_volume_block`` — Group volumes into Exodus II element blocks
- ``meshx_create_sideset``, ``meshx_create_nodeset`` — Define surface sidesets (by IDs or plane) and nodesets
- ``meshx_set_mesh_size`` — Apply per-volume or per-surface mesh size constraints
- ``meshx_mesh_fem``, ``meshx_auto_refine_fem`` — Generate linear ``TET4`` or quadratic ``TET10`` meshes and adaptively refine poor elements
- ``meshx_check_fem_quality``, ``meshx_export_exodus`` — Audit Jacobian/conformal boundary quality and export ``.exo``, ``.msh``, or ``.vtu``

Live Desktop GUI Bridge
^^^^^^^^^^^^^^^^^^^^^^^

- ``meshx_gui_discover`` — List responding ``meshx-gui`` sockets
- ``meshx_gui_get_state`` — Read active workbench, volumes, surfaces, selection, and console tail
- ``meshx_gui_execute`` — Execute any MeshX CLI command string inside the live desktop window
- ``meshx_gui_select``, ``meshx_gui_set_workbench`` — Highlight volumes or switch between ``dagmc`` and ``fem``
- ``meshx_gui_screenshot`` — Capture the live OpenGL 3D viewport to PNG
- ``meshx_gui_get_script``, ``meshx_gui_set_script`` — Read or write the GUI **Script** tab and optionally run it

Script Helpers & Python CAD Introspection
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

- ``meshx_read_script_file``, ``meshx_write_script_file`` — Safe read/write for ``.py``, ``.mx``, ``.txt``, ``.jou``, ``.yaml``, ``.yml``, and ``.json`` files
- ``meshx_inspect_python_api`` — Inspect installed ``paramak``, ``cadquery``, or ``build123d`` symbols and signatures
- ``meshx_validate_python_script`` — Isolated dry-run syntax, export, and geometry validation
- ``meshx_build_paramak_tokamak_script`` — Generate a verified ``paramak.tokamak_from_plasma`` radial-build script

Resources & Prompts
^^^^^^^^^^^^^^^^^^^

- **Resources**: ``meshx://guide``, ``meshx://sessions``
- **Prompts**: ``prepare_dagmc_model``, ``prepare_fem_model``
