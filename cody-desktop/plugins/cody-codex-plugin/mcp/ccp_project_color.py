"""Resolve the configured Codex Desktop project color for hook-observed sessions."""

import json
import os
from pathlib import Path
import threading
import time

from ccp_usage import checkout_identity, resolved_native_path


# Wire palette shared with the Cody display. Zero is the neutral gray fallback.
COLOR_IDS = {"black": 1, "blue": 2, "green": 3, "orange": 4, "pink": 5, "purple": 6,
             "red": 7, "yellow": 8, "cyan": 9, "teal": 10, "white": 11, "brown": 12}
MAX_SETTINGS_BYTES = 24 * 1024 * 1024
REFRESH_SECONDS = 2.0


# settings: Native project appearances, local project roots and explicit chat membership.
# sessions: Only the identities and working directories supplied by a genuine hook.
def observed_colors(settings: dict, sessions: dict[str, str]) -> dict[str, int]:
    projects = settings.get("local-projects", {})
    appearances = settings.get("project-appearances", {})
    assignments = settings.get("thread-project-assignments", {})
    without_project = settings.get("projectless-thread-ids", [])
    if not all(isinstance(value, dict) for value in (projects, appearances, assignments)):
        return {}
    if not isinstance(without_project, list):
        return {}
    roots: dict[str, set[str]] = {}
    for project_id, project in projects.items():
        if not isinstance(project, dict) or not isinstance(project.get("rootPaths"), list):
            continue
        for root in project["rootPaths"]:
            if isinstance(root, str) and os.path.isabs(root):
                roots.setdefault(checkout_identity(root), set()).add(project_id)

    result = {}
    for session, cwd in sessions.items():
        if session in without_project:
            continue
        if session in assignments:
            entry = assignments[session]
            if not isinstance(entry, dict) or entry.get("projectKind") != "local":
                continue
            project_id = entry.get("projectId")
        else:
            if not isinstance(cwd, str) or not os.path.isabs(cwd):
                continue
            directory = Path(checkout_identity(cwd))
            matches = next((roots[str(path)] for path in (directory, *directory.parents)
                            if str(path) in roots), set())
            if len(matches) != 1:
                continue
            project_id = next(iter(matches))
        if not isinstance(project_id, str) or project_id not in projects:
            continue
        entry = appearances.get(project_id)
        color = entry.get("color") if isinstance(entry, dict) else None
        if isinstance(color, str) and color in COLOR_IDS:
            result[session] = COLOR_IDS[color]
    return result


class NativeProjectColors:
    # home: The native Codex settings directory selected by the metadata owner.
    def __init__(self, home: Path):
        self.home = Path(home)
        self._next = 0.0
        self._signature = None
        self._sessions: dict[str, str] = {}
        self._colors: dict[str, int] = {}

    # sessions: Bounded hook-observed chat identities with matching working directories.
    # Returns a replacement mapping. Missing, ambiguous and unsupported colors stay gray.
    def read(self, sessions: dict[str, str]) -> dict[str, int]:
        now = time.monotonic()
        if sessions == self._sessions and now < self._next:
            return self._colors
        self._next = now + REFRESH_SECONDS
        try:
            path = resolved_native_path(self.home / ".codex-global-state.json")
            if not path.is_relative_to(self.home):
                raise ValueError("Settings resolved outside their owner")
            with path.open("rb") as stream:
                stat = os.fstat(stream.fileno())
                signature = (stat.st_ino, stat.st_size, stat.st_mtime_ns)
                if self._signature == signature and self._sessions == sessions:
                    return self._colors
                if stat.st_size > MAX_SETTINGS_BYTES:
                    raise ValueError("Settings exceed the reader limit")
                raw = stream.read(MAX_SETTINGS_BYTES + 1)
            if len(raw) != stat.st_size:
                raise ValueError("Settings changed during the read")
            data = json.loads(raw)
            colors = observed_colors(data, sessions) if isinstance(data, dict) else {}
        except (OSError, ValueError, RecursionError):
            signature, colors = None, {}
        self._sessions, self._signature, self._colors = sessions.copy(), signature, colors
        return colors


class ProjectColorSampler:
    # home: Directory containing the user's native Codex project preferences.
    def __init__(self, home: Path):
        self.reader = NativeProjectColors(home)
        self._lock = threading.Lock()
        self._sampling = False
        self._next = 0.0
        self._bound: dict[str, str] = {}
        self._colors: dict[str, int] = {}

    # sessions: Genuine session identities and their current checkout paths, copied by the activity owner.
    # Returns only already observed colors. Network handlers never wait on the Desktop settings file.
    def cached(self, sessions: dict[str, str]) -> dict[str, int]:
        with self._lock:
            if sessions and not self._sampling and (sessions != self._bound or time.monotonic() >= self._next):
                self._sampling = True
                try:
                    threading.Thread(target=self._sample, args=(sessions.copy(),),
                                     name="Cody project colors", daemon=True).start()
                except RuntimeError:
                    self._sampling = False
                    raise
            return {session: self._colors[session] for session, cwd in sessions.items()
                    if self._bound.get(session) == cwd and session in self._colors}

    # sessions: Immutable identity/path snapshot for this single background read.
    def _sample(self, sessions: dict[str, str]) -> None:
        colors = {}
        try:
            colors = self.reader.read(sessions)
        finally:
            with self._lock:
                self._bound, self._colors = sessions, colors
                self._next = time.monotonic() + REFRESH_SECONDS
                self._sampling = False
