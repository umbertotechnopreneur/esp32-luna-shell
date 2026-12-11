"""Resolve the optional CCP peer used by legacy Companion tools."""

import os
from pathlib import Path


def external_peer_root():
    configured = os.environ.get("CODY_CCP_PLUGIN_ROOT")
    if not configured:
        raise RuntimeError("This Companion tool requires an external CCP plugin in CODY_CCP_PLUGIN_ROOT.")
    path = Path(configured).expanduser()
    if not path.is_absolute() or not (path / "mcp" / "ccp_server.py").is_file():
        raise RuntimeError("CODY_CCP_PLUGIN_ROOT must point to an external CCP plugin directory.")
    return path.resolve()
