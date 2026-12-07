Desktop GUI
===========

``meshx-gui`` provides an interactive Qt6 + OpenGL 3.3 workspace backed by the exact same ``meshx::api::Project`` facade as the CLI and Python API.

.. code-block:: bash

   meshx-gui [optional_model.step|.py|.h5m|.vtk|.stl]

Workspace Overview
------------------

1. **Top Engineering Toolbar**: ``Import CAD / Mesh (Ctrl+I)``, ``Open Project (Ctrl+O)``, ``Save Project (Ctrl+S)``, ``Run All (F5)``, ``Verify (F7)``, ``Export .h5m (Ctrl+E)``, ``Fit View (F)``, ``Pick: Volume (V) | Surface (S) | Measure (M)``, and ``Light / Dark Theme``.
2. **Left Explorer Dock (``Ctrl+B``, Search ``Ctrl+F``)**:

   - **Volumes Tab**: 2-level ``Volume -> Surfaces`` tree with visibility checkboxes, color swatches, inline material/BC combo editing, and filter pills (``All | Unassigned | Issues | Hidden``).
   - **Materials & BCs Tab**: Material registry with custom color picker, live 27-character DAGMC tag limit check, ``Auto-Assign Rules...``, and plane boundary condition tools.

3. **Central 3D OpenGL 3.3 Viewport**:

   - **Display Modes**: ``Edges`` (shaded geometry + triangle facet edge overlay + crisp CAD boundary edges), ``Shaded``, ``Wire``, and ``X-Ray``.
   - **Color Modes**: ``Volume``, ``Material``, ``Status``, ``BC``, and ``CAD``.
   - **Tools**: Interactive X/Y/Z/View section clipping plane, ``Grid (G)``, ``Ortho (5)``, 2D XY/YZ/XZ & 3D measurement with snapping, box selection (``Shift+Drag``), 60 Hz BVH hover tooltips, clickable 3D View Cube, and PNG screenshot export.

4. **Right Pipeline & Inspector Dock**:

   - 7-step stepper (``Import`` → ``Heal`` → ``Imprint & Merge`` → ``Materials, BCs & Graveyard`` → ``Faceting & Mesh Size`` → ``Verify`` → ``Export``) with ``Run From Here``, per-volume/surface mesh size chips, and OCCT/Gmsh backend selector.

5. **Bottom Console, Script & Diagnostics Dock (``F12``)**:

   - **Console**: Interactive ``meshx>`` REPL with ``Tab`` completion and command history.
   - **Script**: Write or open **Python CAD scripts** (CadQuery, Paramak, build123d) or ``.mx`` CLI workflows and run them directly into the 3D viewport with automatic Conda/venv discovery.
   - **Problems & Report**: Open-edge / ray-leak / overlap issue list with click-to-zoom, plus HTML/JSON/TXT verification reports.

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
