"""Bounded client for the Editor-owned Unix socket: snapshots and live edits."""

import os
from pathlib import Path
import re
import socket
import stat
import time

MAX_HEADER_BYTES = 256
MAX_ERROR_BYTES = 512
MAX_IDENTITY_BYTES = 64
MAX_PATH_BYTES = 4096
MAX_SCENE_BYTES = 2 * 1024 * 1024
REQUEST_TIMEOUT_SECONDS = 4.0
MAX_REQUEST_BYTES = 512
MAX_OBJECT_NAME_BYTES = 256


class SnapshotError(ValueError):
    """A live Editor snapshot could not be read safely."""


def _validate_endpoint(endpoint: Path) -> None:
    if not endpoint.is_absolute() or endpoint != Path(os.path.normpath(endpoint)):
        raise SnapshotError("Live Editor socket path must be absolute and normalized.")
    try:
        resolved = endpoint.resolve(strict=True)
        if resolved != endpoint:
            raise SnapshotError("Live Editor socket path must not traverse symlinks.")
        parent = endpoint.parent
        parent_info = os.stat(parent, follow_symlinks=False)
        socket_info = os.stat(endpoint, follow_symlinks=False)
    except FileNotFoundError as exc:
        raise SnapshotError("Live Editor snapshot socket is unavailable; start the Editor with its explicit socket option.") from exc
    except OSError as exc:
        raise SnapshotError(f"Live Editor snapshot socket cannot be checked: {exc.strerror or exc}.") from exc
    if (not stat.S_ISDIR(parent_info.st_mode) or parent_info.st_uid != os.geteuid() or
            parent_info.st_mode & 0o077 or parent_info.st_mode & 0o700 != 0o700):
        raise SnapshotError("Live Editor socket directory must be owner-only and owned by this user.")
    if (not stat.S_ISSOCK(socket_info.st_mode) or socket_info.st_uid != os.geteuid() or
            socket_info.st_mode & 0o077):
        raise SnapshotError("Live Editor endpoint is not an owner-only socket owned by this user.")


def _recv_exact(connection: socket.socket, length: int, deadline: float) -> bytes:
    chunks = bytearray()
    while len(chunks) < length:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise SnapshotError("Live Editor snapshot request timed out.")
        connection.settimeout(remaining)
        try:
            chunk = connection.recv(min(length - len(chunks), 65536))
        except TimeoutError as exc:
            raise SnapshotError("Live Editor snapshot request timed out.") from exc
        except OSError as exc:
            raise SnapshotError(f"Live Editor stopped while sending its snapshot: {exc.strerror or exc}.") from exc
        if not chunk:
            raise SnapshotError("Live Editor snapshot bridge closed before the full response arrived.")
        chunks.extend(chunk)
    return bytes(chunks)


def _read_line(connection: socket.socket, deadline: float) -> bytes:
    line = bytearray()
    while len(line) <= MAX_HEADER_BYTES:
        char = _recv_exact(connection, 1, deadline)
        if char == b"\n":
            return bytes(line)
        line.extend(char)
    raise SnapshotError("Live Editor snapshot bridge returned an oversized response header.")


def _expect_eof(connection: socket.socket, deadline: float) -> None:
    remaining = deadline - time.monotonic()
    if remaining <= 0:
        raise SnapshotError("Live Editor snapshot request timed out.")
    connection.settimeout(remaining)
    try:
        extra = connection.recv(1)
    except TimeoutError as exc:
        raise SnapshotError("Live Editor snapshot request timed out waiting for response close.") from exc
    except OSError as exc:
        raise SnapshotError(f"Live Editor stopped before closing its snapshot response: {exc.strerror or exc}.") from exc
    if extra:
        raise SnapshotError("Live Editor snapshot bridge sent trailing response bytes.")


def inspect_editor_scene(endpoint: Path) -> dict:
    """Fetch the current authored-scene snapshot from the configured Editor socket.

    Args:
        endpoint: Absolute normalized path to the owner-only Editor socket.

    Returns:
        Snapshot metadata and authored YAML, including unsaved Editor state.

    Raises:
        SnapshotError: If the endpoint is unsafe, unavailable, times out, or returns an invalid response.
    """
    return _request(endpoint, b"snapshot\n")


def _edit_prefix(operation: str, document_identity: str, expected_revision: int) -> str:
    if (not isinstance(document_identity, str) or not document_identity or
            len(document_identity.encode("utf-8")) > MAX_IDENTITY_BYTES or
            any(char.isspace() or ord(char) < 0x20 or ord(char) == 0x7F for char in document_identity)):
        raise SnapshotError("document_identity must be the identity reported by inspect_editor_scene.")
    if isinstance(expected_revision, bool) or not isinstance(expected_revision, int) or not 0 <= expected_revision <= 0xFFFFFFFFFFFFFFFF:
        raise SnapshotError("expected_revision must be a nonnegative integer.")
    return f"edit/1 {operation} {document_identity} {expected_revision}"


def set_editor_position(endpoint: Path, document_identity: str, expected_revision: int,
                        object_name: str, x: float, y: float, z: float) -> dict:
    """Move one object in the live Editor's open scene; the edit is undoable there.

    Returns:
        The Editor snapshot after the edit, including its new revision.

    Raises:
        SnapshotError: If arguments are invalid, the Editor rejects the edit (for example a stale
            revision), or the socket request fails.
    """
    if (not isinstance(object_name, str) or not object_name or
            len(object_name.encode("utf-8")) > MAX_OBJECT_NAME_BYTES or
            any(ord(char) < 0x20 or ord(char) == 0x7F for char in object_name)):
        raise SnapshotError("object_name must be a one-line object name of at most 256 bytes.")
    coordinates = []
    for value in (x, y, z):
        if isinstance(value, bool) or not isinstance(value, (int, float)) or value != value or value in (float("inf"), float("-inf")):
            raise SnapshotError("position coordinates must be finite numbers.")
        coordinates.append(repr(float(value)))
    command = f"{_edit_prefix('set_position', document_identity, expected_revision)} {' '.join(coordinates)} {object_name}\n"
    return _edit_request(endpoint, command.encode("utf-8"))


def step_editor_history(endpoint: Path, document_identity: str, expected_revision: int, redo: bool) -> dict:
    """Undo (or redo) the newest edit in the live Editor, whoever made it.

    Returns:
        The Editor snapshot after the step, including its new revision.
    """
    command = f"{_edit_prefix('redo' if redo else 'undo', document_identity, expected_revision)}\n"
    return _edit_request(endpoint, command.encode("utf-8"))


def _edit_request(endpoint: Path, command: bytes) -> dict:
    try:
        return _request(endpoint, command)
    except SnapshotError as exc:
        if "timed out" in str(exc):
            # The Editor may have claimed the edit and still be applying it.
            raise SnapshotError("Live Editor edit timed out and may still have been applied; "
                                "call inspect_editor_scene to check the current revision before retrying.") from exc
        raise


def _request(endpoint: Path, command: bytes) -> dict:
    if len(command) > MAX_REQUEST_BYTES:
        raise SnapshotError("Live Editor request is too long.")
    if not hasattr(socket, "AF_UNIX") or not hasattr(os, "geteuid"):
        raise SnapshotError("Live Editor snapshots require Unix-domain socket support.")
    _validate_endpoint(endpoint)
    deadline = time.monotonic() + REQUEST_TIMEOUT_SECONDS
    try:
        connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    except OSError as exc:
        raise SnapshotError(f"Unix-domain sockets are unavailable: {exc.strerror or exc}.") from exc
    try:
        remaining = deadline - time.monotonic()
        connection.settimeout(remaining)
        try:
            connection.connect(str(endpoint))
        except FileNotFoundError as exc:
            raise SnapshotError("Live Editor snapshot socket is unavailable; the Editor may be stopped.") from exc
        except (ConnectionRefusedError, TimeoutError) as exc:
            raise SnapshotError("Live Editor is stopped or not accepting snapshot requests.") from exc
        except OSError as exc:
            raise SnapshotError(f"Could not connect to the live Editor snapshot socket: {exc.strerror or exc}.") from exc
        connection.sendall(command)
        connection.shutdown(socket.SHUT_WR)
        header = _read_line(connection, deadline).decode("ascii", errors="strict")
        if header.startswith("IMHOTEP_SNAPSHOT/1 ERROR "):
            match = re.fullmatch(r"IMHOTEP_SNAPSHOT/1 ERROR (\d+)", header)
            if not match:
                raise SnapshotError("Live Editor snapshot bridge returned a malformed error header.")
            error_length = int(match.group(1))
            if error_length > MAX_ERROR_BYTES:
                raise SnapshotError("Live Editor snapshot bridge returned an oversized error.")
            error_bytes = _recv_exact(connection, error_length, deadline)
            _expect_eof(connection, deadline)
            try:
                error = error_bytes.decode("utf-8")
            except UnicodeDecodeError as exc:
                raise SnapshotError("Live Editor snapshot bridge returned non-UTF-8 error text.") from exc
            raise SnapshotError(f"Live Editor could not complete the request: {error}")

        match = re.fullmatch(r"IMHOTEP_SNAPSHOT/1 OK (\d+) (\d+) ([01]) (\d+) (\d+)", header)
        if not match:
            raise SnapshotError("Live Editor snapshot bridge returned a malformed response header.")
        identity_length, revision, dirty, path_length, scene_length = map(int, match.groups())
        if (identity_length < 1 or identity_length > MAX_IDENTITY_BYTES or revision > 0xFFFFFFFFFFFFFFFF or
                path_length > MAX_PATH_BYTES or
                scene_length > MAX_SCENE_BYTES):
            raise SnapshotError("Live Editor snapshot bridge response exceeds configured size limits.")
        identity = _recv_exact(connection, identity_length, deadline).decode("utf-8", errors="strict")
        scene_path = _recv_exact(connection, path_length, deadline).decode("utf-8", errors="strict")
        scene_yaml = _recv_exact(connection, scene_length, deadline).decode("utf-8", errors="strict")
        _expect_eof(connection, deadline)
        return {
            "source": "live_editor_authored_snapshot",
            "saved_file": False,
            "document_identity": identity,
            "revision": revision,
            "dirty": dirty == 1,
            "scene_path": scene_path,
            "scene_yaml": scene_yaml,
        }
    except UnicodeDecodeError as exc:
        raise SnapshotError("Live Editor snapshot bridge returned non-UTF-8 response data.") from exc
    except TimeoutError as exc:
        raise SnapshotError("Live Editor snapshot request timed out.") from exc
    except OSError as exc:
        raise SnapshotError(f"Live Editor snapshot connection failed: {exc.strerror or exc}.") from exc
    finally:
        connection.close()
