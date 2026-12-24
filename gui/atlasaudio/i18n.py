"""Traducciones de la interfaz.

El texto del código está en español. ``tr("Perfiles")`` lo devuelve en el
idioma elegido; lo que no tenga traducción sale en español, así que una frase
que falte nunca rompe una ventana. El catálogo es el mismo que usa la CLI,
``<datos>/i18n/<idioma>.json`` = ``{"texto en español": "translation"}``, y el
idioma también: ``audio-profile lang`` (ui.language = es | en | auto, o la
variable ATLAS_LANG). Así la ventana y los textos que llegan de la CLI salen
siempre en el mismo idioma.

El idioma se fija una vez por ejecución (`setup()`, antes de importar los
módulos de ventanas): las tablas de etiquetas se traducen donde se definen y
un cambio de idioma se ve al volver a abrir la ventana.
"""
from __future__ import annotations

import json
import logging
import subprocess

log = logging.getLogger(__name__)

SOURCE = "es"
LANGUAGES = {"es": "Español", "en": "English"}
SETTINGS = ("es", "en", "auto")

# idioma en uso, lo configurado y sus traducciones (se fijan en setup())
_state: dict = {"language": SOURCE, "setting": SOURCE, "catalog": {}}


def load_catalog(path: str) -> dict[str, str]:
    """Las traducciones de `path` ({} si no se puede leer)."""
    if not path:
        return {}
    try:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
    except (OSError, ValueError) as e:
        log.warning("sin traducciones en %s: %s", path, e)
        return {}
    if not isinstance(data, dict):
        return {}
    return {k: v for k, v in data.items() if isinstance(k, str) and isinstance(v, str) and v}


def _ask_cli() -> dict:
    from . import backend  # aquí y no arriba: backend también usa tr()
    try:
        out = subprocess.run([backend.CLI, "lang", "status", "--json"], capture_output=True, text=True,
                             timeout=5, check=False).stdout
        data = json.loads(out)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        log.warning("no pude preguntar el idioma a la CLI: %s", e)
        return {}


def setup(info: dict | None = None) -> str:
    """Elige el idioma de esta ejecución (el de la CLI); devuelve el que se usa."""
    info = _ask_cli() if info is None else info
    lang = info.get("language") if info.get("language") in LANGUAGES else SOURCE
    _state["language"] = lang
    _state["setting"] = info.get("setting") if info.get("setting") in SETTINGS else SOURCE
    _state["catalog"] = load_catalog(info.get("catalog") or "") if lang != SOURCE else {}
    return lang


def language() -> str:
    return _state["language"]


def setting() -> str:
    """Lo configurado: es, en o auto."""
    return _state["setting"]


def tr(text: str) -> str:
    """`text` (en español) en el idioma en uso."""
    return _state["catalog"].get(text, text)


def N_(text: str) -> str:
    """Marca un texto para el catálogo sin traducirlo aquí: se traduce al usarlo, tr(x)."""
    return text
