# MAINTAINER_SKILLS.md

Agent maintainer skills and cumulative project experience have moved into the scoped `.agents/` directory so AI agents only load context relevant to the modules they touch:

- **Entry contract:** [`AGENTS.md`](AGENTS.md)
- **Maintainer workflow:** [`.agents/skills/agent-workflow.md`](.agents/skills/agent-workflow.md)
- **Scoped domain skills:**
  - [`.agents/skills/api-python-mcp.md`](.agents/skills/api-python-mcp.md) — `Project` facade, `c_api.h`, Python SDK, MCP server
  - [`.agents/skills/dagmc-fem-pipeline.md`](.agents/skills/dagmc-fem-pipeline.md) — OCCT geometry, imprinting, faceting, DAGMC `.h5m`, FEM `.exo`, Paramak & ParaStell
  - [`.agents/skills/qt-gui-layout.md`](.agents/skills/qt-gui-layout.md) — Qt6 Studio, dock sizing, theme tokens, PTY terminal, `AgentBridge`, headless tests
  - [`.agents/skills/ci-docs-packaging.md`](.agents/skills/ci-docs-packaging.md) — GitHub Actions CI, Sphinx `-W`, `pymoab` CI builds, `.deb` packaging
- **Experience ledger:** [`.agents/experience/INDEX.tsv`](.agents/experience/INDEX.tsv) and [`.agents/experience/README.md`](.agents/experience/README.md)
- **Verification runner:** [`tools/verify_change.py`](tools/verify_change.py)
