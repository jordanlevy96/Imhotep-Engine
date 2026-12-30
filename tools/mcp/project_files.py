"""Filesystem boundaries shared by the local MCP tools."""

import json
import os
from pathlib import Path


def contained_path(root: Path, relative: str) -> Path:
    """Resolve a nonempty relative path under a configured root.

    Args:
        root: Existing root directory.
        relative: Relative path to resolve.

    Returns:
        The canonical contained path.

    Raises:
        ValueError: If the path is missing, absolute, or escapes the root.
    """
    root = root.resolve(strict=True)
    candidate = Path(relative)
    if not relative or candidate.is_absolute():
        raise ValueError("path must be nonempty and relative to its configured root")
    try:
        resolved = (root / candidate).resolve(strict=True)
        resolved.relative_to(root)
    except (OSError, RuntimeError, ValueError) as exc:
        raise ValueError("path is missing or escapes its configured root") from exc
    return resolved


def contained_scene(resource_root: Path, scene_path: str, game_root: Path | None = None) -> str:
    """Resolve a saved scene and return its path relative to the root it is in.

    Args:
        resource_root: The engine's res/.
        scene_path: Relative path, looked up in game_root first, as the game does.
        game_root: Folder of a game that has its own.

    Raises:
        ValueError: If it is not a YAML file inside one of the roots.
    """
    if game_root is not None and (game_root / scene_path).is_file():
        resource_root = game_root
    scene = contained_path(resource_root, scene_path)
    if not scene.is_file() or scene.suffix.lower() not in {".yaml", ".yml"}:
        raise ValueError("scene_path must be a saved YAML scene under the resource root")
    return scene.relative_to(resource_root).as_posix()


def contained_target(root: Path, relative: str) -> Path:
    """Resolve a file path under a root that may not exist yet; its parent directory must.

    Args:
        root: Existing root directory.
        relative: Relative path to resolve.

    Returns:
        The canonical contained path, which may name a file that does not exist.

    Raises:
        ValueError: If the parent is missing or the path is absolute or escapes the root.
    """
    candidate = Path(relative) if relative else Path()
    if not relative or candidate.is_absolute() or candidate.name in {"", ".", ".."}:
        raise ValueError("path must be a nonempty file path relative to its configured root")
    parent = contained_path(root, str(candidate.parent))
    if not parent.is_dir():
        raise ValueError("the parent directory must exist")
    target = parent / candidate.name
    if target.exists() or target.is_symlink():
        return contained_path(root, relative)
    return target


def list_resources(resource_root: Path, limit: int = 5000) -> str:
    """Return project resource paths as JSON, omitting hidden and escaping symlinks.

    Args:
        resource_root: Existing resource directory to enumerate.
        limit: Maximum number of paths to include.

    Returns:
        JSON with a ``resources`` list and a ``truncated`` flag.
    """
    resource_root = resource_root.resolve(strict=True)
    entries = []
    for current, dirs, files in os.walk(resource_root, followlinks=False):
        current_path = Path(current)
        dirs[:] = sorted(
            name for name in dirs
            if not name.startswith(".") and not (current_path / name).is_symlink()
        )
        for name in sorted(files):
            path = current_path / name
            try:
                resolved = path.resolve(strict=True)
                resolved.relative_to(resource_root)
                if not resolved.is_file() or name.startswith("."):
                    continue
            except (OSError, RuntimeError, ValueError):
                continue
            entries.append(resolved.relative_to(resource_root).as_posix())
            if len(entries) >= limit:
                return json.dumps({"resources": entries, "truncated": True}, indent=2)
    return json.dumps({"resources": entries, "truncated": False}, indent=2)
