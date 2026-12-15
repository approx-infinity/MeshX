// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QString>

namespace meshx::gui {

struct VsCodeLaunchConfig {
  QString workspace_dir;      // Empty => QDir::currentPath()
  QString bridge_socket;      // Live AgentBridge UNIX socket path (optional)
  QString mcp_script;         // Override path to python/meshx/mcp_server.py (optional)
  QString meshx_lib;          // Override path to libmeshx_c.so (optional)
  QString python_executable;  // Defaults to "python3"
  QString code_binary;        // Optional explicit executable path/name for tests
  QString extra_path;         // Optional bin dir prepended to PATH (e.g., meshx-gui-ctl)
  bool sync_cli_configs = false;  // Also sync ~/.codex/config.toml, ~/.gemini/settings.json, ~/.claude.json
  bool dry_run = false;       // Sync .vscode/mcp.json without spawning VS Code
};

struct VsCodeLaunchResult {
  bool ok = false;
  bool cli_configs_synced = false;
  QString workspace_dir;
  QString mcp_config_path;
  QString code_executable;
  QString error;
};

// Locate python/meshx/mcp_server.py walking up from workspace/app dirs, or "meshx-mcp".
QString resolve_mcp_server_script(const QString& start_dir = QString());

// Locate libmeshx_c.so walking up from app/workspace dirs (empty if not found).
QString resolve_meshx_lib(const QString& start_dir = QString());

// Find VS Code CLI executable ("code", "code-insiders", "codium") or resolve preferred override.
QString resolve_vscode_executable(const QString& preferred = QString());

// Idempotently merge the `meshx` stdio server into `<workspace>/.vscode/mcp.json` ("servers" schema).
bool sync_vscode_workspace_mcp(const QString& workspace_dir,
                               const QString& mcp_script,
                               const QString& meshx_lib,
                               const QString& bridge_socket,
                               QString* out_path = nullptr,
                               QString* out_err = nullptr,
                               const QString& python_exec = QStringLiteral("python3"));

// Sync global CLI/IDE configs (~/.codex/config.toml, ~/.gemini/settings.json, ~/.claude.json).
bool sync_cli_mcp_configs(const QString& mcp_script = QString(),
                          const QString& meshx_lib = QString(),
                          const QString& python_exec = QStringLiteral("python3"),
                          QString* out_err = nullptr);

// Sync workspace MCP config and launch VS Code in the configured working directory.
VsCodeLaunchResult launch_vscode_workspace(const VsCodeLaunchConfig& cfg);

}  // namespace meshx::gui
