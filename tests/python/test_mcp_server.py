# SPDX-License-Identifier: BSD-3-Clause
"""End-to-end tests for meshx-mcp JSON-RPC 2.0 server and `meshx inspect --json`."""

import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading

REPO_ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO_ROOT / "python"))

from meshx.gui_bridge import GuiClient, discover_gui_sessions  # noqa: E402
from meshx.mcp_server import McpServer  # noqa: E402


def _call(srv: McpServer, req_id: int, tool: str, args: dict) -> dict:
    resp = srv.handle_request(
        {
            "jsonrpc": "2.0",
            "id": req_id,
            "method": "tools/call",
            "params": {"name": tool, "arguments": args},
        }
    )
    assert resp is not None and "result" in resp
    res = resp["result"]
    assert res["isError"] is False, res
    return res["structuredContent"]


def test_mcp_protocol_and_dagmc_pipeline():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_dir = Path(tmp)
        off_path = tmp_dir / "two_cubes.off"
        off_path.write_text(
            "OFF\n16 12 0\n"
            "0 0 0\n2 0 0\n2 2 0\n0 2 0\n"
            "0 0 2\n2 0 2\n2 2 2\n0 2 2\n"
            "4 0 0\n6 0 0\n6 2 0\n4 2 0\n"
            "4 0 2\n6 0 2\n6 2 2\n4 2 2\n"
            "4 0 3 2 1\n4 4 5 6 7\n4 0 1 5 4\n"
            "4 2 3 7 6\n4 0 4 7 3\n4 1 2 6 5\n"
            "4 8 11 10 9\n4 12 13 14 15\n4 8 9 13 12\n"
            "4 10 11 15 14\n4 8 12 15 11\n4 9 10 14 13\n",
            encoding="utf-8",
        )

        # CLI `meshx inspect --json` check when MESHX_CLI is set
        cli_bin = os.environ.get("MESHX_CLI")
        if cli_bin and Path(cli_bin).exists():
            out = subprocess.check_output(
                [cli_bin, "inspect", str(off_path), "--json"], text=True
            )
            cli_json = json.loads(out)
            assert cli_json["volume_count"] == 2
            assert cli_json["surface_count"] >= 2
            assert len(cli_json["volumes"]) == 2

        srv = McpServer()
        init = srv.handle_request(
            {
                "jsonrpc": "2.0",
                "id": 1,
                "method": "initialize",
                "params": {"protocolVersion": "2024-11-05"},
            }
        )
        assert init["result"]["serverInfo"]["name"] == "meshx-mcp"
        assert "meshx_gui_set_script" in init["result"].get("instructions", "")
        # Notification produces no response
        assert srv.handle_request({"jsonrpc": "2.0", "method": "notifications/initialized"}) is None

        tools_resp = srv.handle_request({"jsonrpc": "2.0", "id": 2, "method": "tools/list"})
        tool_names = {t["name"] for t in tools_resp["result"]["tools"]}
        assert "meshx_import_cad" in tool_names
        assert "meshx_verify" in tool_names
        assert "meshx_auto_refine_fem" in tool_names
        assert "meshx_gui_execute" in tool_names
        assert "meshx_gui_screenshot" in tool_names

        res_read = srv.handle_request(
            {"jsonrpc": "2.0", "id": 3, "method": "resources/read", "params": {"uri": "meshx://guide"}}
        )
        assert "DAGMC" in res_read["result"]["contents"][0]["text"]

        prompt_res = srv.handle_request(
            {
                "jsonrpc": "2.0",
                "id": 4,
                "method": "prompts/get",
                "params": {"name": "prepare_dagmc_model", "arguments": {"filepath": str(off_path)}},
            }
        )
        assert str(off_path) in prompt_res["result"]["messages"][0]["content"]["text"]

        # Tool workflow
        inspected = _call(srv, 5, "meshx_inspect_file", {"filepath": str(off_path)})
        assert inspected["volume_count"] == 2

        _call(srv, 6, "meshx_new_session", {"session_id": "tokamak", "units": "cm"})
        st = _call(srv, 7, "meshx_import_cad", {"session_id": "tokamak", "filepath": str(off_path)})
        assert len(st["volumes"]) == 2

        cp = _call(srv, 8, "meshx_checkpoint", {"session_id": "tokamak"})["checkpoint_id"]
        _call(srv, 9, "meshx_delete_volumes", {"session_id": "tokamak", "volume_ids": [2]})
        assert len(_call(srv, 10, "meshx_get_state", {"session_id": "tokamak"})["volumes"]) == 1

        restored = _call(
            srv, 11, "meshx_restore_checkpoint", {"session_id": "tokamak", "checkpoint_id": cp}
        )
        assert len(restored["volumes"]) == 2

        _call(
            srv,
            12,
            "meshx_assign_materials",
            {"session_id": "tokamak", "materials": {"1": "steel", "2": "water"}},
        )
        _call(
            srv,
            120,
            "meshx_assign_material_glob",
            {"session_id": "tokamak", "pattern": "*", "material": "bronze", "overwrite": False},
        )
        ver = _call(
            srv,
            13,
            "meshx_verify",
            {"session_id": "tokamak", "ray_samples": 200, "overlap_samples": 100},
        )
        assert ver["passed"] is True and ver["watertight"] is True

        h5m_out = tmp_dir / "out.h5m"
        _call(
            srv,
            14,
            "meshx_export_dagmc",
            {"session_id": "tokamak", "h5m_path": str(h5m_out)},
        )
        assert h5m_out.exists()

        h5m_ver = _call(
            srv, 15, "meshx_verify_h5m", {"h5m_path": str(h5m_out), "ray_samples": 200}
        )
        assert h5m_ver["passed"] is True

        # Unknown tool yields isError=True cleanly rather than crashing JSON-RPC loop
        err_resp = srv.handle_request(
            {
                "jsonrpc": "2.0",
                "id": 16,
                "method": "tools/call",
                "params": {"name": "no_such_tool", "arguments": {}},
            }
        )
        assert err_resp["result"]["isError"] is True
        print("MCP server & CLI JSON tests PASSED!")


def test_mcp_stdio_roundtrip():
    proc = subprocess.run(
        [sys.executable, str(REPO_ROOT / "python" / "meshx" / "mcp_server.py")],
        input='{"jsonrpc":"2.0","id":1,"method":"ping"}\n',
        text=True,
        capture_output=True,
        check=True,
    )
    msg = json.loads(proc.stdout.strip())
    assert msg == {"jsonrpc": "2.0", "id": 1, "result": {}}
    print("MCP stdio subprocess roundtrip PASSED!")


def test_gui_bridge_client_and_mcp_tools():
    with tempfile.TemporaryDirectory() as tmp:
        sock_path = Path(tmp) / "mock_gui.sock"
        srv_sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        srv_sock.bind(str(sock_path))
        srv_sock.listen(8)
        stop = threading.Event()
        seen_methods: list[str] = []

        def serve():
            srv_sock.settimeout(0.05)
            while not stop.is_set():
                try:
                    conn, _ = srv_sock.accept()
                except TimeoutError:
                    continue
                with conn:
                    data = conn.recv(65536).decode("utf-8").strip()
                    req = json.loads(data)
                    m = req["method"]
                    seen_methods.append(m)
                    params = req.get("params") or {}
                    res = {"pong": True, "pid": 1234, "socket": str(sock_path), "workbench": "dagmc", "busy": False}
                    if m == "get_state":
                        res = {"pid": 1234, "socket": str(sock_path), "workbench": "dagmc", "volumes": [{"id": 1}]}
                    elif m == "execute_command":
                        res = {"command": params.get("command"), "task_ok": True, "output": "[OK]"}
                    elif m == "select_volumes":
                        res = {"selected_volumes": params.get("volume_ids", [])}
                    elif m == "set_workbench":
                        res = {"workbench": params.get("workbench")}
                    elif m == "capture_screenshot":
                        res = {"path": params.get("path"), "width": 800, "height": 600}
                    elif m == "get_script":
                        res = {"text": "# empty", "mode": "auto"}
                    elif m == "set_script":
                        res = {"updated": True, "mode": params.get("mode", "python"), "line_count": 2}
                    conn.sendall((json.dumps({"id": req["id"], "ok": True, "result": res}) + "\n").encode("utf-8"))

        t = threading.Thread(target=serve, daemon=True)
        t.start()
        try:
            sessions = discover_gui_sessions(sock_path)
            assert len(sessions) == 1 and sessions[0]["pid"] == 1234
            client = GuiClient(sock_path)
            assert client.get_state()["volumes"][0]["id"] == 1

            mcp = McpServer()
            st = _call(mcp, 20, "meshx_gui_discover", {"socket_path": str(sock_path)})
            assert len(st["sessions"]) == 1
            ex = _call(mcp, 21, "meshx_gui_execute", {"socket_path": str(sock_path), "command": "fit"})
            assert ex["task_ok"] is True
            sel = _call(mcp, 22, "meshx_gui_select", {"socket_path": str(sock_path), "volume_ids": [1]})
            assert sel["selected_volumes"] == [1]
            wb = _call(mcp, 23, "meshx_gui_set_workbench", {"socket_path": str(sock_path), "workbench": "fem"})
            assert wb["workbench"] == "fem"
            shot = _call(mcp, 24, "meshx_gui_screenshot", {"socket_path": str(sock_path), "path": str(Path(tmp) / "v.png")})
            assert shot["width"] == 800

            gs = _call(mcp, 25, "meshx_gui_get_script", {"socket_path": str(sock_path)})
            assert gs["mode"] == "auto"
            ss = _call(mcp, 26, "meshx_gui_set_script", {"socket_path": str(sock_path), "text": "import paramak\nx = 1", "mode": "python", "run": False})
            assert ss["updated"] is True

            py_file = Path(tmp) / "tokamak.py"
            wr = _call(mcp, 27, "meshx_write_script_file", {"path": str(py_file), "content": "import paramak\n# test\n"})
            assert wr["line_count"] == 2
            rd = _call(mcp, 28, "meshx_read_script_file", {"path": str(py_file)})
            assert "import paramak" in rd["content"]

            bad_wr = mcp.handle_request({"jsonrpc": "2.0", "id": 29, "method": "tools/call", "params": {"name": "meshx_write_script_file", "arguments": {"path": str(Path(tmp) / "bad.h5m"), "content": "nope"}}})
            assert bad_wr["result"]["isError"] is True

            py_api = _call(mcp, 30, "meshx_inspect_python_api", {"module": "enum", "symbols": ["Enum"], "python_executable": sys.executable})
            assert py_api["module"] == "enum" and "Enum" in py_api["details"]
            assert "result =" in py_api["meshx_script_contract"]

            built_tok = _call(mcp, 31, "meshx_build_paramak_tokamak_script", {"rotation_angle": 180})
            tok_code = built_tok["script_code"]
            assert "paramak.tokamak_from_plasma(" in tok_code
            assert "rotation_angle=180" in tok_code
            assert "export_step" not in tok_code

            val_syn = _call(mcp, 32, "meshx_validate_python_script", {"script_code": "def broken(:"})
            assert val_syn["valid"] is False and "SyntaxError" in val_syn["error"]

            val_exp = _call(
                mcp,
                33,
                "meshx_validate_python_script",
                {
                    "script_code": "import paramak\nresult = paramak.Tokamak()\nresult.export_step('bad.step')\n",
                    "python_executable": sys.executable,
                },
            )
            assert val_exp["valid"] is False
            assert any("export_step" in w or "file-export" in w for w in val_exp["warnings"])
            assert "tokamak_from_plasma" in val_exp["hint"]

            from meshx.pycad_introspect import (
                get_domain_cookbook,
                render_parastell_stellarator_script,
                validate_python_cad_script,
            )

            ps_book = get_domain_cookbook("parastell")
            assert "parastell.Stellarator" in ps_book
            ps_code = render_parastell_stellarator_script(
                vmec_file="wout_test.nc", coils_file="coils_test.txt"
            )
            assert "construct_invessel_build(" in ps_code
            assert "construct_magnets_from_filaments(" in ps_code
            assert "result = stellarator" in ps_code

            val_ps = validate_python_cad_script(
                "import parastell\ns = parastell.Stellarator('w.nc')\ns.export_cad_to_dagmc('bad')\n",
                python_executable=sys.executable,
            )
            assert val_ps["valid"] is False
            assert any("file-export" in w for w in val_ps["warnings"])

            mcp_book = _call(mcp, 34, "meshx_get_cookbook", {"topic": "parastell"})
            assert mcp_book["topic"] == "parastell"
            assert "parastell.Stellarator" in mcp_book["cookbook"]

            built_ps = _call(
                mcp,
                35,
                "meshx_build_parastell_stellarator_script",
                {"vmec_file": "wout_w7x.nc", "toroidal_extent": 72.0, "repeat": 4},
            )
            assert "parastell.Stellarator('wout_w7x.nc')" in built_ps["script_code"]
            assert "repeat=4" in built_ps["script_code"]
            assert "result = stellarator" in built_ps["script_code"]

            assert "execute_command" in seen_methods and "set_script" in seen_methods

            # CLI `python3 -m meshx.gui_bridge` + idempotent `cli_setup` MCP installer
            from meshx.gui_bridge import main as bridge_cli_main
            from meshx.cli_setup import install_cli_mcp_configs, sync_vscode_workspace_mcp

            assert bridge_cli_main(["--socket", str(sock_path), "set-script", "--mode", "python", "--text", "result = 7"]) == 0
            assert bridge_cli_main(["--socket", str(sock_path), "exec", "fit"]) == 0

            home_tmp = Path(tmp) / "fake_home"
            (home_tmp / ".codex").mkdir(parents=True, exist_ok=True)
            (home_tmp / ".codex" / "config.toml").write_text('model = "gpt-5"\n', encoding="utf-8")
            (home_tmp / ".gemini").mkdir(parents=True, exist_ok=True)
            (home_tmp / ".gemini" / "settings.json").write_text('{"theme": "Default"}\n', encoding="utf-8")

            updated = install_cli_mcp_configs(home_dir=home_tmp, mcp_script="/x/mcp_server.py", lib_path="/x/libmeshx_c.so")
            # Run second time to confirm idempotency & no duplication
            install_cli_mcp_configs(home_dir=home_tmp, mcp_script="/x/mcp_server.py", lib_path="/x/libmeshx_c.so")
            codex_txt = Path(updated["codex"]).read_text(encoding="utf-8")
            assert 'model = "gpt-5"' in codex_txt and codex_txt.count("[mcp_servers.meshx]") == 1
            assert 'env_vars = ["MESHX_GUI_SOCKET", "MESHX_LIB", "PYTHONPATH"]' in codex_txt
            gem_cfg = json.loads(Path(updated["gemini"]).read_text(encoding="utf-8"))
            assert gem_cfg["theme"] == "Default" and "meshx" in gem_cfg["mcpServers"]
            cl_cfg = json.loads(Path(updated["claude"]).read_text(encoding="utf-8"))
            assert cl_cfg["mcpServers"]["meshx"]["args"] == ["/x/mcp_server.py"]

            ws_tmp = Path(tmp) / "vscode_ws"
            (ws_tmp / ".vscode").mkdir(parents=True, exist_ok=True)
            (ws_tmp / ".vscode" / "mcp.json").write_text(
                json.dumps({"servers": {"custom": {"type": "stdio", "command": "echo"}}}),
                encoding="utf-8",
            )
            vsc_cfg_path = sync_vscode_workspace_mcp(
                ws_tmp, mcp_script="/x/mcp_server.py", lib_path="/x/libmeshx_c.so", gui_socket=str(sock_path)
            )
            vsc_cfg = json.loads(Path(vsc_cfg_path).read_text(encoding="utf-8"))
            assert "custom" in vsc_cfg["servers"]
            assert vsc_cfg["servers"]["meshx"]["type"] == "stdio"
            assert vsc_cfg["servers"]["meshx"]["args"] == ["/x/mcp_server.py"]
            assert vsc_cfg["servers"]["meshx"]["env"]["MESHX_GUI_SOCKET"] == str(sock_path)

            print("Python GUI bridge client & MCP tools tests PASSED!")
        finally:
            stop.set()
            t.join(timeout=2)
            srv_sock.close()


if __name__ == "__main__":
    test_mcp_protocol_and_dagmc_pipeline()
    test_mcp_stdio_roundtrip()
    test_gui_bridge_client_and_mcp_tools()
