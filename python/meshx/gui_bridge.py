# SPDX-License-Identifier: BSD-3-Clause
"""Pure-stdlib client for driving a live MeshX Desktop GUI window over UNIX socket."""

from __future__ import annotations

import json
import os
from pathlib import Path
import socket
import tempfile
from typing import Any, Sequence


def _uid_tag() -> str:
    return str(os.getuid()) if hasattr(os, "getuid") else "user"


def runtime_dir() -> Path:
    return Path(tempfile.gettempdir()) / f"meshx-gui-{_uid_tag()}"


def discovery_file_path() -> Path:
    return runtime_dir() / "sessions.json"


class GuiClient:
    """Synchronous UNIX-domain JSON-RPC client for one running meshx-gui window."""

    def __init__(self, socket_path: str | Path, timeout: float = 120.0) -> None:
        self.socket_path = str(socket_path)
        self.timeout = timeout
        self._next_id = 1

    def request(
        self,
        method: str,
        params: dict[str, Any] | None = None,
        timeout: float | None = None,
    ) -> dict[str, Any]:
        req_id = self._next_id
        self._next_id += 1
        payload = {
            "id": req_id,
            "method": method,
            "params": params or {},
        }
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
            sock.settimeout(self.timeout if timeout is None else timeout)
            sock.connect(self.socket_path)
            sock.sendall((json.dumps(payload) + "\n").encode("utf-8"))
            chunks: list[bytes] = []
            while True:
                data = sock.recv(65536)
                if not data:
                    break
                chunks.append(data)
                if b"\n" in data:
                    break
        raw = b"".join(chunks).split(b"\n", 1)[0].decode("utf-8", errors="replace").strip()
        if not raw:
            raise RuntimeError(f"Empty response from GUI socket {self.socket_path}")
        resp = json.loads(raw)
        if not resp.get("ok"):
            raise RuntimeError(str(resp.get("error") or f"GUI request '{method}' failed"))
        return dict(resp.get("result") or {})

    def ping(self) -> dict[str, Any]:
        return self.request("ping", timeout=3.0)

    def get_state(self) -> dict[str, Any]:
        return self.request("get_state", timeout=10.0)

    def execute_command(
        self,
        command: str | None = None,
        *,
        commands: Sequence[str] | None = None,
        wait: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        params: dict[str, Any] = {"wait": bool(wait)}
        if command is not None:
            params["command"] = command
        if commands is not None:
            params["commands"] = list(commands)
        return self.request("execute_command", params, timeout=timeout)

    def set_workbench(self, workbench: str) -> dict[str, Any]:
        return self.request("set_workbench", {"workbench": workbench}, timeout=10.0)

    def select_volumes(self, volume_ids: Sequence[int]) -> dict[str, Any]:
        return self.request(
            "select_volumes", {"volume_ids": [int(v) for v in volume_ids]}, timeout=10.0
        )

    def capture_screenshot(self, path: str | Path) -> dict[str, Any]:
        return self.request("capture_screenshot", {"path": str(path)}, timeout=15.0)

    def get_script(self) -> dict[str, Any]:
        return self.request("get_script", timeout=10.0)

    def set_script(
        self,
        text: str,
        *,
        mode: str | None = None,
        run: bool = False,
        wait: bool = True,
        show_tab: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        params: dict[str, Any] = {
            "text": text,
            "run": bool(run),
            "wait": bool(wait),
            "show_tab": bool(show_tab),
        }
        if mode is not None:
            params["mode"] = mode
        return self.request("set_script", params, timeout=timeout)


def discover_gui_sessions(socket_path: str | Path | None = None) -> list[dict[str, Any]]:
    """Return live responding meshx-gui sessions."""
    candidates: list[str] = []
    if socket_path:
        candidates.append(str(socket_path))
    else:
        env_sock = os.environ.get("MESHX_GUI_SOCKET")
        if env_sock and env_sock.lower() not in ("off", "0"):
            candidates.append(env_sock)
        idx = discovery_file_path()
        if idx.is_file():
            try:
                entries = json.loads(idx.read_text(encoding="utf-8"))
                if isinstance(entries, list):
                    for item in entries:
                        s = str(item.get("socket") or "")
                        if s and s not in candidates:
                            candidates.append(s)
            except (OSError, json.JSONDecodeError):
                pass
        rdir = runtime_dir()
        if rdir.is_dir():
            for p in sorted(rdir.glob("meshx-gui-*.sock")):
                s = str(p)
                if s not in candidates:
                    candidates.append(s)

    live: list[dict[str, Any]] = []
    for sock in candidates:
        if not Path(sock).exists():
            continue
        try:
            info = GuiClient(sock, timeout=2.0).ping()
            live.append(info)
        except OSError:
            continue
        except RuntimeError:
            continue
    return live


def connect_gui(socket_path: str | Path | None = None) -> GuiClient:
    """Connect to explicit GUI socket or the active discovered meshx-gui session."""
    if socket_path:
        return GuiClient(socket_path)
    env_sock = os.environ.get("MESHX_GUI_SOCKET")
    if env_sock and env_sock.lower() not in ("off", "0"):
        if Path(env_sock).exists():
            try:
                GuiClient(env_sock, timeout=1.0).ping()
                return GuiClient(env_sock)
            except (OSError, RuntimeError):
                pass
        # Fallback if a workspace config (e.g. .vscode/mcp.json) points to an old closed GUI socket.
        live = discover_gui_sessions()
        if live:
            return GuiClient(live[0]["socket"])
        return GuiClient(env_sock)
    live = discover_gui_sessions()
    if not live:
        raise RuntimeError(
            "No running meshx-gui session found. Launch meshx-gui or set MESHX_GUI_SOCKET."
        )
    return GuiClient(live[0]["socket"])


def main(argv: Sequence[str] | None = None) -> int:
    """CLI entrypoint (`python3 -m meshx.gui_bridge ...` / `meshx-gui-ctl`)."""
    import argparse
    import sys

    parser = argparse.ArgumentParser(
        prog="meshx-gui-ctl",
        description="Control a running MeshX Desktop GUI window directly from CLI.",
    )
    parser.add_argument("--socket", default=None, help="Explicit meshx-gui UNIX socket path.")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("discover", help="List running meshx-gui sessions as JSON.")
    sub.add_parser("state", help="Print live GUI state JSON.")
    sub.add_parser("get-script", help="Print current Script tab content & mode.")

    p_set = sub.add_parser("set-script", help="Write code directly into the GUI Script tab.")
    p_set.add_argument("--mode", default="python", choices=["auto", "python", "cli"])
    p_set.add_argument("--run", action="store_true", help="Also run the script immediately.")
    p_set.add_argument("--show-tab", action="store_true", help="Switch dock tab to Script.")
    p_set.add_argument("--file", default=None, help="Read script text from file ('-' for stdin).")
    p_set.add_argument("--text", default=None, help="Inline script text.")

    p_exec = sub.add_parser("exec", help="Execute a MeshX CLI command inside live GUI.")
    p_exec.add_argument("command", nargs="+", help="Command words to execute.")

    p_wb = sub.add_parser("workbench", help="Switch GUI workbench (dagmc or fem).")
    p_wb.add_argument("name", choices=["dagmc", "fem"])

    p_sel = sub.add_parser("select", help="Select volume IDs in viewport.")
    p_sel.add_argument("ids", nargs="*", type=int)

    p_shot = sub.add_parser("screenshot", help="Capture 3D viewport screenshot PNG.")
    p_shot.add_argument("path")

    args = parser.parse_args(list(argv) if argv is not None else None)
    if args.cmd == "discover":
        out: Any = discover_gui_sessions(args.socket)
    else:
        client = connect_gui(args.socket)
        if args.cmd == "state":
            out = client.get_state()
        elif args.cmd == "get-script":
            out = client.get_script()
        elif args.cmd == "set-script":
            if args.text is not None:
                text = args.text
            elif args.file == "-" or args.file is None:
                text = sys.stdin.read() if (args.file == "-" or not sys.stdin.isatty()) else ""
            else:
                text = Path(args.file).read_text(encoding="utf-8")
            out = client.set_script(
                text,
                mode=args.mode,
                run=bool(args.run),
                show_tab=bool(args.show_tab),
            )
        elif args.cmd == "exec":
            out = client.execute_command(" ".join(args.command))
        elif args.cmd == "workbench":
            out = client.set_workbench(args.name)
        elif args.cmd == "select":
            out = client.select_volumes(args.ids)
        else:
            out = client.capture_screenshot(args.path)
    print(json.dumps(out, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
