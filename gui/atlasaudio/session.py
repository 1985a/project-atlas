"""Pantalla de la sesión gráfica actual, para abrir ventanas desde un servicio de systemd.

El icono de la bandeja puede arrancar antes de que el escritorio pase su pantalla a
systemd, o seguir vivo al cambiar de escritorio: su propio entorno no es de fiar.
"""
from __future__ import annotations

import os
import socket
import subprocess
from pathlib import Path

DISPLAY_KEYS = ("WAYLAND_DISPLAY", "DISPLAY", "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE")
MAX_SCREENS = 10


def _systemd_env() -> dict[str, str]:
    try:
        out = subprocess.run(["systemctl", "--user", "show-environment"], capture_output=True, text=True,
                             timeout=3, check=False).stdout
    except (OSError, subprocess.TimeoutExpired):
        return {}
    pairs = (line.split("=", 1) for line in out.splitlines() if "=" in line)
    return {k: v for k, v in pairs if k in DISPLAY_KEYS and v}


def _answers(path: Path) -> bool:
    with socket.socket(socket.AF_UNIX) as s:
        s.settimeout(1)
        try:
            s.connect(str(path))
        except OSError:
            return False
    return True


def graphical_env(own: dict[str, str] | None = None) -> dict[str, str]:
    """Copia del entorno con la pantalla que responde ahora (sin WAYLAND_DISPLAY si no hay ninguna)."""
    own = dict(os.environ if own is None else own)
    env = {**own, **_systemd_env()}
    run_dir = Path(own.get("XDG_RUNTIME_DIR") or f"/run/user/{os.getuid()}")
    names = [env.pop("WAYLAND_DISPLAY", ""), own.get("WAYLAND_DISPLAY", ""),
             *(f"wayland-{i}" for i in range(MAX_SCREENS))]
    for name in names:
        if name and _answers(run_dir / name):
            env["WAYLAND_DISPLAY"] = name
            break
    return env
