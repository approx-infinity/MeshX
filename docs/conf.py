# SPDX-License-Identifier: BSD-3-Clause
"""Sphinx configuration for MeshX documentation."""

from __future__ import annotations

from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "python"))

project = "MeshX"
copyright = "2026, MeshX Contributors (BSD-3-Clause)"
author = "MeshX Contributors"
release = "0.1.0"
version = "0.1.0"

extensions = [
    "sphinx.ext.autodoc",
    "sphinx.ext.napoleon",
    "sphinx.ext.viewcode",
    "sphinx.ext.intersphinx",
    "sphinx_copybutton",
    "myst_nb",
    "sphinx_rtd_theme",
]

nb_execution_mode = "force"
nb_execution_in_temp = True
nb_execution_timeout = 600
nb_execution_show_tb = True

templates_path = ["_templates"]
exclude_patterns = [
    "_build",
    "_generated/**",
    "Thumbs.db",
    ".DS_Store",
    "adr/**",
    "agrox_audit.md",
    "spike_report.md",
    "user_guide.md",
    "versions.md",
    "dagmc_format.md",
]

source_suffix = ".rst"
master_doc = "index"

html_theme = "sphinx_rtd_theme"
html_title = "MeshX Documentation"
html_logo = "_static/meshx-sidebar.svg"
html_favicon = "_static/meshx.svg"
html_static_path = ["_static"]
html_css_files = ["docs.css"]

html_theme_options = {
    "logo_only": True,
    "prev_next_buttons_location": "bottom",
    "style_external_links": False,
    "style_nav_header_background": "#343131",
    "collapse_navigation": True,
    "sticky_navigation": True,
    "navigation_depth": 3,
    "includehidden": True,
    "titles_only": False,
}

html_context = {
    "display_github": True,
    "github_user": "approx-infinity",
    "github_repo": "MeshX",
    "github_version": "gui",
    "conf_py_path": "/docs/",
}

autodoc_member_order = "bysource"
autodoc_typehints = "description"
napoleon_google_docstring = True
napoleon_numpy_docstring = True

intersphinx_mapping = {
    "python": ("https://docs.python.org/3", None),
}
