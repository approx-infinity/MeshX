Desktop GUI
===========

``meshx-gui`` provides an interactive Qt6 + OpenGL 3.3 workspace backed by the exact same ``meshx::api::Project`` facade as the CLI and Python API.

.. code-block:: bash

   meshx-gui [optional_model.step|.py|.h5m|.vtk|.stl]

Workspace Overview
------------------

1. **Top Engineering Toolbar**: ``Import CAD / Mesh (Ctrl+I)``, ``Open Project (Ctrl+O)``, ``Save Project (Ctrl+S)``, ``Undo / Redo``, **Workbench Switcher (``DAGMC`` | ``FEM``)**, ``Run All (F5)``, ``Verify (F7)``, ``Export .h5m (Ctrl+E)``, FEM actions (``Mesh 3D``, ``Auto-Refine``, ``Check Quality``, ``Export .exo``), ``Fit View (F)``, ``Pick: Volume (V) | Surface (S) | Measure (M)``, and ``Light / Dark Theme``.
2. **File & Export Menus**: ``File → Open / Run Recipe (.yaml)...`` plus a unified ``File → Export`` submenu for DAGMC ``.h5m``, Volume Mesh (``.msh`` / ``.h5m`` / ``.vtk``), Exodus II (``.exo``), ParaView VTU (``.vtu``), Gmsh (``.msh``), Recipe (``.yaml``), and Python Script (``.py``).
3. **Left Explorer Dock (``Ctrl+B``, Search ``Ctrl+F``)**:

   - **Volumes Tab**: 2-level ``Volume -> Surfaces`` tree with visibility checkboxes, color swatches, inline material/BC combo editing, and filter pills (``All | Unassigned | Issues | Hidden``).
   - **Materials & BCs Tab**: Material registry with custom color picker, live 27-character DAGMC tag limit check, ``Auto-Assign Rules...``, and plane boundary condition tools.
   - **FEM Explorer Tab**: Exodus element blocks, sidesets, and nodesets when the **FEM** workbench is active.

4. **Central 3D OpenGL 3.3 Viewport**:

   - **Display Modes**: ``Edges`` (shaded geometry + triangle facet edge overlay + crisp CAD boundary edges), ``Shaded``, ``Wire``, and ``X-Ray``.
   - **Color Modes**: ``Volume``, ``Material``, ``Status``, ``BC``, ``CAD``, ``Element Block``, and ``FEM Quality (SJ)``.
   - **Tools**: Interactive X/Y/Z/View section clipping plane, ``Grid (G)``, ``Ortho (5)``, 2D XY/YZ/XZ & 3D measurement with snapping, box selection (``Shift+Drag``), 60 Hz BVH hover tooltips, clickable 3D View Cube, and PNG screenshot export.

5. **Right Pipeline & Inspector Dock**:

   - **DAGMC Workbench**: 7-step stepper (``Import`` → ``Heal`` → ``Imprint & Merge`` → ``Materials, BCs & Graveyard`` → ``Faceting & Mesh Size`` → ``Verify`` → ``Export``) with ``Run From Here``, per-volume/surface mesh size chips, and OCCT/Gmsh backend selector.
   - **FEM Workbench**: Blocks/BCs setup, ``TET4``/``TET10`` meshing, ``Global Quality & Auto-Refine`` (with ``Zoom to Worst Tet``), ``Local Auto-Refine`` (entity overrides or interactive partial 3D ``Paint``, ``Lasso``, ``3D Zone``, and ``Eraser`` tools), and Exodus II / VTU / Gmsh export.

6. **Bottom Console, Script, Diagnostics & Terminal Dock (``F12``)**:

   - **Console**: Interactive ``meshx>`` REPL with ``Tab`` completion and command history.
   - **Problems & Report**: Open-edge / ray-leak / overlap issue list with click-to-zoom, plus HTML/JSON/TXT verification reports.
   - **Script**: Write or open **Python CAD scripts** (CadQuery, Paramak, build123d) or ``.mx`` CLI workflows and run them directly into the 3D viewport with automatic Conda/venv discovery.
   - **Terminal**: Built-in VT100/xterm-256color PTY terminal with one-click launchers for ``Shell``, ``Codex``, ``Gemini CLI``, and ``Claude Code``, plus live ``AgentBridge`` / MCP integration (``MCP Setup``, ``meshx-gui-ctl``, and ``MESHX_GUI_SOCKET``). See :doc:`mcp_and_agents`.

Preferences & Python CAD Auto-Discovery
---------------------------------------

Open **Edit → Preferences** to set:

- Default theme, viewport grid/projection defaults, and faceting/ray-sample defaults.
- **Python CAD** tab: auto-discovers Conda/venv Python installations containing ``cadquery``, ``paramak``, and ``build123d``, or lets you specify a custom interpreter and default source CAD unit (e.g., ``mm`` vs ``cm``).

Keyboard Shortcuts
------------------

.. list-table::
   :header-rows: 1
   :widths: 28 72

   * - Shortcut
     - Action
   * - ``Ctrl+1`` / ``Ctrl+2``
     - Switch between ``DAGMC`` and ``FEM`` workbenches
   * - ``Ctrl+I`` / ``Ctrl+O`` / ``Ctrl+S``
     - Import CAD/Mesh/Script / Open ``.meshx`` Project / Save ``.meshx`` Project
   * - ``Ctrl+E``
     - Export DAGMC ``.h5m`` (Preflight Checklist & Mesh Settings)
   * - ``Ctrl+Z`` / ``Ctrl+Shift+Z``
     - Undo / Redo metadata changes
   * - ``Ctrl+A`` / ``Esc``
     - Select All Volumes / Clear Selection
   * - ``Ctrl+B`` / ``Ctrl+F`` / ``F12``
     - Toggle Explorer / Focus Search / Toggle Console & Script Dock
   * - ``F5`` / ``F7``
     - Run All Pipeline / Verify Watertightness
   * - ``V`` / ``S`` / ``M``
     - Pick Volume / Pick Surface / 3D Measure Tool
   * - ``F`` / ``1`` / ``3`` / ``7`` / ``5``
     - Fit View / Front (``-Y``) / Right (``+X``) / Top (``+Z``) / Ortho
   * - ``W`` / ``X`` / ``T`` / ``G``
     - Wireframe / X-Ray / Volume Edges / Ground Grid
   * - ``H`` / ``Shift+H`` / ``I`` / ``Del``
     - Hide Selected / Show All / Isolate Selected / Delete Selected
