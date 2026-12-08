# SPDX-License-Identifier: BSD-3-Clause
"""Idempotent MCP client setup for Codex CLI, Gemini CLI, and Claude Code."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import sys
from typing import Any


def _default_mcp_script() -> str:
    return str((Path(__file__).resolve().parent / "mcp_server.py").resolve())


def _default_lib_path() -> str:
    env_lib = os.environ.get("MESHX_LIB", "").strip()
    if env_lib and Path(env_lib).is_file():
        return str(Path(env_lib).resolve())
    root = Path(__file__).resolve().parents[2]
    for cand in (
        root / "build" / "gui" / "libmeshx_c.so",
        root / "build" / "libmeshx_c.so",
    ):
        if cand.is_file():
            return str(cand.resolve())
    return ""


def _build_mcp_entry(mcp_script: str, lib_path: str) -> dict[str, Any]:
    env: dict[str, str] = {}
    if lib_path:
        env["MESHX_LIB"] = lib_path
    py_root = str(Path(mcp_script).resolve().parents[1])
    env["PYTHONPATH"] = py_root
    return {
        "command": sys.executable or "python3",
        "args": [mcp_script],
        "env": env,
    }


def _merge_json_mcp(path: Path, entry: dict[str, Any]) -> str:
    path.parent.mkdir(parents=True, exist_ok=True)
    data: dict[str, Any] = {}
    if path.is_file():
        raw = path.read_text(encoding="utf-8").strip()
        if raw:
            loaded = json.loads(raw)
            if isinstance(loaded, dict):
                data = loaded
    servers = data.setdefault("mcpServers", {})
    if not isinstance(servers, dict):
        servers = {}
        data["mcpServers"] = servers
    servers["meshx"] = entry
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
    return str(path)


_CODEX_SECTION_RE = re.compile(
    r"(?ms)^\[mcp_servers\.meshx(?:\.env)?\]\n.*?(?=^\[|\Z)"
)


def _merge_codex_toml(path: Path, entry: dict[str, Any]) -> str:
    path.parent.mkdir(parents=True, exist_ok=True)
    existing = path.read_text(encoding="utf-8") if path.is_file() else ""
    cleaned = _CODEX_SECTION_RE.sub("", existing).rstrip()
    args_lit = ", ".join(json.dumps(str(a)) for a in entry["args"])
    block_lines = [
        "[mcp_servers.meshx]",
        f'command = {json.dumps(str(entry["command"]))}',
        f"args = [{args_lit}]",
        'env_vars = ["MESHX_GUI_SOCKET", "MESHX_LIB", "PYTHONPATH"]',
    ]
    env = entry.get("env") or {}
    if env:
        block_lines.append("")
        block_lines.append("[mcp_servers.meshx.env]")
        for k, v in env.items():
            block_lines.append(f"{k} = {json.dumps(str(v))}")
    block = "\n".join(block_lines) + "\n"
    final_txt = (cleaned + "\n\n" + block) if cleaned else block
    path.write_text(final_txt, encoding="utf-8")
    return str(path)


def install_cli_mcp_configs(
    *,
    home_dir: str | Path | None = None,
    mcp_script: str | None = None,
    lib_path: str | None = None,
) -> dict[str, str]:
    """Configure `meshx` MCP server in Codex, Gemini CLI, and Claude Code user configs."""
    home = Path(home_dir) if home_dir else Path.home()
    script = mcp_script or _default_mcp_script()
    lib = _default_lib_path() if lib_path is None else lib_path
    entry = _build_mcp_entry(script, lib)
    return {
        "codex": _merge_codex_toml(home / ".codex" / "config.toml", entry),
        "gemini": _merge_json_mcp(home / ".gemini" / "settings.json", entry),
        "claude": _merge_json_mcp(home / ".claude.json", entry),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Configure MeshX MCP server for Codex CLI, Gemini CLI, and Claude Code."
    )
    parser.add_argument("--home", default=None, help="Override user HOME directory.")
    parser.add_argument("--mcp-script", default=None, help="Path to mcp_server.py.")
    parser.add_argument("--lib-path", default=None, help="Path to libmeshx_c.so.")
    args = parser.parse_args(argv)
    updated = install_cli_mcp_configs(
        home_dir=args.home,
        mcp_script=args.mcp_script,
        lib_path=args.lib_path,
    )
    print(json.dumps({"updated": updated}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
