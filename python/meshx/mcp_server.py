# SPDX-License-Identifier: BSD-3-Clause
"""Pure-stdlib Model Context Protocol (MCP) JSON-RPC 2.0 stdio server for MeshX."""

from __future__ import annotations

import json
from pathlib import Path
import sys
from typing import Any, TextIO

# Allow running directly as a script without pre-configuring PYTHONPATH.
_PKG_PARENT = str(Path(__file__).resolve().parents[1])
if _PKG_PARENT not in sys.path:
    sys.path.insert(0, _PKG_PARENT)

from meshx import __version__  # noqa: E402
from meshx.mcp_tools import SessionStore, build_tool_specs, dispatch_tool  # noqa: E402

_SUPPORTED_PROTOCOLS = ("2025-03-26", "2024-11-05")

_GUIDE_TEXT = """# MeshX AI Agent Guide

Typical DAGMC neutronics workflow:
1. Inspect CAD first with `meshx_inspect_file` (or `meshx_import_cad` / `meshx_import_python_script`).
2. Capture an undo checkpoint with `meshx_checkpoint` before destructive edits.
3. For CAD assemblies, call `meshx_heal` then `meshx_imprint(overlaps="error")`.
4. Delete redundant Paramak/CAD plasma volumes (`meshx_delete_volumes`) if preparing vacuum-plasma DAGMC models.
5. Assign materials (`meshx_assign_from_cad_names`, `meshx_assign_material_glob`, or `meshx_assign_materials`) and boundary conditions/graveyard (`meshx_assign_bc_by_plane`, `meshx_set_surface_bc`, `meshx_configure_graveyard`).
6. Facet (`meshx_facet`) -> Verify (`meshx_verify`, optionally `meshx_verify_openmc`) -> Export (`meshx_export_dagmc`).

Typical FEM thermal/structural workflow:
1. Import CAD -> `meshx_heal` -> `meshx_imprint`.
2. Assign volume blocks (`meshx_set_volume_block`) and boundary sets (`meshx_create_sideset`, `meshx_create_nodeset`).
3. Optional local refinement (`meshx_set_mesh_size`) -> generate mesh (`meshx_mesh_fem`) or adapt (`meshx_auto_refine_fem`).
4. Audit (`meshx_check_fem_quality`) -> Export Exodus II (`meshx_export_exodus`).
"""


_INSTRUCTIONS_TEXT = (
    "MeshX Engineering MCP Server (`meshx-mcp`).\n"
    "- When working with a live MeshX Desktop window (`MESHX_GUI_SOCKET` set or running session discoverable via `meshx_gui_discover`), "
    "ALWAYS write generated/edited ParaStell, Paramak, CadQuery, or MeshX CLI scripts directly into the GUI Script panel using `meshx_gui_set_script(text=..., mode='python', run=False/True)` "
    "(prefer validating Python CAD scripts first with `meshx_validate_python_script`).\n"
    "- Paramak scripts in this repo use `paramak.tokamak_from_plasma(radial_build=[(paramak.LayerType.GAP|SOLID|PLASMA, t), ...])` assigned to `result = ...` (NO `.export_step()` unless asked).\n"
    "- ParaStell scripts use `parastell.Stellarator(vmec_file)` with `construct_invessel_build(..., use_pydagmc=False)` / `construct_magnets_from_filaments(...)` in `cm` assigned to `result = stellarator` (NO `.export_cubit_dagmc()`, `.export_cad_to_dagmc()`, or `.export_*_step()` unless asked); call `meshx_get_cookbook(topic='parastell')` or `meshx_build_parastell_stellarator_script`.\n"
    "- Interact with the live viewport using `meshx_gui_get_state`, `meshx_gui_execute`, `meshx_gui_select`, `meshx_gui_set_workbench`, and `meshx_gui_screenshot`."
)


class McpServer:
    """Stateless JSON-RPC 2.0 dispatcher over a stateful MeshX SessionStore."""

    def __init__(self, store: SessionStore | None = None) -> None:
        self.store = store or SessionStore()
        self._tools = build_tool_specs()

    def handle_request(self, msg: dict[str, Any]) -> dict[str, Any] | None:
        method = msg.get("method")
        req_id = msg.get("id")
        params = msg.get("params") or {}

        # Notifications do not carry an id and must not produce a response.
        if req_id is None:
            return None

        try:
            if method == "initialize":
                req_ver = str(params.get("protocolVersion") or "2024-11-05")
                ver = (
                    req_ver
                    if req_ver in _SUPPORTED_PROTOCOLS
                    else _SUPPORTED_PROTOCOLS[-1]
                )
                return self._ok(
                    req_id,
                    {
                        "protocolVersion": ver,
                        "capabilities": {
                            "tools": {},
                            "resources": {},
                            "prompts": {},
                        },
                        "serverInfo": {"name": "meshx-mcp", "version": __version__},
                        "instructions": _INSTRUCTIONS_TEXT,
                    },
                )
            if method == "ping":
                return self._ok(req_id, {})
            if method == "tools/list":
                return self._ok(req_id, {"tools": self._tools})
            if method == "tools/call":
                return self._ok(req_id, self._call_tool(params))
            if method == "resources/list":
                return self._ok(
                    req_id,
                    {
                        "resources": [
                            {
                                "uri": "meshx://guide",
                                "name": "MeshX Model Preparation Guide",
                                "mimeType": "text/markdown",
                            },
                            {
                                "uri": "meshx://sessions",
                                "name": "Active MeshX Sessions",
                                "mimeType": "application/json",
                            },
                        ]
                    },
                )
            if method == "resources/read":
                return self._ok(req_id, self._read_resource(str(params.get("uri") or "")))
            if method == "prompts/list":
                return self._ok(
                    req_id,
                    {
                        "prompts": [
                            {
                                "name": "prepare_dagmc_model",
                                "description": "Step-by-step workflow to prepare and verify a DAGMC neutronics model.",
                                "arguments": [{"name": "filepath", "required": True}],
                            },
                            {
                                "name": "prepare_fem_model",
                                "description": "Step-by-step workflow to mesh, verify, and export an Exodus II FEM model.",
                                "arguments": [{"name": "filepath", "required": True}],
                            },
                        ]
                    },
                )
            if method == "prompts/get":
                return self._ok(req_id, self._get_prompt(params))
            return self._err(req_id, -32601, f"Method not found: {method}")
        except Exception as exc:  # noqa: BLE001
            return self._err(req_id, -32603, str(exc))

    def _call_tool(self, params: dict[str, Any]) -> dict[str, Any]:
        tool_name = str(params.get("name") or "")
        args = dict(params.get("arguments") or {})
        try:
            payload = dispatch_tool(self.store, tool_name, args)
            return {
                "content": [{"type": "text", "text": json.dumps(payload, indent=2)}],
                "structuredContent": payload,
                "isError": False,
            }
        except Exception as exc:  # noqa: BLE001
            return {
                "content": [{"type": "text", "text": f"Error in {tool_name}: {exc}"}],
                "isError": True,
            }

    def _read_resource(self, uri: str) -> dict[str, Any]:
        if uri == "meshx://guide":
            return {
                "contents": [
                    {"uri": uri, "mimeType": "text/markdown", "text": _GUIDE_TEXT}
                ]
            }
        if uri == "meshx://sessions":
            return {
                "contents": [
                    {
                        "uri": uri,
                        "mimeType": "application/json",
                        "text": json.dumps(self.store.summary_list(), indent=2),
                    }
                ]
            }
        raise KeyError(f"Unknown resource URI: {uri}")

    def _get_prompt(self, params: dict[str, Any]) -> dict[str, Any]:
        name = str(params.get("name") or "")
        args = dict(params.get("arguments") or {})
        fp = str(args.get("filepath") or "<cad-file>")
        if name == "prepare_dagmc_model":
            text = (
                f"Prepare `{fp}` for DAGMC Monte Carlo transport using MeshX tools:\n"
                "1. Inspect with `meshx_inspect_file`, then `meshx_import_cad`.\n"
                "2. Checkpoint (`meshx_checkpoint`), then `meshx_heal` and `meshx_imprint`.\n"
                "3. Review volumes via `meshx_get_state`, assign materials and graveyard.\n"
                "4. Run `meshx_facet` -> `meshx_verify` -> fix any reported issues -> `meshx_export_dagmc`."
            )
        elif name == "prepare_fem_model":
            text = (
                f"Prepare `{fp}` for finite-element analysis using MeshX tools:\n"
                "1. Import (`meshx_import_cad`), heal (`meshx_heal`), and imprint (`meshx_imprint`).\n"
                "2. Define volume blocks (`meshx_set_volume_block`) and sidesets/nodesets.\n"
                "3. Generate/refine mesh (`meshx_mesh_fem` / `meshx_auto_refine_fem`) and audit (`meshx_check_fem_quality`).\n"
                "4. Export Exodus II (`meshx_export_exodus`)."
            )
        else:
            raise KeyError(f"Unknown prompt: {name}")
        return {
            "description": name,
            "messages": [{"role": "user", "content": {"type": "text", "text": text}}],
        }

    @staticmethod
    def _ok(req_id: Any, result: dict[str, Any]) -> dict[str, Any]:
        return {"jsonrpc": "2.0", "id": req_id, "result": result}

    @staticmethod
    def _err(req_id: Any, code: int, message: str) -> dict[str, Any]:
        return {
            "jsonrpc": "2.0",
            "id": req_id,
            "error": {"code": code, "message": message},
        }


def serve_stdio(
    stdin: TextIO | None = None,
    stdout: TextIO | None = None,
    server: McpServer | None = None,
) -> None:
    """Run newline-delimited JSON-RPC 2.0 MCP loop until EOF."""
    in_stream = stdin or sys.stdin
    out_stream = stdout or sys.stdout
    srv = server or McpServer()

    for line in in_stream:
        raw = line.strip()
        if not raw:
            continue
        try:
            msg = json.loads(raw)
        except json.JSONDecodeError as exc:
            resp = McpServer._err(None, -32700, f"Parse error: {exc}")
            out_stream.write(json.dumps(resp) + "\n")
            out_stream.flush()
            continue

        if not isinstance(msg, dict):
            resp = McpServer._err(None, -32600, "Invalid Request")
            out_stream.write(json.dumps(resp) + "\n")
            out_stream.flush()
            continue

        resp = srv.handle_request(msg)
        if resp is not None:
            out_stream.write(json.dumps(resp) + "\n")
            out_stream.flush()


def main() -> int:
    serve_stdio()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
