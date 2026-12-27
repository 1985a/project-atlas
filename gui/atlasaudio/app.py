"""Atlas Audio · interfaz GTK4 + libadwaita (Wayland).

Centro de control de audio al estilo de los paneles de las tarjetas de
sonido (efectos, ecualizador, altavoces, mezclador, perfiles) más todo lo de
Project Atlas: salud por niveles, recuperación escalonada, protección al
suspender, Hardware DB y diagnóstico.
"""
from __future__ import annotations

import contextlib
import os
import sys
from typing import ClassVar

os.environ.setdefault("GDK_BACKEND", "wayland")

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
# gi.require_version() debe ir antes de importar gi.repository (por eso E402)
from gi.repository import Adw, Gdk, Gio, GLib, Gtk, Pango  # noqa: E402

from . import APP_ID, __version__  # noqa: E402

LOGO_ICON = "org.atlas.AudioControl"   # gui/data/org.atlas.AudioControl.svg
from . import backend as be  # noqa: E402
from . import i18n  # noqa: E402
from .i18n import tr  # noqa: E402
from .widgets import EqCurve, Meter, SpeakerMap  # noqa: E402

REFRESH_MS = 4000

CSS = """
window.atlas { background-color: #0e1014; color: #e8ecf1; }
.atlas headerbar { background-color: #12151a; box-shadow: inset 0 -1px #252b34; }
.sidebar { background-color: #101318; border-right: 1px solid #252b34; }
.sidebar row { border-radius: 8px; padding: 10px 12px; margin: 2px 6px; color: #b4bdc9; }
.sidebar row:selected { background-color: #1e1a20; color: #e8ecf1; font-weight: 600; }
.sidebar row:selected image { color: #ff4d6d; }
.side-title { color: #6b7482; font-size: 11px; font-weight: 600; letter-spacing: 1px; margin: 14px 18px 4px 18px; }
.panel { background-color: #161a20; border: 1px solid #252b34; border-radius: 14px; padding: 16px 18px; }
.tile { background-color: #161a20; border: 1px solid #252b34; border-radius: 12px; padding: 12px 14px; }
.tile.ok { border-color: #1f4a39; } .tile.warn { border-color: #5a4524; } .tile.fail { border-color: #6a2a2f; }
.tile-title { color: #9aa4b2; font-size: 12px; }
.tile-value { font-family: "JetBrains Mono", monospace; font-weight: 600; font-size: 22px; }
.tile-sub { color: #8b95a3; font-size: 11px; }
.mono { font-family: "JetBrains Mono", "DejaVu Sans Mono", monospace; }
.section-title { font-size: 14px; font-weight: 600; color: #c7cfda; }
.page-title { font-size: 22px; font-weight: 700; }
.dim { color: #9aa4b2; } .small { font-size: 11px; }
.pill { background-color: #1f252e; color: #c7cfda; border-radius: 999px; padding: 3px 10px;
        font-family: "JetBrains Mono", monospace; font-size: 12px; }
.pill.ok { background-color: #15241d; color: #7ff0bd; }
.pill.warn { background-color: #2a2116; color: #ffc77a; }
.pill.fail { background-color: #2a1717; color: #ff9b9b; }
.pill.accent { background-color: #2a141a; color: #ff8fa3; }
.pill.unknown { background-color: #1f252e; color: #9aa4b2; }
.icon-ok { color: #3ddc97; } .icon-warn { color: #ffc77a; } .icon-fail { color: #ff8a8a; }
.icon-unknown { color: #6aa8ff; }
.profile-card { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 14px; padding: 14px; }
.profile-card.current { border-color: #2f8f66; background-color: #13201b;
                        background-image: linear-gradient(160deg, rgba(61, 220, 151, 0.12), rgba(61, 220, 151, 0) 60%);
                        box-shadow: 0 0 0 1px rgba(61, 220, 151, 0.18), 0 6px 18px rgba(61, 220, 151, 0.08); }
.profile-card.current .profile-name { color: #7ff0bd; }
.profile-card.current .pill { background-color: rgba(61, 220, 151, 0.12); color: #9ff5cf; }
.profile-card.current .pill.ok { background-color: #3ddc97; color: #0b1d15; font-weight: 700; }
button.applied, button.applied:disabled { background-color: rgba(61, 220, 151, 0.18); color: #7ff0bd;
                                          font-weight: 700; filter: none; opacity: 1; }
.chip.current { background-color: rgba(61, 220, 151, 0.13); border-color: #3ddc97; color: #9ff5cf; }
.chip.current image { color: #3ddc97; }
.profile-name { font-weight: 700; font-size: 15px; }
.profile-icon { color: #ff8fa3; }
.fx-card { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 14px; padding: 14px 16px; }
.fx-card.on { border-color: #ff4d6d; }
.fx-name { font-weight: 700; font-size: 15px; }
.fx-value { font-family: "JetBrains Mono", monospace; font-size: 20px; font-weight: 600; color: #ff8fa3; }
.eq-band { font-family: "JetBrains Mono", monospace; font-size: 11px; color: #9aa4b2; }
.eq-db { font-family: "JetBrains Mono", monospace; font-size: 11px; color: #ff8fa3; }
.statusbar { background-color: #101318; border-top: 1px solid #252b34; padding: 6px 16px; color: #8b95a3;
             font-size: 12px; }
.check-row { padding: 10px 4px; border-bottom: 1px solid #222831; }
.fix { background-color: #0e1014; border: 1px solid #252b34; border-radius: 8px; padding: 6px 10px;
       font-family: "JetBrains Mono", monospace; font-size: 12px; }
.log { background-color: #0b0d10; border: 1px solid #252b34; border-radius: 10px; }
.log text { background-color: #0b0d10; color: #c7cfda; }
.hero { background: linear-gradient(135deg, #2a141a 0%, #161a20 60%); border: 1px solid #3a2028;
        border-radius: 16px; padding: 18px 20px; }
.hero-title { font-size: 20px; font-weight: 700; }
.big-button { padding: 10px 18px; font-weight: 600; }
scale.accent trough highlight { background-color: #ff4d6d; }
scale.eq trough { min-width: 6px; }
scale.eq trough highlight { background-color: #ff4d6d; }
.warnbox { background-color: #2a2116; color: #ffd9a3; border-radius: 10px; padding: 10px 12px; }

/* --- estética moderna: insignias con icono, transiciones, tarjetas con tinte de estado --- */
.badge { border-radius: 11px; background-color: #1f252e; color: #9aa4b2; }
.badge.small-badge { border-radius: 8px; }
.badge.big { border-radius: 20px; }
.badge.ok { background-color: rgba(61, 220, 151, 0.13); color: #3ddc97; }
.badge.warn { background-color: rgba(255, 199, 122, 0.13); color: #ffc77a; }
.badge.fail { background-color: rgba(255, 107, 107, 0.15); color: #ff8a8a; }
.badge.unknown { background-color: rgba(106, 168, 255, 0.12); color: #6aa8ff; }
.badge.accent { background-color: rgba(255, 77, 109, 0.14); color: #ff8fa3; }
.badge.violet { background-color: rgba(167, 139, 250, 0.14); color: #c4b5fd; }
.badge.cyan { background-color: rgba(56, 189, 248, 0.13); color: #7dd3fc; }
.tile, .panel, .profile-card, .fx-card, .hero, .badge, .pill {
    transition: border-color 250ms ease, background-color 250ms ease, color 250ms ease; }
.tile:hover { background-color: #1a1f26; }
.profile-card:hover, .fx-card:hover { background-color: #1f252e; }
.tile.ok { background-image: linear-gradient(160deg, rgba(61, 220, 151, 0.07), rgba(61, 220, 151, 0) 55%); }
.tile.warn { background-image: linear-gradient(160deg, rgba(255, 199, 122, 0.07), rgba(255, 199, 122, 0) 55%); }
.tile.fail { background-image: linear-gradient(160deg, rgba(255, 107, 107, 0.09), rgba(255, 107, 107, 0) 55%); }
.tile-state { font-weight: 700; font-size: 15px; }
.tile-state.ok { color: #7ff0bd; } .tile-state.warn { color: #ffc77a; } .tile-state.fail { color: #ff9b9b; }
.tile-state.unknown { color: #9fc4ff; }
.pill image { margin-right: 2px; }
.hero.ok { background: linear-gradient(135deg, #10261d 0%, #161a20 62%); border-color: #1f4a39; }
.hero.fail { background: linear-gradient(135deg, #2e1416 0%, #161a20 62%); border-color: #6a2a2f; }
.section-icon { color: #ff8fa3; }
.chip { border-radius: 999px; padding: 8px 16px; background-color: #1b2028; border: 1px solid #2c333e;
        font-weight: 600; }
.chip:hover { background-color: #232a34; border-color: #ff4d6d; }
.chip image { color: #ff8fa3; }
.sidebar row { transition: background-color 200ms ease, color 200ms ease; }
.sidebar row:hover { background-color: #171b21; }
.sidebar row:selected { box-shadow: inset 3px 0 #ff4d6d; }
.brand { font-size: 15px; font-weight: 800; letter-spacing: 0.5px; }
.brand-sub { font-size: 10px; color: #8b95a3; letter-spacing: 0.5px; }
.atlas headerbar { background-image: linear-gradient(180deg, #151920, #12151a);
                   box-shadow: inset 0 -1px #252b34, inset 0 -2px rgba(255, 77, 109, 0.06); }
.title-chip { background-color: #1b2028; border: 1px solid #2c333e; border-radius: 999px; padding: 3px 12px 3px 8px;
              color: #c7cfda; font-size: 12px; }
.title-chip image { color: #ff8fa3; }
.pill.accent image { color: #ff8fa3; }
.mode-switch button { padding: 4px 12px; }
.mode-switch button:checked { background-color: rgba(255, 77, 109, 0.22); color: #ffc2cd; }
.active-tag { color: #3ddc97; font-size: 11px; font-weight: 700; letter-spacing: 1px; }
/* insignias de la barra de título: punto de color con icono + texto */
.hb-chip { border-radius: 999px; padding: 3px 12px 3px 4px; font-size: 12px; font-weight: 600;
           background-color: #1b2028; border: 1px solid #2c333e; color: #c7cfda; }
.hb-dot { border-radius: 999px; background-color: #2c333e; color: #c7cfda; }
.hb-chip.ok { background-color: rgba(61, 220, 151, 0.09); border-color: rgba(61, 220, 151, 0.32); color: #7ff0bd; }
.hb-chip.ok .hb-dot { background-color: #3ddc97; color: #0b1d15; }
.hb-chip.warn { background-color: rgba(255, 199, 122, 0.09); border-color: rgba(255, 199, 122, 0.32);
                color: #ffd9a3; }
.hb-chip.warn .hb-dot { background-color: #ffc77a; color: #2a1c08; }
.hb-chip.fail { background-color: rgba(255, 107, 107, 0.12); border-color: rgba(255, 107, 107, 0.45);
                color: #ffb3b3; }
.hb-chip.fail .hb-dot { background-color: #ff6b6b; color: #2a0b0b; }
.hb-chip.unknown .hb-dot { background-color: #6aa8ff; color: #0b1626; }
.hb-chip.accent { background-color: rgba(255, 77, 109, 0.09); border-color: rgba(255, 77, 109, 0.32);
                  color: #ffc2cd; }
.hb-chip.accent .hb-dot { background-color: #ff4d6d; color: #1a0709; }
.hb-chip.profile { background-color: rgba(61, 220, 151, 0.09); border-color: rgba(61, 220, 151, 0.32);
                   color: #9ff5cf; }
.hb-chip.profile .hb-dot { background-color: #3ddc97; color: #0b1d15; }
"""
CSS_ACCENT_OLD = "@define-color accent_bg_color #ff4d6d; @define-color accent_color #ff8fa3; " \
                 "@define-color accent_fg_color #1a0709;"
CSS_ACCENT_VARS = ":root { --accent-bg-color: #ff4d6d; --accent-color: #ff8fa3; --accent-fg-color: #1a0709; }"

LEVEL_ICON = {"ok": "atlas-ok-symbolic", "warn": "atlas-warn-symbolic",
              "fail": "atlas-fail-symbolic", "unknown": "atlas-unknown-symbolic"}
LEVELS = ("ok", "warn", "fail", "unknown")
CATEGORIES = [("juegos", tr("Juegos")), ("multimedia", tr("Vídeo y navegación")), ("musica", tr("Música")),
              ("comunicacion", tr("Comunicación")), ("sistema", tr("Sistema"))]


# --- utilidades ---------------------------------------------------------------
LANG_NAMES = {"es": "Español", "en": "English", "auto": tr("Automático (el del sistema)")}


def reopen(page: str = "home"):
    """Vuelve a abrir la ventana (p. ej. tras cambiar el idioma) en la misma página."""
    os.execv(sys.executable, [sys.executable, sys.argv[0], "--page", page])


def lbl(text="", css=(), xalign=0.0, **kw) -> Gtk.Label:
    return Gtk.Label(label=text, xalign=xalign, css_classes=list(css), **kw)


def clear(box: Gtk.Widget):
    # si el foco está dentro de lo que se borra, se suelta: si no, GTK lo pasa a la barra lateral
    # y la fila que lo recibe cambia de página
    root = box.get_root()
    focus = root.get_focus() if root else None
    if focus is not None and (focus is box or focus.is_ancestor(box)):
        root.set_focus(None)
    child = box.get_first_child()
    while child:
        nxt = child.get_next_sibling()
        box.remove(child)
        child = nxt


def panel(title: str | None = None, spacing=12, subtitle: str | None = None, icon_name: str | None = None) -> Gtk.Box:
    b = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=spacing, css_classes=["panel"])
    if title and icon_name:
        row = Gtk.Box(spacing=8)
        row.append(icon(icon_name, 16, ["section-icon"]))
        row.append(lbl(title, ["section-title"]))
        b.append(row)
    elif title:
        b.append(lbl(title, ["section-title"]))
    if subtitle:
        b.append(lbl(subtitle, ["dim", "small"], wrap=True))
    return b


def page_box() -> Gtk.Box:
    return Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16, margin_top=20, margin_bottom=24,
                   margin_start=24, margin_end=24)


def scrolled(child) -> Gtk.ScrolledWindow:
    sw = Gtk.ScrolledWindow(hscrollbar_policy=Gtk.PolicyType.NEVER, vexpand=True)
    sw.set_child(child)
    return sw


def page_header(title: str, subtitle: str, icon_name: str | None = None) -> Gtk.Box:
    col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True, valign=Gtk.Align.CENTER)
    col.append(lbl(title, ["page-title"]))
    col.append(lbl(subtitle, ["dim"], wrap=True))
    if not icon_name:
        return col
    b = Gtk.Box(spacing=14)
    b.append(badge(icon_name, "accent", 22))
    b.append(col)
    return b


def pill(text, kind="") -> Gtk.Label:
    return lbl(text, ["pill"] + ([kind] if kind else []))


def icon(name, size=16, css=()):
    im = Gtk.Image.new_from_icon_name(name)
    im.set_pixel_size(size)
    for c in css:
        im.add_css_class(c)
    return im


def badge(icon_name, kind="", size=20, extra=()) -> Gtk.Box:
    """Icono dentro de un cuadro redondeado con el color de su estado."""
    b = Gtk.Box(css_classes=["badge"] + ([kind] if kind else []) + list(extra), valign=Gtk.Align.CENTER,
                halign=Gtk.Align.CENTER)
    side = 68 if "big" in extra else (28 if "small-badge" in extra else 38)
    im = icon(icon_name, size)
    im.set_size_request(side, side)   # el icono queda centrado en un cuadro fijo
    b.append(im)
    b.img = im
    return b


def set_badge(b, icon_name=None, kind=None):
    if icon_name:
        b.img.set_from_icon_name(icon_name)
    if kind is not None:
        for k in (*LEVELS, "accent", "violet", "cyan"):
            b.remove_css_class(k)
        if kind:
            b.add_css_class(kind)


def hb_chip(icon_name, text, kind="") -> Gtk.Box:
    """Insignia de la barra de título: icono en un punto de color + texto."""
    b = Gtk.Box(spacing=7, css_classes=["hb-chip"] + ([kind] if kind else []), valign=Gtk.Align.CENTER)
    dot = Gtk.Box(css_classes=["hb-dot"], valign=Gtk.Align.CENTER)
    b.img = icon(icon_name, 11)
    b.img.set_size_request(20, 20)
    dot.append(b.img)
    b.append(dot)
    b.txt = lbl(text)
    b.append(b.txt)
    return b


def set_hb_chip(b, icon_name=None, text=None, kind=None):
    if icon_name:
        b.img.set_from_icon_name(icon_name)
    if text is not None:
        b.txt.set_label(text)
    if kind is not None:
        b.set_css_classes(["hb-chip"] + ([kind] if kind else []))


def info_tile(title, icon_name, kind="accent"):
    """Tarjeta de dato con insignia: devuelve (caja, valor, subtítulo, insignia)."""
    t = Gtk.Box(spacing=12, css_classes=["tile"])
    bd = badge(icon_name, kind, 20)
    t.append(bd)
    col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True)
    col.append(lbl(title, ["tile-title"]))
    v = lbl("—", ["tile-value"], ellipsize=Pango.EllipsizeMode.END)
    col.append(v)
    s = lbl("", ["tile-sub"], ellipsize=Pango.EllipsizeMode.END)
    col.append(s)
    t.append(col)
    return t, v, s, bd


def short_dev(desc: str) -> str:
    """'CA0132 Sound Core3D [Sound Blaster ...] (SB1570 ...) Analog Surround 5.1' -> legible."""
    if "[" in desc and "]" in desc:
        head = desc.split("[", maxsplit=1)[0].strip()
        tail = desc.rsplit(")", 1)[-1].strip() if ")" in desc else ""
        return f"{head} · {tail}" if tail else head
    return desc


def xover_hz(v: int) -> int:
    """Crossover de la Sound Blaster Z (driver ca0132): valor v = (v+1) x 10 Hz."""
    return (int(v) + 1) * 10


# nombre real de cada tarjeta (Hardware DB o driver): descripción de PipeWire -> nombre
_CARD_NAMES: dict[str, str] = {}


def set_card_names(devs):
    """Guarda el nombre real de las tarjetas que lo tienen (audio-profile devices → display_name)."""
    _CARD_NAMES.clear()
    for d in devs or []:
        desc, name = d.get("description") or "", d.get("display_name") or ""
        if desc and name and name != desc:
            _CARD_NAMES[desc] = name


def dev_name(desc: str) -> str:
    """'CA0132 Sound Core3D [...] (...) Analog Surround 5.1' -> 'Creative Sound Blaster Z · Analog Surround 5.1'.

    Si no se conoce el nombre real de la tarjeta, se muestra como hasta ahora (short_dev).
    """
    for card, name in _CARD_NAMES.items():
        if desc.startswith(card):
            rest = desc[len(card):].strip()
            return f"{name} · {rest}" if rest else name
    return short_dev(desc)


def with_card_names(text: str) -> str:
    """Cambia en un texto de la CLI la descripción técnica de cada tarjeta por su nombre real."""
    for card, name in _CARD_NAMES.items():
        text = text.replace(card, name)
    return text


class Debounce:
    """Agrupa cambios rápidos de deslizadores en una sola acción."""

    def __init__(self, ms, fn):
        self.ms, self.fn, self.src, self.args = ms, fn, 0, None

    def __call__(self, *args):
        self.args = args
        if self.src:
            GLib.source_remove(self.src)
        self.src = GLib.timeout_add(self.ms, self._fire)

    def _fire(self):
        self.src = 0
        be.run_async(self.fn, lambda *_: None, *self.args)
        return False


def dsp_map(state) -> dict:
    return {c["name"]: c for c in (state or {}).get("controls", [])}


def ctl_int(c) -> int:
    try:
        return int(str(c["values"]).split(",")[0])
    except (KeyError, ValueError, IndexError):
        return 0


def ctl_on(c) -> bool:
    return str(c.get("values", "")).split(",")[0] == "on"


def ctl_enum(c) -> int:
    return ctl_int(c)


# --- Inicio -------------------------------------------------------------------

class LevelTile(Gtk.Box):
    """Nivel de salud: icono de la categoría + estado con su propio icono."""

    def __init__(self, title, icon_name):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=10, css_classes=["tile"], hexpand=True)
        top = Gtk.Box(spacing=12)
        self.badge = badge(icon_name, "unknown", 20)
        top.append(self.badge)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1, hexpand=True, valign=Gtk.Align.CENTER)
        col.append(lbl(title, ["tile-title"]))
        self.state_txt = lbl("…", ["tile-state", "unknown"])
        col.append(self.state_txt)
        top.append(col)
        self.img = icon(LEVEL_ICON["unknown"], 18, ["icon-unknown"])
        self.img.set_valign(Gtk.Align.START)
        top.append(self.img)
        self.append(top)
        self.detail = lbl("", ["tile-sub"], wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR, lines=3,
                          ellipsize=Pango.EllipsizeMode.END)
        self.append(self.detail)

    def set(self, level, text, detail):
        for k in LEVELS:
            self.remove_css_class(k)
        self.add_css_class(level if level != "unknown" else "tile")
        set_badge(self.badge, kind=level)
        self.img.set_from_icon_name(LEVEL_ICON.get(level, LEVEL_ICON["unknown"]))
        self.img.set_css_classes([f"icon-{level}"])
        self.state_txt.set_label(text)
        self.state_txt.set_css_classes(["tile-state", level])
        self.detail.set_label(with_card_names(detail))


class DeviceCard(Gtk.Box):
    """Salida o entrada por defecto con volumen y mute."""

    def __init__(self, win, kind):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=10, css_classes=["panel"], hexpand=True)
        self.win, self.kind, self.name, self._upd = win, kind, None, False
        head = Gtk.Box(spacing=10)
        self.lead = Gtk.Box(valign=Gtk.Align.CENTER)
        self.lead.append(device_icon_widget("alsa_", "", kind, 34))
        self._lead_for = None
        head.append(self.lead)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(tr("Salida") if kind == "sink" else tr("Entrada"), ["tile-title"]))
        self.dev = lbl("—", ["section-title"], ellipsize=Pango.EllipsizeMode.END)
        col.append(self.dev)
        head.append(col)
        self.mute = Gtk.ToggleButton(icon_name="audio-volume-muted-symbolic", valign=Gtk.Align.CENTER,
                                     tooltip_text=tr("Silenciar"))
        self.mute.connect("toggled", self._muted)
        head.append(self.mute)
        if kind == "sink":
            tone = Gtk.Button(icon_name="media-playback-start-symbolic", valign=Gtk.Align.CENTER,
                              tooltip_text=tr("Tono de prueba"))
            tone.connect("clicked", lambda *_: win.test_tone())
            head.append(tone)
        self.append(head)
        row = Gtk.Box(spacing=10)
        self.scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 150, 1)
        self.scale.set_hexpand(True)
        self.scale.add_css_class("accent")
        self.scale.add_mark(100, Gtk.PositionType.BOTTOM, None)
        self.scale.set_draw_value(False)
        self._deb = Debounce(80, be.set_volume)
        self.scale.connect("value-changed", self._vol)
        row.append(self.scale)
        self.val = lbl("—", ["tile-value"], width_chars=5, xalign=1)
        row.append(self.val)
        self.append(row)

    def update(self, node):
        self._upd = True
        if node:
            self.name = node["name"]
            if self._lead_for != self.name:
                self._lead_for = self.name
                clear(self.lead)
                self.lead.append(device_icon_widget(self.name, node["description"], self.kind, 34))
            self.dev.set_label(dev_name(node["description"]))
            self.dev.set_tooltip_text(node["description"])
            v = max(0, node.get("volume_percent", 0))
            if not self.scale.has_css_class("dragging"):
                self.scale.set_value(round(v))
            self.val.set_label(f"{v:.0f}%")
            self.mute.set_active(bool(node.get("mute")))
        else:
            self.dev.set_label(tr("sin dispositivo"))
        self._upd = False

    def _vol(self, s):
        self.val.set_label(f"{s.get_value():.0f}%")
        if not self._upd and self.name:
            self._deb(self.kind, self.name, int(s.get_value()))

    def _muted(self, b):
        if not self._upd and self.name:
            be.run_async(be.set_mute, lambda *_: None, self.kind, self.name, b.get_active())


class HomePage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        box = page_box()

        hero = Gtk.Box(spacing=18, css_classes=["hero"])
        self.hero = hero
        self.hero_badge = badge("atlas-acoustic-symbolic", "unknown", 34, ["big"])
        hero.append(self.hero_badge)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6, hexpand=True)
        self.hero_title = lbl(tr("Comprobando el audio…"), ["hero-title"])
        col.append(self.hero_title)
        self.hero_sub = lbl("", ["dim"], wrap=True)
        col.append(self.hero_sub)
        self.meter = Meter()
        self.meter.set_margin_top(6)
        col.append(self.meter)
        hero.append(col)
        btns = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, valign=Gtk.Align.CENTER)
        b = Gtk.Button(css_classes=["big-button"])
        b.set_child(Adw.ButtonContent(icon_name="atlas-diag-symbolic", label=tr("Comprobar ahora")))
        b.connect("clicked", lambda *_: win.refresh(probe=True))
        btns.append(b)
        self.fix_btn = Gtk.Button(css_classes=["big-button", "suggested-action"])
        self.fix_btn.set_child(Adw.ButtonContent(icon_name="atlas-recover-symbolic", label=tr("Recuperar audio")))
        self.fix_btn.connect("clicked", lambda *_: win.go("recover", run=True))
        btns.append(self.fix_btn)
        hero.append(btns)
        box.append(hero)

        grid = Gtk.Grid(column_spacing=12, row_spacing=12, column_homogeneous=True)
        self.tiles = [LevelTile(t, f"atlas-{i}-symbolic") for t, i in (
            (tr("Servicios"), "services"), (tr("Conexión"), "connection"), (tr("Hardware"), "hardware"),
            (tr("Acústica"), "acoustic"))]
        for i, t in enumerate(self.tiles):
            grid.attach(t, i, 0, 1, 1)
        box.append(grid)

        devs = Gtk.Box(spacing=12, homogeneous=True)
        self.sink = DeviceCard(win, "sink")
        self.source = DeviceCard(win, "source")
        devs.append(self.sink)
        devs.append(self.source)
        box.append(devs)

        info = Gtk.Box(spacing=12, homogeneous=True)
        self.clock, self.clock_v, self.clock_s, _ = info_tile(tr("Reloj de PipeWire"), "atlas-latency-symbolic", "cyan")
        info.append(self.clock)
        self.prof, self.prof_v, self.prof_s, self.prof_badge = info_tile(tr("Perfil"), "atlas-profiles-symbolic", "ok")
        info.append(self.prof)
        self.prot, self.prot_v, self.prot_s, self.prot_badge = info_tile(tr("Protección al suspender"),
                                                                         "atlas-shield-symbolic", "unknown")
        info.append(self.prot)
        self.eqt, self.eqt_v, self.eqt_s, self.eqt_badge = info_tile(tr("Ecualizador"), "atlas-eq-symbolic", "accent")
        info.append(self.eqt)
        box.append(info)

        quick = panel(tr("Perfiles rápidos"), icon_name="atlas-profiles-symbolic")
        self.quick = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, max_children_per_line=7,
                                 column_spacing=8, row_spacing=8, homogeneous=True)
        quick.append(self.quick)
        box.append(quick)
        self.append(scrolled(box))

    def set_profiles(self, profiles):
        clear(self.quick)
        self.quick_btns = {}
        for pid in ("gaming", "fps", "racing", "adventure", "retro", "video", "music", "browsing", "cinema",
                    "night"):
            p = next((x for x in profiles if x["id"] == pid), None)
            if not p:
                continue
            b = Gtk.Button(css_classes=["chip"])
            c = Gtk.Box(spacing=8, halign=Gtk.Align.CENTER)
            c.append(icon(p.get("icon") or "audio-x-generic-symbolic", 16, ["profile-icon"]))
            c.append(lbl(p["name"]))
            b.set_child(c)
            b.connect("clicked", lambda _b, i=pid: self.win.apply_profile(i))
            self.quick.append(b)
            self.quick_btns[pid] = b
        self.mark_current(self.win.status.get("profile"))

    def mark_current(self, pid):
        for k, b in getattr(self, "quick_btns", {}).items():
            (b.add_css_class if k == pid else b.remove_css_class)("current")

    def update(self, st):
        h = st.get("health", {})
        lv = h.get("levels", {})
        order = ("services", "connection", "hardware", "acoustic")
        names = {"ok": "OK", "warn": tr("Aviso"), "fail": tr("Fallo"), "unknown": tr("Sin verificar")}
        for t, k in zip(self.tiles, order, strict=False):
            d = lv.get(k, {})
            level = d.get("level", "unknown")
            t.set(level, names.get(level, level), d.get("detail", ""))
        self.meter.set_levels([lv.get(k, {}).get("level", "unknown") for k in order])
        overall = h.get("overall", "unknown")
        hw = lv.get("hardware", {}).get("level")
        hero_kind = "fail" if overall == "fail" else ("ok" if hw == "ok" else "unknown")
        for k in LEVELS:
            self.hero.remove_css_class(k)
        if hero_kind != "unknown":
            self.hero.add_css_class(hero_kind)
        set_badge(self.hero_badge, "atlas-fail-symbolic" if hero_kind == "fail" else "atlas-acoustic-symbolic",
                  hero_kind)
        if overall == "fail":
            self.hero_title.set_label(tr("El audio no está llegando a los altavoces"))
            self.hero_sub.set_label(with_card_names(lv.get("hardware", {}).get("detail") or
                                                    lv.get("connection", {}).get("detail", "")))
            self.fix_btn.set_visible(True)
        elif hw == "ok":
            self.hero_title.set_label(tr("Todo suena bien"))
            self.hero_sub.set_label(tr("La tarjeta está consumiendo audio de verdad (verificado en hardware)."))
            self.fix_btn.set_visible(False)
        else:
            self.hero_title.set_label(tr("Servicios y conexión correctos"))
            self.hero_sub.set_label(tr("No hay reproducción que medir ahora. «Comprobar ahora» envía un instante de "
                                    "silencio a la tarjeta para verificarla."))
            self.fix_btn.set_visible(False)

        audio = h.get("audio", {})
        sink = next((s for s in audio.get("sinks", []) if s.get("default")), None)
        src = next((s for s in audio.get("sources", []) if s.get("default")), None)
        self.sink.update(sink)
        self.source.update(src)

        c = st.get("clock", {})
        if c.get("ok"):
            rate = c["force_rate"] or c["rate"]
            q = c["force_quantum"] or c["quantum"]
            self.clock_v.set_label(f"{c.get('latency_ms', 0):.1f} ms")
            forced = tr(" (forzado)") if c['force_quantum'] else ''
            self.clock_s.set_label(tr("{0} Hz · quantum {1}{2}").format(rate, q, forced))
        self.prof_v.set_label(self.win.profile_name(st.get("profile", "—")))
        self.mark_current(st.get("profile"))
        cur = next((p for p in self.win.profiles if p["id"] == st.get("profile")), None)
        set_badge(self.prof_badge, (cur or {}).get("icon") or "atlas-profiles-symbolic")
        a = self.win.auto or {}
        if a.get("manual_lock"):
            self.prof_s.set_label(tr("manual · automático en pausa"))
        elif a.get("enabled"):
            self.prof_s.set_label(tr("automático · ") + (a.get("reason") or tr("esperando audio")))
        else:
            self.prof_s.set_label(tr("automático desactivado"))
        be.run_async(be.eq_status, self._eq_done)
        w = self.win.watch or {}
        self.prot_v.set_label(tr("Activa") if w.get("active") else tr("Inactiva"))
        set_badge(self.prot_badge, kind="ok" if w.get("active") else "warn")
        self.prot_s.set_label(tr("cierra la tarjeta antes de dormir y verifica al volver") if w.get("active")
                              else tr("actívala en Recuperación"))


    def _eq_done(self, eq, err):
        """Qué preset de EasyEffects suena y por qué: «salsa → Atlas_Salsa»."""
        if err or not eq:
            return
        if not eq.get("enabled"):
            self.eqt_v.set_label(tr("Apagado"))
            self.eqt_s.set_label(tr("el ecualizador según lo que suena está desactivado"))
            set_badge(self.eqt_badge, kind="unknown")
            return
        fam, preset = eq.get("family") or "", eq.get("preset") or eq.get("effective_base") or "—"
        self.eqt_v.set_label(f"{fam} → {preset}" if fam else preset)
        why = eq.get("why") or ""
        state = eq.get("easyeffects")
        if state == "stuck":
            why = tr("EasyEffects no responde: Opciones → Reiniciar ahora")
        elif state in ("closed", "missing"):
            why = "EasyEffects " + (tr("cerrado") if state == "closed" else tr("no instalado"))
        self.eqt_s.set_label(why or tr("tu preset base"))
        set_badge(self.eqt_badge, kind="warn" if state in ("stuck", "closed", "missing") else "accent")


# --- Perfiles -----------------------------------------------------------------

class ModeSwitch(Gtk.Box):
    """Selector Automático | Manual; refleja el modo que está funcionando."""

    def __init__(self, on_change):
        super().__init__(css_classes=["linked", "mode-switch"], valign=Gtk.Align.CENTER)
        self._upd = False
        self._cb = on_change
        self.auto_content = Adw.ButtonContent(icon_name="atlas-effects-symbolic", label=tr("Automático"))
        self.auto_btn = Gtk.ToggleButton(child=self.auto_content)
        self.man_btn = Gtk.ToggleButton(child=Adw.ButtonContent(icon_name="atlas-mixer-symbolic", label=tr("Manual")),
                                        group=self.auto_btn)
        self.auto_btn.set_tooltip_text(tr("Atlas elige el perfil según la aplicación o el juego que suena"))
        self.man_btn.set_tooltip_text(tr("Los perfiles solo cambian cuando los eliges tú"))
        for b, m in ((self.auto_btn, "auto"), (self.man_btn, "manual")):
            b.connect("toggled", lambda btn, m=m: None if self._upd or not btn.get_active() else self._cb(m))
            self.append(b)

    def set_mode(self, mode, current_name=""):
        self._upd = True
        self.auto_btn.set_active(mode != "manual")
        self.man_btn.set_active(mode == "manual")
        self._upd = False
        if mode == "auto-paused":
            self.auto_content.set_label(tr("Automático · en pausa"))
            self.auto_btn.set_tooltip_text(tr("Elegiste «{0}» a mano: Atlas vuelve a elegir solo cuando cambie lo "
                                              "que suena. Pulsa para volver ya.").format(current_name))
        else:
            self.auto_content.set_label(tr("Automático"))
            self.auto_btn.set_tooltip_text(tr("Atlas elige el perfil según la aplicación o el juego que suena"))


class OutputSwitch(Gtk.Box):
    """Selector Altavoces | Auriculares; refleja la salida que está en uso."""

    def __init__(self, on_change):
        super().__init__(css_classes=["linked", "mode-switch"], valign=Gtk.Align.CENTER)
        self._upd = False
        self._cb = on_change
        self.btns = {}
        for mode, text, ic, tip in (
                ("speakers", tr("Altavoces"), "audio-speakers-symbolic", tr("Escuchar por los altavoces")),
                ("headphones", tr("Auriculares"), "audio-headphones-symbolic", tr("Escuchar por los auriculares"))):
            b = Gtk.ToggleButton(group=self.btns.get("speakers"), tooltip_text=tip)
            b.update_property([Gtk.AccessibleProperty.LABEL], [text])
            c = Gtk.Box(spacing=6)
            c.append(icon(ic, 16))
            c.append(lbl(text))
            b.set_child(c)
            b.connect("toggled", self._toggled, mode)
            self.btns[mode] = b
            self.append(b)

    def _toggled(self, b, mode):
        if not self._upd and b.get_active():
            self._cb(mode)

    def set_output(self, mode):
        self._upd = True
        self.btns["headphones" if mode == "headphones" else "speakers"].set_active(True)
        self._upd = False


def profile_pills(p) -> Gtk.Box:
    """Latencia, frecuencia y origen de un perfil."""
    pills = Gtk.Box(spacing=6)
    lat = p.get("latency_ms") or 0
    pills.append(pill(f"{lat:.1f} ms" if lat else tr("latencia auto")))
    pills.append(pill(f"{p['rate'] // 1000 if p['rate'] % 1000 == 0 else p['rate'] / 1000} kHz"
                      if p.get("rate") else tr("rate nativo")))
    if p.get("source") == "user":
        pills.append(pill(tr("tuyo"), "accent"))
    return pills


class ProfilesPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        box = page_box()
        box.append(page_header(tr("Perfiles"),
                               tr("Cada perfil ajusta la latencia de PipeWire y los efectos de la tarjeta para un uso "
                                  "concreto. Tu volumen y Smart Volume se mantienen con todos."),
                               "atlas-profiles-symbolic"))
        self.active = Gtk.Box(spacing=16, css_classes=["hero", "ok"], visible=False)
        box.append(self.active)

        auto = panel()
        top = Gtk.Box(spacing=12)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True)
        mrow = Gtk.Box(spacing=8)
        mrow.append(icon("atlas-effects-symbolic", 16, ["section-icon"]))
        mrow.append(lbl(tr("Modo de perfiles"), ["section-title"]))
        col.append(mrow)
        self.auto_lbl = lbl("", ["dim"], wrap=True)
        col.append(self.auto_lbl)
        top.append(col)
        self.resume_btn = Gtk.Button(label=tr("Volver a automático ya"), valign=Gtk.Align.CENTER)
        self.resume_btn.connect("clicked", lambda *_: self.win.set_mode("auto"))
        top.append(self.resume_btn)
        self.mode_sw = ModeSwitch(self.win.set_mode)
        top.append(self.mode_sw)
        auto.append(top)
        auto.append(lbl(tr("Aplicaciones sonando ahora (asigna un perfil para recordarlo):"), ["dim", "small"]))
        self.streams = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        auto.append(self.streams)
        box.append(auto)

        self.groups = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=16)
        box.append(self.groups)
        self.append(scrolled(box))
        self.profiles = []

    def _show_active(self, p):
        """El perfil en uso, siempre a la vista al principio de la página."""
        clear(self.active)
        self.active.set_visible(p is not None)
        if not p:
            return
        self.active.append(badge(p.get("icon") or "audio-x-generic-symbolic", "ok", 22))
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True, valign=Gtk.Align.CENTER)
        col.append(lbl(tr("PERFIL ACTIVO"), ["active-tag"]))
        col.append(lbl(p["name"], ["hero-title"]))
        col.append(lbl(p.get("description", ""), ["dim", "small"], wrap=True))
        self.active.append(col)
        pills = profile_pills(p)
        pills.set_valign(Gtk.Align.CENTER)
        self.active.append(pills)

    def set_profiles(self, profiles, current):
        self.profiles = profiles
        self._show_active(next((p for p in profiles if p["id"] == current), None))
        clear(self.groups)
        for cat, title in CATEGORIES:
            items = [p for p in profiles if (p.get("category") or "sistema") == cat]
            if not items:
                continue
            g = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
            g.append(lbl(title, ["section-title"]))
            fb = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, max_children_per_line=4, min_children_per_line=2,
                             column_spacing=12, row_spacing=12, homogeneous=True)
            for p in items:
                fb.append(self._card(p, p["id"] == current))
            g.append(fb)
            self.groups.append(g)

    def _card(self, p, current):
        c = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8,
                    css_classes=["profile-card"] + (["current"] if current else []))
        top = Gtk.Box(spacing=10)
        top.append(badge(p.get("icon") or "audio-x-generic-symbolic", "ok" if current else "accent", 20,
                         ["small-badge"]))
        top.append(lbl(p["name"], ["profile-name"], hexpand=True, ellipsize=Pango.EllipsizeMode.END))
        if current:
            act = Gtk.Box(spacing=4, css_classes=["pill", "ok"], valign=Gtk.Align.CENTER)
            act.append(icon("atlas-ok-symbolic", 11))
            act.append(lbl("ACTIVO"))
            top.append(act)
        c.append(top)
        c.append(lbl(p.get("description", ""), ["dim", "small"], wrap=True, lines=3,
                     ellipsize=Pango.EllipsizeMode.END, vexpand=True, yalign=0))
        c.append(profile_pills(p))
        b = Gtk.Button(css_classes=["applied"] if current else ["suggested-action"], sensitive=not current)
        b.set_child(Adw.ButtonContent(icon_name="atlas-ok-symbolic", label=tr("Aplicado")) if current else
                    Adw.ButtonContent(icon_name="media-playback-start-symbolic", label=tr("Aplicar")))
        b.connect("clicked", lambda *_: self.win.apply_profile(p["id"]))
        c.append(b)
        return c

    def set_auto(self, a):
        mode = a.get("mode") or ("manual" if not a.get("enabled") else
                                 "auto-paused" if a.get("manual_lock") else "auto")
        cur = self.win.profile_name(a.get("current"))
        self.mode_sw.set_mode(mode, cur)
        self.resume_btn.set_visible(mode == "auto-paused")
        if mode == "manual":
            self.auto_lbl.set_label(tr("Modo manual: los perfiles solo cambian cuando los aplicas tú."))
        elif mode == "auto-paused":
            self.auto_lbl.set_label(tr("Automático en pausa: elegiste «{0}» a mano. Atlas vuelve a elegir solo "
                                       "cuando cambie lo que suena (otra aplicación o un juego).").format(cur))
        else:
            self.auto_lbl.set_label(tr("Atlas elige el perfil según la aplicación o el juego que suena. ")
                                    + (tr("Ahora: {0}.").format(a['reason']) if a.get("reason") else ""))
        clear(self.streams)
        ids = [p["id"] for p in self.profiles]
        names = [tr("(sin regla)")] + [p["name"] for p in self.profiles]
        shown = 0
        for s in a.get("streams", []):
            if not (s.get("binary") or s.get("steam_appid")):
                continue
            shown += 1
            row = Gtk.Box(spacing=10, css_classes=["check-row"])
            gicon = app_gicon(f"steam_icon_{s['steam_appid']}" if s.get("steam_appid") else None,
                              s.get("binary"), s.get("app"), "steam" if s.get("steam_appid") else None)
            row.append(app_icon_widget(gicon, "atlas-dev-app"))
            who = s.get("binary") or s.get("app")
            if s.get("steam_appid"):
                who += tr("  · Steam {0}").format(s['steam_appid'])
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
            col.append(lbl(who, ["mono"]))
            if s.get("mpris"):
                col.append(lbl("▶ " + s["mpris"], ["small"], ellipsize=Pango.EllipsizeMode.END))
            elif s.get("title"):
                col.append(lbl(s["title"], ["dim", "small"], ellipsize=Pango.EllipsizeMode.END))
            row.append(col)
            if s.get("genre"):
                row.append(pill({"racing": tr("carreras"), "fps": tr("shooter"), "adventure": tr("aventura"),
                                 "gaming": tr("juego")}.get(s["genre"], s["genre"]), "accent"))
            if s.get("corked"):
                row.append(pill(tr("en pausa")))
            dd = Gtk.DropDown.new_from_strings(names)
            cur = s.get("profile")
            dd.set_selected(ids.index(cur) + 1 if cur in ids else 0)
            dd.connect("notify::selected", lambda d, _p, st=s: self._assign(st, d.get_selected()))
            row.append(dd)
            self.streams.append(row)
        if not shown:
            self.streams.append(lbl(tr("Nada sonando ahora mismo."), ["dim", "small"]))

    def _assign(self, s, idx):
        if idx == 0:
            return
        pid = self.profiles[idx - 1]["id"]
        cond = f"steam={s['steam_appid']}" if s.get("steam_appid") else f"binary={s['binary']}"
        be.run_async(be.auto_assign, lambda r, e: (self.win.toast(tr("Regla guardada: {0} ← {1}").format(pid, cond)),
                                                   self.win.refresh_auto()), pid, cond)


# --- Efectos (DSP) --------------------------------------------------------------

FX_INFO = {
    "Surround": ("Surround", tr("Amplía el estéreo y lo envuelve en los altavoces."), "%"),
    "Crystalizer": ("Crystalizer", tr("Devuelve brillo y detalle al audio comprimido."), "%"),
    "Dialog Plus": ("Dialog Plus", tr("Separa y refuerza las voces."), "%"),
    "Smart Volume": ("Smart Volume", tr("Nivela el volumen entre fuentes y escenas. Va con tu volumen: "
                     "ningún perfil lo cambia."), "%"),
    "X-Bass": ("X-Bass", tr("Recupera graves perdidos con altavoces pequeños."), "%"),
}


FX_ICON = {"Surround": "audio-speakers-symbolic", "Crystalizer": "atlas-effects-symbolic",
           "Dialog Plus": "audio-input-microphone-symbolic", "Smart Volume": "atlas-mixer-symbolic",
           "X-Bass": "atlas-acoustic-symbolic"}


class EffectCard(Gtk.Box):
    def __init__(self, win, key, ctl):
        super().__init__(orientation=Gtk.Orientation.VERTICAL, spacing=10, css_classes=["fx-card"])
        self.win, self.key, self._upd = win, key, False
        title, desc, _ = FX_INFO.get(key, (key, "", "%"))
        top = Gtk.Box(spacing=12)
        top.append(badge(FX_ICON.get(key, "atlas-effects-symbolic"), "accent", 18, ["small-badge"]))
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title, ["fx-name"]))
        col.append(lbl(desc, ["dim", "small"], wrap=True))
        top.append(col)
        self.sw = Gtk.Switch(valign=Gtk.Align.START)
        self.sw.connect("notify::active", self._toggled)
        top.append(self.sw)
        self.append(top)
        row = Gtk.Box(spacing=10)
        self.scale = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 100, 1)
        self.scale.set_hexpand(True)
        self.scale.set_draw_value(False)
        self.scale.add_css_class("accent")
        self._deb = Debounce(120, be.dsp_set)
        self.scale.connect("value-changed", self._moved)
        row.append(self.scale)
        self.val = lbl("—", ["fx-value"], width_chars=4, xalign=1)
        row.append(self.val)
        self.append(row)
        self.extra = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        self.append(self.extra)
        self.update(ctl)

    def update(self, ctl):
        self._upd = True
        sw, vol = ctl.get("switch"), ctl.get("volume")
        if sw:
            self.sw.set_active(ctl_on(sw))
        if vol:
            self.scale.set_range(vol["min"], vol["max"])
            self.scale.set_value(ctl_int(vol))
            self.val.set_label(f"{ctl_int(vol)}")
        self.scale.set_sensitive(self.sw.get_active())
        if self.sw.get_active():
            self.add_css_class("on")
        else:
            self.remove_css_class("on")
        self._upd = False

    def _toggled(self, s, _p):
        on = s.get_active()
        self.scale.set_sensitive(on)
        (self.add_css_class if on else self.remove_css_class)("on")
        if not self._upd:
            be.run_async(be.dsp_set, lambda *_: None, f"FX: {self.key} Playback Switch", "on" if on else "off")

    def _moved(self, s):
        self.val.set_label(f"{int(s.get_value())}")
        if not self._upd:
            self._deb(f"FX: {self.key} Playback Volume", int(s.get_value()))


class EffectsPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        box = page_box()
        box.append(page_header(tr("Efectos"), tr("Procesado por hardware en el DSP de la tarjeta: no consume CPU ni "
                                          "añade latencia."),
                                          "atlas-effects-symbolic"))
        bar = panel()
        row = Gtk.Box(spacing=10)
        row.append(lbl(tr("Procesado de efectos"), ["section-title"], hexpand=True))
        self.master = Gtk.Switch(valign=Gtk.Align.CENTER)
        self.master.connect("notify::active", self._master)
        row.append(self.master)
        bar.append(row)
        prow = Gtk.Box(spacing=8)
        prow.append(lbl(tr("Preset del DSP:"), ["dim"]))
        self.presets = Gtk.DropDown.new_from_strings(["—"])
        prow.append(self.presets)
        ap = Gtk.Button(label=tr("Aplicar preset"))
        ap.connect("clicked", self._apply_preset)
        prow.append(ap)
        prow.append(Gtk.Box(hexpand=True))
        self.save_name = Gtk.Entry(placeholder_text=tr("nombre (p. ej. fps)"), width_chars=16)
        prow.append(self.save_name)
        sv = Gtk.Button(label=tr("Guardar actuales"))
        sv.set_tooltip_text(tr("Guarda los efectos y el ecualizador actuales como preset tuyo. Si el nombre "
                            "coincide con un perfil (fps, music…), ese perfil usará tu versión."))
        sv.connect("clicked", self._save)
        prow.append(sv)
        bar.append(prow)
        # origen de los efectos: ajustes de fábrica del perfil (+ tus cambios) o «Mi sonido»
        orow = Gtk.Box(spacing=8)
        self.origin = lbl("", ["dim", "small"], hexpand=True, wrap=True)
        orow.append(self.origin)
        self.reset_btn = Gtk.Button(label=tr("Restablecer ajustes de fábrica"))
        self.reset_btn.set_tooltip_text(tr("Borra los cambios que hiciste sobre el perfil y vuelve a los ajustes "
                                        "pensados para tu tarjeta y tus altavoces."))
        self.reset_btn.connect("clicked", lambda *_: be.run_async(be.dsp_reset, lambda *_: (
            self.win.toast(tr("Ajustes de fábrica restaurados")), self.win.load_dsp())))
        self.reset_btn.set_visible(False)
        orow.append(self.reset_btn)
        bar.append(orow)
        box.append(bar)
        self.grid = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, max_children_per_line=3,
                                min_children_per_line=1, column_spacing=12, row_spacing=12, homogeneous=True)
        box.append(self.grid)
        self.missing = lbl("", ["warnbox"], wrap=True)
        self.missing.set_visible(False)
        box.append(self.missing)
        self.append(scrolled(box))
        self.cards = {}
        self.preset_names = []

    def update(self, state, presets):
        m = dsp_map(state)
        if (state or {}).get("effects") == "personal":
            self.origin.set_label(tr("Efectos: «Mi sonido» (importado de tu asound.state); "
                                     "los perfiles no los cambian."))
        elif (state or {}).get("hw_id"):
            self.origin.set_label(tr("Efectos: los de cada perfil, ajustados para tu tarjeta y tus altavoces") +
                                  (tr(" · con tus cambios encima.") if state.get("tweaks") else "."))
        else:
            self.origin.set_label("")
        self.reset_btn.set_visible(bool((state or {}).get("tweaks")))
        fx = {}
        for name in m:
            if name.startswith("FX: ") and name.endswith(" Playback Switch"):
                key = name[4:-16]
                if key in ("Equalizer",):
                    continue
                fx[key] = {"switch": m[name], "volume": m.get(f"FX: {key} Playback Volume")}
        if not fx:
            self.missing.set_label(tr("Esta tarjeta no expone efectos por hardware. Los perfiles siguen ajustando "
                                   "la latencia de PipeWire."))
            self.missing.set_visible(True)
        order = ["Surround", "Crystalizer", "Dialog Plus", "Smart Volume", "X-Bass"]
        keys = [k for k in order if k in fx] + [k for k in fx if k not in order]
        if True:  # se reconstruye siempre: un perfil cambia también modo y crossover
            clear(self.grid)
            self.cards = {}
            for k in keys:
                card = EffectCard(self.win, k, fx[k])
                if k == "Smart Volume" and "FX: Smart Volume Setting" in m:
                    c = m["FX: Smart Volume Setting"]
                    dd = Gtk.DropDown.new_from_strings(c["items"])
                    dd.set_selected(ctl_enum(c))
                    dd.connect("notify::selected", lambda d, _p, items=c["items"]: be.run_async(
                        be.dsp_set, lambda *_: None, "FX: Smart Volume Setting", items[d.get_selected()]))
                    r = Gtk.Box(spacing=8)
                    r.append(lbl(tr("Modo"), ["dim"], hexpand=True))
                    r.append(dd)
                    card.extra.append(r)
                    card.smart_dd = dd
                if k == "X-Bass" and "FX: X-Bass Crossover Playback Volume" in m:
                    # el crossover es el de Altavoces: el driver lo comparte con la redirección de graves
                    hz = xover_hz(ctl_int(m["FX: X-Bass Crossover Playback Volume"]))
                    out = m.get("Output Select")
                    cfg = m.get("Surround Channel Config")
                    spk51 = (out and out["items"] and out["items"][ctl_enum(out)] == "Speakers" and cfg and
                             cfg["items"] and cfg["items"][ctl_enum(cfg)] not in ("2.0", "4.0"))
                    card.extra.append(lbl(
                        tr("Crossover {0} Hz (el de Altavoces). ").format(hz) +
                        (tr("Con altavoces 5.1 el driver no aplica X-Bass: los graves van al subwoofer por "
                         "la redirección. Sí actúa con auriculares.") if spk51 else ""),
                        ["dim", "small"], wrap=True))
                self.cards[k] = card
                self.grid.append(card)
        if "Enable OutFX Playback Switch" in m:
            self._upd = True
            self.master.set_active(ctl_on(m["Enable OutFX Playback Switch"]))
            self._upd = False
        names = [p["name"] for p in presets or []]
        if names != self.preset_names:
            self.preset_names = names
            self.presets.set_model(Gtk.StringList.new(names or ["—"]))
        cur = self.win.status.get("profile")
        if cur in names:
            self.presets.set_selected(names.index(cur))

    def _master(self, s, _p):
        if not self._upd:
            be.run_async(be.dsp_set, lambda *_: None, "Enable OutFX Playback Switch",
                         "on" if s.get_active() else "off")

    def _apply_preset(self, *_):
        if not self.preset_names:
            return
        name = self.preset_names[self.presets.get_selected()]
        be.run_async(be.dsp_apply, lambda r, e: (self.win.toast(tr("Preset DSP «{0}» aplicado").format(name)),
                                                 self.win.load_dsp()), name)

    def _save(self, *_):
        name = self.save_name.get_text().strip()
        if not name:
            self.win.toast(tr("Escribe un nombre para el preset"))
            return
        be.run_async(be.dsp_save, lambda r, e: (self.win.toast(r[1] if r else str(e)), self.win.load_dsp()), name)


# --- Ecualizador ---------------------------------------------------------------

class EqPage(Gtk.Box):
    BANDS = ("31", "62", "125", "250", "500", "1k", "2k", "4k", "8k", "16k")

    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        box = page_box()
        box.append(page_header(tr("Ecualizador"), tr("10 bandas en el DSP de la tarjeta (±12 dB), y el de EasyEffects: "
                                              "comparación y corrección de auriculares."), "atlas-eq-symbolic"))
        top = panel()
        row = Gtk.Box(spacing=10)
        row.append(lbl(tr("Ecualizador"), ["section-title"], hexpand=True))
        row.append(lbl(tr("Preset de fábrica"), ["dim"]))
        self.preset = Gtk.DropDown.new_from_strings(["Flat"])
        self.preset.connect("notify::selected", self._preset)
        row.append(self.preset)
        flat = Gtk.Button(label=tr("Plano"))
        flat.connect("clicked", self._flat)
        row.append(flat)
        self.sw = Gtk.Switch(valign=Gtk.Align.CENTER)
        self.sw.connect("notify::active", self._toggle)
        row.append(self.sw)
        top.append(row)
        self.curve = EqCurve()
        top.append(self.curve)
        sliders = Gtk.Box(spacing=4, homogeneous=True, margin_top=6)
        self.scales, self.dbs = [], []
        self._deb = [Debounce(120, be.dsp_set) for _ in self.BANDS]
        for i, b in enumerate(self.BANDS):
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
            db = lbl("0", ["eq-db"], xalign=0.5)
            col.append(db)
            sc = Gtk.Scale.new_with_range(Gtk.Orientation.VERTICAL, -12, 12, 1)
            sc.set_inverted(True)
            sc.set_draw_value(False)
            sc.set_size_request(-1, 200)
            sc.add_css_class("eq")
            sc.add_mark(0, Gtk.PositionType.RIGHT, None)
            sc.connect("value-changed", self._moved, i)
            col.append(sc)
            col.append(lbl(b, ["eq-band"], xalign=0.5))
            sliders.append(col)
            self.scales.append(sc)
            self.dbs.append(db)
        top.append(sliders)
        box.append(top)
        box.append(lbl(tr("Los cambios se aplican al instante y se guardan (también tras reiniciar). Van encima "
                       "del perfil: «Restablecer ajustes de fábrica» (Efectos) los quita. Con «Mi sonido» se "
                       "mantienen con todos los perfiles."), ["dim", "small"], wrap=True))
        box.append(self._ee_panel())
        box.append(self._hp_panel())
        self.append(scrolled(box))
        self.items = []
        self._tune = {}

    # --- EasyEffects: lo que suena y comparar ---------------------------------
    def _ee_panel(self):
        p = panel(tr("Según lo que suena (EasyEffects)"), icon_name="atlas-effects-symbolic",
                  subtitle=tr("Atlas elige un preset por género y lo deja al mismo volumen que tu base. Mantén pulsado "
                           "el botón para oír tu base y comparar de forma justa; al soltar vuelve el preset."))
        row = Gtk.Box(spacing=12)
        self.ee_now = lbl("—", hexpand=True, wrap=True)
        row.append(self.ee_now)
        self.cmp_btn = Gtk.Button(css_classes=["suggested-action"])
        self.cmp_btn.set_child(Adw.ButtonContent(icon_name="atlas-effects-symbolic",
                                                 label=tr("Mantén para oír tu base")))
        press = Gtk.GestureClick()
        press.connect("pressed", lambda *_: self._compare(True))
        press.connect("released", lambda *_: self._compare(False))
        press.connect("cancel", lambda *_: self._compare(False))
        self.cmp_btn.add_controller(press)
        row.append(self.cmp_btn)
        p.append(row)
        self.ee_warn = lbl("", ["dim", "small"], wrap=True, visible=False)
        p.append(self.ee_warn)
        self._comparing = False
        return p

    def _compare(self, on):
        if on == self._comparing or (on and not self.cmp_btn.get_sensitive()):
            return
        self._comparing = on
        self.ee_now.set_label(tr("Oyendo tu base…") if on else self._now_text())
        be.run_async(be.eq_compare, lambda r, e: None, on)

    def _now_text(self):
        t = self._tune
        if not t:
            return "—"
        fam = t.get("family") or ""
        return tr("Ahora: {0} · {1}").format(fam.capitalize() if fam else tr('tu base'), t.get('preset') or '—')

    # --- auriculares (AutoEq) -------------------------------------------------
    def _hp_panel(self):
        p = panel(tr("Corrección de auriculares"), icon_name="audio-headphones-symbolic",
                  subtitle=tr("Mediciones de laboratorio publicadas (AutoEq: oratory1990, crinacle, Rtings…), hacia la "
                           "curva Harman. Si hay varias del mismo modelo se promedian. Solo se aplica con la salida "
                           "en auriculares. ¿No encuentras el tuyo? Usa uno de los genéricos."))
        cur = Gtk.Box(spacing=8)
        self.hp_cur = lbl(tr("Sin corrección"), hexpand=True)
        cur.append(self.hp_cur)
        self.hp_off = Gtk.Button(label=tr("Quitar"), sensitive=False)
        self.hp_off.connect("clicked", lambda *_: self._hp_run(be.hp_off, tr("Corrección de auriculares quitada")))
        cur.append(self.hp_off)
        p.append(cur)
        self.hp_chips = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, max_children_per_line=6,
                                    column_spacing=8, row_spacing=8, halign=Gtk.Align.START)
        self.hp_btns = {}
        p.append(self.hp_chips)
        be.run_async(be.hp_presets, lambda r, e: self._hp_shipped(r or []))
        srow = Gtk.Box(spacing=8)
        self.hp_entry = Gtk.SearchEntry(placeholder_text=tr("Marca y modelo, p. ej. Sennheiser HD 600"), hexpand=True)
        self.hp_entry.connect("activate", self._hp_search)
        srow.append(self.hp_entry)
        sb = Gtk.Button(label=tr("Buscar"))
        sb.connect("clicked", self._hp_search)
        srow.append(sb)
        p.append(srow)
        self.hp_list = Gtk.ListBox(css_classes=["boxed-list"], selection_mode=Gtk.SelectionMode.NONE, visible=False)
        p.append(self.hp_list)
        self.hp_msg = lbl("", ["dim", "small"], wrap=True, visible=False)
        p.append(self.hp_msg)
        return p

    def _hp_shipped(self, items):
        """Un botón por cada corrección incluida con Atlas."""
        for item in items:
            name = item["name"]
            b = Gtk.Button(css_classes=["chip"], tooltip_text=item.get("sources") or None)
            c = Gtk.Box(spacing=8)
            c.append(icon("audio-headphones-symbolic", 16))
            c.append(lbl(name))
            b.set_child(c)
            b.connect("clicked", lambda _b, n=name: self._hp_run(be.hp_set, tr("Corrección para {0}").format(n), n))
            self.hp_btns[name] = b
            self.hp_chips.append(b)
        self._hp_mark((self._tune or {}).get("tune", {}).get("headphones"))

    def _hp_mark(self, model):
        for name, b in self.hp_btns.items():
            (b.add_css_class if name == model else b.remove_css_class)("current")

    def _hp_search(self, *_):
        q = self.hp_entry.get_text().strip()
        if not q:
            return
        self.hp_msg.set_label(tr("Buscando… (la primera vez se descarga el índice de AutoEq)"))
        self.hp_msg.set_visible(True)
        be.run_async(be.hp_search, self._hp_results, q)

    def _hp_results(self, r, e):
        clear(self.hp_list)
        results = (r or {}).get("results", [])
        for item in results:
            row = Gtk.Box(spacing=10, margin_top=6, margin_bottom=6, margin_start=10, margin_end=10)
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
            col.append(lbl(item["name"]))
            col.append(lbl(item.get("sources", ""), ["dim", "small"], wrap=True))
            row.append(col)
            use = Gtk.Button(label=tr("Usar"), valign=Gtk.Align.CENTER)
            use.connect("clicked", lambda _b, n=item["name"]: self._hp_run(
                be.hp_set, tr("Corrección para {0}").format(n), n))
            row.append(use)
            self.hp_list.append(row)
        self.hp_list.set_visible(bool(results))
        if e is not None:
            self.hp_msg.set_label(tr("No pude buscar: {0}").format(e))
        elif not results:
            self.hp_msg.set_label(tr("No encuentro ese modelo en AutoEq. Prueba con menos palabras (p. ej. «hd600»)."))
        self.hp_msg.set_visible(e is not None or not results)

    def _hp_run(self, fn, ok_text, *args):
        self.hp_msg.set_label(tr("Preparando la corrección y generando los presets…") if args else tr("Quitando…"))
        self.hp_msg.set_visible(True)

        def done(r, e):
            ok = r is not None and r[0] == 0
            self.hp_msg.set_label(r[1] if r and r[1] else str(e))
            self.win.toast(ok_text if ok else tr("No se pudo aplicar la corrección"))
            if ok:
                clear(self.hp_list)
                self.hp_list.set_visible(False)
            self.load_tune()
        be.run_async(fn, done, *args)

    def load_tune(self):
        be.run_async(be.eq_status, lambda r, e: self._tune_loaded(r) if r else None)

    def _tune_loaded(self, st):
        self._tune = st
        t = st.get("tune", {})
        model = t.get("headphones") or ""
        hp_mode = t.get("mode") == "headphones"
        state = tr("aplicada") if hp_mode else tr("se aplica al pasar a auriculares")
        self.hp_cur.set_label(f"{model} · {state}" if model else tr("Sin corrección"))
        self.hp_off.set_sensitive(bool(model))
        self._hp_mark(model)
        if not self._comparing:
            self.ee_now.set_label(self._now_text())
        same = (st.get("preset") or "") in ("", st.get("effective_base") or "")
        running = st.get("easyeffects") == "running"
        self.cmp_btn.set_sensitive(running and not same)
        self.cmp_btn.set_tooltip_text(None if running and not same else
                                      tr("Ya suena tu base") if running else tr("EasyEffects no está disponible"))
        warn = {"stuck": tr("EasyEffects está abierto pero no responde: el audio pasa, pero no cambia de preset. "
                            "Ciérralo y ábrelo (Diagnóstico tiene el comando)."),
                "closed": tr("EasyEffects está cerrado: ábrelo para que Atlas pueda cambiar de preset."),
                "missing": tr("EasyEffects no está instalado: es necesario para esta parte.")}.get(
                    st.get("easyeffects"))
        self.ee_warn.set_label(warn or "")
        self.ee_warn.set_visible(bool(warn))

    def update(self, state):
        m = dsp_map(state)
        self._upd = True
        gains = []
        for i, sc in enumerate(self.scales):
            c = m.get(f"EQ Band{i} Playback Volume")
            v = ctl_int(c) - 24 if c else 0
            sc.set_sensitive(c is not None)
            sc.set_value(v)
            self.dbs[i].set_label(f"{v:+d}")
            gains.append(v)
        sw = m.get("FX: Equalizer Playback Switch")
        if sw:
            self.sw.set_active(ctl_on(sw))
        pr = m.get("FX: Equalizer Preset Switch")
        if pr and pr["items"] != self.items:
            self.items = pr["items"]
            self.preset.set_model(Gtk.StringList.new(self.items))
        if pr:
            self.preset.set_selected(ctl_enum(pr))
        self.curve.set_gains(gains, self.sw.get_active())
        self._upd = False

    def _moved(self, sc, i):
        v = int(sc.get_value())
        self.dbs[i].set_label(f"{v:+d}")
        self.curve.set_gains([int(s.get_value()) for s in self.scales], self.sw.get_active())
        if not self._upd:
            self._deb[i](f"EQ Band{i} Playback Volume", v + 24)

    def _toggle(self, s, _p):
        self.curve.set_gains([int(x.get_value()) for x in self.scales], s.get_active())
        if not self._upd:
            be.run_async(be.dsp_set, lambda *_: None, "FX: Equalizer Playback Switch",
                         "on" if s.get_active() else "off")

    def _preset(self, d, _p):
        if self._upd or not self.items:
            return
        name = self.items[d.get_selected()]
        be.run_async(be.dsp_set, lambda *_: GLib.timeout_add(300, lambda: (self.win.load_dsp(), False)[1]),
                     "FX: Equalizer Preset Switch", name)

    def _flat(self, *_):
        for sc in self.scales:
            sc.set_value(0)


# --- Altavoces -----------------------------------------------------------------

class SpeakersPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        box = page_box()
        box.append(page_header(tr("Altavoces"), tr("Configuración 5.1, gestión de graves y prueba de cada altavoz."),
                               "audio-speakers-symbolic"))

        outp = panel()
        orow = Gtk.Box(spacing=12)
        ocol = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=2, hexpand=True)
        ocol.append(lbl(tr("Salida"), ["section-title"]))
        self.out_lbl = lbl("", ["dim", "small"], wrap=True)
        ocol.append(self.out_lbl)
        orow.append(ocol)
        self.out_sw = OutputSwitch(win.set_output)
        orow.append(self.out_sw)
        jcol = Gtk.Box(spacing=6, valign=Gtk.Align.CENTER)
        jcol.append(lbl(tr("Cambiar al enchufar"), ["dim", "small"]))
        self.sw_jack = Gtk.Switch(valign=Gtk.Align.CENTER)
        self.sw_jack.connect("notify::active", lambda s, _p: None if self._upd else
                             be.conf_set("output.follow_jack", "yes" if s.get_active() else "no"))
        jcol.append(self.sw_jack)
        orow.append(jcol)
        outp.append(orow)
        box.append(outp)

        row = Gtk.Box(spacing=12, homogeneous=True)
        left = panel(tr("Prueba de altavoces"), icon_name="audio-speakers-symbolic",
                     subtitle=tr("Haz clic en un altavoz para enviarle un tono suave."))
        self.map = SpeakerMap(self._test)
        left.append(self.map)
        allb = Gtk.Button(label=tr("Probar todos en secuencia"))
        allb.connect("clicked", self._test_all)
        left.append(allb)
        row.append(left)

        right = panel(tr("Configuración"), icon_name="emblem-system-symbolic")
        self.out = self._enum_row(right, tr("Salida"), "Output Select")
        self.cfg = self._enum_row(right, tr("Canales"), "Surround Channel Config")
        self.frf = self._switch_row(right, tr("Frontales full-range"), "Full-Range Front Speakers",
                                    tr("Desactívalo si los satélites no reproducen graves (X-530)."))
        self.frr = self._switch_row(right, tr("Traseros full-range"), "Full-Range Rear Speakers", "")
        self.br = self._switch_row(right, tr("Redirección de graves al subwoofer"), "Bass Redirection",
                                   tr("Envía al subwoofer los graves de los canales no full-range."))
        xr = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
        h = Gtk.Box(spacing=8)
        h.append(lbl(tr("Crossover"), hexpand=True))
        self.xo_lbl = lbl("—", ["fx-value"])
        h.append(self.xo_lbl)
        xr.append(h)
        self.xo = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 1, 30, 1)
        self.xo.set_draw_value(False)
        self.xo.add_css_class("accent")
        for v in (7, 11, 15):
            self.xo.add_mark(v, Gtk.PositionType.BOTTOM, f"{xover_hz(v)}")
        self._xdeb = Debounce(150, self._set_xover)
        self.xo.connect("value-changed", self._xo)
        xr.append(self.xo)
        xr.append(lbl(tr("Solo actúa en los altavoces que no son full-range. Para satélites de X-530 se "
                      "recomienda 120 Hz."), ["dim", "small"], wrap=True))
        right.append(xr)
        brow = Gtk.Box(spacing=8, homogeneous=True)
        x530 = Gtk.Button(label=tr("Recomendado X-530 (120 Hz)"))
        x530.set_tooltip_text(tr("Satélites como no full-range y redirección a 120 Hz (lo de fábrica). Si usas "
                              "tu propia base: «Guardar como base» lo deja fijo, «Volver a mi base» lo deshace."))
        x530.connect("clicked", lambda *_: be.run_async(be.dsp_apply, lambda *_: (
            self.win.toast(tr("Prueba de graves aplicada (no es permanente)")), self.win.load_dsp()),
            "x530-graves-al-sub"))
        brow.append(x530)
        right.append(brow)
        row.append(right)
        box.append(row)
        box.append(self._levels_panel())
        box.append(self._room_panel())

        # --- base de volumen ---------------------------------------------------
        vb = panel(tr("Volumen base por altavoz"), icon_name="atlas-mixer-symbolic",
                   subtitle=tr("Tu referencia estable (importada de ~/.config/asound.state). Se aplica con todos "
                            "los perfiles y Atlas la restaura sola si algo la cambia."))
        grid = Gtk.Grid(column_spacing=14, row_spacing=8)
        self.vol = {}
        vb.append(lbl(tr("Incluye el Master de la tarjeta. Tus teclas de volumen siguen funcionando: con la "
                      "protección activada mueven el volumen de PipeWire, no el de la tarjeta."),
                      ["dim", "small"], wrap=True))
        lk = Gtk.Box(spacing=8, css_classes=["check-row"])
        lkc = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        lkc.append(lbl(tr("Proteger la base frente a PipeWire")))
        lkc.append(lbl(tr("PipeWire reescribe el mezclador de hardware al reconstruir la tarjeta (suspensión, "
                       "recuperación, auriculares). Activado, el volumen de las apps es software y tu base no "
                       "se mueve nunca."), ["dim", "small"], wrap=True))
        lk.append(lkc)
        self.sw_lock = Gtk.Switch(valign=Gtk.Align.CENTER, active=be.hwlock_on())
        self.sw_lock.connect("notify::active", lambda s, _p: be.run_async(
            be.hwlock_set, lambda r, e: (self.win.toast(tr("Base protegida") if s.get_active()
                                                        else tr("Protección quitada")),
                                         self.win.load_dsp(), self.win.refresh()), s.get_active()))
        lk.append(self.sw_lock)
        vb.append(lk)
        chans = [("Master", "Master Playback Volume", 1), (tr("Frontales"), "Front Playback Volume", 2),
                 (tr("Traseros"), "Surround Playback Volume", 2), (tr("Central"), "Center Playback Volume", 1),
                 (tr("Subwoofer"), "LFE Playback Volume", 1), ("PCM", "PCM Playback Volume", 2)]
        for r, (title, ctl, count) in enumerate(chans):
            grid.attach(lbl(title, width_chars=10), 0, r, 1, 1)
            sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 99, 1)
            sc.set_hexpand(True)
            sc.set_draw_value(False)
            sc.add_css_class("accent")
            val = lbl("—", ["mono"], width_chars=5, xalign=1)
            sc.ctl, sc.count, sc.val = ctl, count, val
            sc.deb = Debounce(120, be.dsp_set)
            sc.connect("value-changed", self._vol_moved)
            grid.attach(sc, 1, r, 1, 1)
            grid.attach(val, 2, r, 1, 1)
            self.vol[ctl] = sc
        vb.append(grid)
        vrow = Gtk.Box(spacing=8)
        sv = Gtk.Button(label=tr("Guardar como base"), css_classes=["suggested-action"])
        sv.set_tooltip_text(tr("Guarda los volúmenes y la configuración de altavoces actuales como tu base"))
        sv.connect("clicked", lambda *_: be.run_async(be.base_save, lambda r, e: self.win.toast(
            tr("Base guardada: se mantendrá con todos los perfiles") if r and r[0] == 0 else f"Error: {r or e}")))
        vrow.append(sv)
        rv = Gtk.Button(label=tr("Volver a mi base"))
        rv.connect("clicked", lambda *_: be.run_async(be.base_apply, lambda *_: (
            self.win.toast(tr("Base de volumen y altavoces restaurada")), self.win.load_dsp())))
        vrow.append(rv)
        vrow.append(Gtk.Box(hexpand=True))
        im = Gtk.Button(label=tr("Importar ~/.config/asound.state"))
        im.set_tooltip_text(tr("Vuelve a leer tu archivo de alsactl y reemplaza la base"))
        im.connect("clicked", lambda *_: be.run_async(be.base_import, lambda r, e: (
            self.win.toast(tr("asound.state importado como base") if r and r[0] == 0 else f"Error: {r or e}"),
            self.win.load_dsp())))
        vrow.append(im)
        vb.append(vrow)
        box.append(vb)
        self.append(scrolled(box))
        self.ctls = {}

    def update_output(self, o):
        self._upd = True
        hp = o.get("mode") == "headphones"
        self.out_sw.set_output(o.get("mode"))
        self.out_sw.btns["headphones"].set_sensitive(bool(o.get("supported")))
        self.sw_jack.set_active(bool(o.get("follow_jack")))
        self.out_lbl.set_label(
            (tr("Auriculares: amplificador frontal, PipeWire en estéreo y surround virtual en los perfiles. ")
             if hp else tr("Altavoces 5.1 (Logitech X-530). ")) +
            tr("Tu base de volumen se mantiene en ambos modos. El cambio automático reacciona al "
            "enchufar o desenchufar."))
        self._upd = False

    def _vol_moved(self, sc):
        v = int(sc.get_value())
        sc.val.set_label(str(v))
        if not self._upd:
            sc.deb(sc.ctl, ",".join([str(v)] * sc.count))

    def _enum_row(self, parent, title, ctl):
        r = Gtk.Box(spacing=8)
        r.append(lbl(title, hexpand=True))
        dd = Gtk.DropDown.new_from_strings(["—"])
        dd.ctl_name, dd.items = ctl, []
        dd.connect("notify::selected", self._enum_changed)
        r.append(dd)
        parent.append(r)
        return dd

    def _switch_row(self, parent, title, ctl, sub):
        r = Gtk.Box(spacing=8)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title))
        if sub:
            col.append(lbl(sub, ["dim", "small"], wrap=True))
        r.append(col)
        sw = Gtk.Switch(valign=Gtk.Align.CENTER)
        sw.ctl_name = ctl
        sw.connect("notify::active", self._switch_changed)
        r.append(sw)
        parent.append(r)
        return sw

    def update(self, state):
        m = dsp_map(state)
        self._upd = True
        for dd in (self.out, self.cfg):
            c = m.get(dd.ctl_name)
            dd.set_sensitive(c is not None)
            if c:
                if c["items"] != dd.items:
                    dd.items = c["items"]
                    dd.set_model(Gtk.StringList.new(c["items"]))
                dd.set_selected(ctl_enum(c))
        for sw in (self.frf, self.frr, self.br):
            c = m.get(sw.ctl_name)
            sw.set_sensitive(c is not None)
            if c:
                sw.set_active(ctl_on(c))
        c = m.get("Bass Redirection Crossover")
        self.xo.set_sensitive(c is not None)
        if c:
            self.xo.set_range(1, max(30, ctl_int(c)))
            self.xo.set_value(ctl_int(c))
            self.xo_lbl.set_label(f"{xover_hz(ctl_int(c))} Hz")
        for ctl, sc in self.vol.items():
            c = m.get(ctl)
            sc.set_sensitive(c is not None)
            if c:
                sc.set_range(c["min"], c["max"])
                sc.set_value(ctl_int(c))
                sc.val.set_label(str(ctl_int(c)))
        self._upd = False

    def _enum_changed(self, dd, _p):
        if not self._upd and dd.items:
            be.run_async(be.dsp_set, lambda *_: None, dd.ctl_name, dd.items[dd.get_selected()])

    def _switch_changed(self, sw, _p):
        if not self._upd:
            be.run_async(be.dsp_set, lambda *_: None, sw.ctl_name, "on" if sw.get_active() else "off")

    def _xo(self, s):
        v = int(s.get_value())
        self.xo_lbl.set_label(f"{xover_hz(v)} Hz")
        if not self._upd:
            self._xdeb(v)

    @staticmethod
    def _set_xover(v):
        """Los dos crossovers a la vez: el driver usa el de X-Bass para la redirección al cambiar de salida."""
        be.dsp_set("FX: X-Bass Crossover Playback Volume", v)
        return be.dsp_set("Bass Redirection Crossover", v)

    def _test(self, ch):
        be.channel_tone(self.win.default_sink, ch)

    # --- prueba de sala ------------------------------------------------------
    ROOM_DEPTHS = ((tr("Suave (3 dB)"), 3.0), (tr("Medio (5 dB)"), 5.0), (tr("Fuerte (8 dB)"), 8.0))

    # --- igualar niveles (asistente) ---------------------------------------------
    LEVEL_GROUPS = (("rear", tr("Traseros"), ("rl", "rr")), ("center", tr("Central"), ("fc",)),
                    ("lfe", tr("Subwoofer"), ("lfe",)))

    def _levels_panel(self):
        p = panel(tr("Igualar niveles"), icon_name="atlas-acoustic-symbolic",
                  subtitle=tr("Desde tu sitio de escucha: pon ruido en los frontales y luego en cada grupo, y mueve "
                           "su nivel hasta que suene igual de fuerte. Con un medidor de sonido en el móvil "
                           "(ponderación C) es más exacto: busca la misma cifra en todos."))
        tests = Gtk.Box(spacing=6, homogeneous=True)
        for ch, text in (("fl", tr("Frontal izq.")), ("fr", tr("Frontal der.")), ("fc", tr("Central")),
                         ("rl", tr("Trasero izq.")), ("rr", tr("Trasero der.")), ("lfe", tr("Subwoofer"))):
            b = Gtk.Button(label=text, tooltip_text=tr("Ruido rosa 3 s (el subwoofer, solo graves)"))
            b.connect("clicked", lambda _b, c=ch: self._noise(c))
            tests.append(b)
        p.append(tests)
        grid = Gtk.Grid(column_spacing=14, row_spacing=8)
        self.lvl = {}
        for r, (group, title, _chs) in enumerate(self.LEVEL_GROUPS):
            grid.attach(lbl(title, width_chars=10), 0, r, 1, 1)
            sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, -12, 6, 0.5)
            sc.set_hexpand(True)
            sc.set_draw_value(False)
            sc.add_css_class("accent")
            sc.add_mark(0, Gtk.PositionType.BOTTOM, tr("igual que los frontales"))
            val = lbl("—", ["mono"], width_chars=8, xalign=1)
            sc.group, sc.val = group, val
            sc.deb = Debounce(500, self._level_set)
            sc.connect("value-changed", self._level_moved)
            grid.attach(sc, 1, r, 1, 1)
            grid.attach(val, 2, r, 1, 1)
            self.lvl[group] = sc
        p.append(grid)
        sw = Gtk.Box(spacing=8)
        sb = Gtk.Button(label=tr("Barrido de graves"))
        sb.set_tooltip_text(tr("Un tono de 40 a 250 Hz por los frontales: al pasar de 120 Hz (el cruce) no debería "
                            "hundirse ni dispararse. Si se dispara, baja el subwoofer; si se hunde, súbelo."))
        sb.connect("clicked", lambda *_: (self.win.toast(tr("Barrido de 40 a 250 Hz (8 s)…")),
                                          be.run_async(be.speakers_sweep, lambda r, e: e and self.win.toast(str(e)))))
        sw.append(sb)
        sw.append(lbl(tr("El nivel se guarda en tu base de volumen y se mantiene con todos los perfiles."),
                      ["dim", "small"], wrap=True, hexpand=True))
        p.append(sw)
        return p

    def _noise(self, ch):
        be.run_async(be.speakers_test, lambda r, e: (e or (r and r[0])) and self.win.toast(last_line(r, e)), ch)

    def _level_moved(self, sc):
        v = sc.get_value()
        sc.val.set_label(f"{v:+.1f} dB")
        if not self._upd:
            sc.deb(sc.group, v)

    def _level_set(self, group, db):
        be.run_async(be.speakers_level_set, lambda r, e: (
            (e or (r and r[0])) and self.win.toast(last_line(r, e)), self.win.load_dsp()), group, db)

    def load_levels(self):
        def done(r, err):
            if err or not r:
                return
            self._upd = True
            for group, sc in self.lvl.items():
                if group in r:
                    sc.set_value(r[group])
                    sc.val.set_label(f"{r[group]:+.1f} dB")
            self._upd = False
        be.run_async(be.speakers_levels, done)

    def _room_panel(self):
        p = panel(tr("Prueba de sala"), icon_name="atlas-acoustic-symbolic",
                  subtitle=tr("Todo de oído, sin micrófono. La corrección se suma a los presets de EasyEffects que "
                           "genera Atlas y solo vale con la salida en altavoces."))
        self.room_note = lbl("", ["dim", "small"], wrap=True)
        p.append(self.room_note)
        row = Gtk.Box(spacing=12, homogeneous=True)

        # graves que retumban
        bass = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        bass.append(lbl(tr("Graves que retumban"), ["heading"]))
        bass.append(lbl(tr("Pausa la música y toca cada nota al volumen de siempre. Si alguna suena mucho más fuerte "
                        "o retumba en la habitación, márcala: Atlas le baja el volumen solo a esa nota."),
                        ["dim", "small"], wrap=True))
        grid = Gtk.Grid(column_spacing=6, row_spacing=6, column_homogeneous=True)
        self.room_checks = {}
        for i, hz in enumerate(be.ROOM_TONES):
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
            play = Gtk.Button(css_classes=["flat"], tooltip_text=tr("Tocar {0} Hz").format(hz))
            play.set_child(Adw.ButtonContent(icon_name="media-playback-start-symbolic", label=f"{hz} Hz"))
            play.connect("clicked", lambda _b, f=hz: be.room_tone(self.win.default_sink, f))
            col.append(play)
            chk = Gtk.CheckButton(label=tr("retumba"), halign=Gtk.Align.CENTER)
            col.append(chk)
            self.room_checks[hz] = chk
            grid.attach(col, i, 0, 1, 1)
        bass.append(grid)
        brow = Gtk.Box(spacing=8)
        allb = Gtk.Button(label=tr("Tocar todas"))
        allb.connect("clicked", self._room_all)
        brow.append(allb)
        brow.append(Gtk.Box(hexpand=True))
        brow.append(lbl(tr("Corte"), ["dim"]))
        self.room_depth = Gtk.DropDown.new_from_strings([d[0] for d in self.ROOM_DEPTHS])
        self.room_depth.set_selected(1)
        brow.append(self.room_depth)
        bass.append(brow)
        arow = Gtk.Box(spacing=8)
        apply_b = Gtk.Button(label=tr("Aplicar corrección"), css_classes=["suggested-action"])
        apply_b.connect("clicked", self._room_apply)
        arow.append(apply_b)
        off_b = Gtk.Button(label=tr("Quitar"))
        off_b.connect("clicked", lambda *_: self._room_send([]))
        arow.append(off_b)
        bass.append(arow)
        self.room_cur = lbl("", ["dim", "small"], wrap=True)
        bass.append(self.room_cur)
        row.append(bass)

        # centrado izquierda/derecha
        cen = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        cen.append(lbl(tr("Centrado izquierda / derecha"), ["heading"]))
        cen.append(lbl(tr("Siéntate donde escuchas. Suena izquierda, centro, derecha y centro: el «centro» debe oírse "
                       "justo delante de ti. Si se va hacia un lado, mueve el balance hacia el otro."),
                       ["dim", "small"], wrap=True))
        crow = Gtk.Box(spacing=8)
        self.center_btn = Gtk.Button()
        self.center_btn.set_child(Adw.ButtonContent(icon_name="media-playback-start-symbolic",
                                                    label=tr("Reproducir prueba")))
        self.center_btn.connect("clicked", self._center_play)
        crow.append(self.center_btn)
        self.center_step = lbl("", ["fx-value"], hexpand=True, xalign=1.0)
        crow.append(self.center_step)
        cen.append(crow)
        hb = Gtk.Box(spacing=8)
        hb.append(lbl(tr("Balance"), hexpand=True))
        self.bal_lbl = lbl(tr("centrado"), ["fx-value"])
        hb.append(self.bal_lbl)
        cen.append(hb)
        self.bal = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, -20, 20, 1)
        self.bal.set_draw_value(False)
        self.bal.add_css_class("accent")
        self.bal.add_mark(-20, Gtk.PositionType.BOTTOM, tr("izquierda"))
        self.bal.add_mark(0, Gtk.PositionType.BOTTOM, tr("centro"))
        self.bal.add_mark(20, Gtk.PositionType.BOTTOM, tr("derecha"))
        self._bal_deb = Debounce(700, be.eq_balance)
        self.bal.connect("value-changed", self._bal_moved)
        cen.append(self.bal)
        zero = Gtk.Button(label=tr("Centrar (0)"), halign=Gtk.Align.START)
        zero.connect("clicked", lambda *_: self.bal.set_value(0))
        cen.append(zero)
        row.append(cen)
        p.append(row)
        return p

    def load_tune(self):
        be.run_async(be.eq_status, lambda r, e: self._tune_loaded(r) if r else None)

    def _tune_loaded(self, st):
        t = st.get("tune", {})
        self._upd = True
        cuts = {}
        for item in (t.get("room") or "").split():
            with contextlib.suppress(ValueError):
                hz, db = item.split(":")
                cuts[float(hz)] = float(db)
        for hz, chk in self.room_checks.items():
            chk.set_active(any(abs(hz - c) < 1 for c in cuts))
        if cuts:
            cuts_txt = ", ".join(f"{h:g} Hz {d:+g} dB" for h, d in cuts.items())
            self.room_cur.set_label(tr("Corrección actual: {0}").format(cuts_txt))
            depth = -min(cuts.values())
            best = min(range(len(self.ROOM_DEPTHS)), key=lambda i: abs(self.ROOM_DEPTHS[i][1] - depth))
            self.room_depth.set_selected(best)
        else:
            self.room_cur.set_label(tr("Sin corrección de sala."))
        self.bal.set_value(float(t.get("balance") or 0.0))
        self._bal_label(self.bal.get_value())
        notes = []
        if t.get("mode") == "headphones":
            notes.append(tr("Ahora escuchas por auriculares: la corrección de sala se aplicará al volver a "
                            "los altavoces."))
        if st.get("easyeffects") == "stuck":
            notes.append(tr("EasyEffects no responde: ciérralo y ábrelo para que se aplique (ver Diagnóstico)."))
        elif st.get("easyeffects") != "running":
            notes.append(tr("EasyEffects no está abierto: la corrección se aplicará al abrirlo."))
        self.room_note.set_label(" ".join(notes))
        self.room_note.set_visible(bool(notes))
        self._upd = False

    def _room_all(self, *_):
        for i, hz in enumerate(be.ROOM_TONES):
            GLib.timeout_add(i * 3300, lambda f=hz: (be.room_tone(self.win.default_sink, f), False)[1])

    def _room_apply(self, *_):
        depth = self.ROOM_DEPTHS[self.room_depth.get_selected()][1]
        points = [f"{hz}:-{depth:g}" for hz, chk in self.room_checks.items() if chk.get_active()]
        if not points:
            self.win.toast(tr("Marca primero las notas que retumban"))
            return
        self._room_send(points)

    def _room_send(self, points):
        def done(r, e):
            ok = r is not None and r[0] == 0
            self.win.toast((tr("Corrección de sala aplicada") if points else tr("Corrección de sala quitada")) if ok
                           else f"Error: {(r[1] if r else e)}")
            self.load_tune()
        be.run_async(be.eq_room, done, points)

    def _bal_label(self, v):
        if v == 0:
            self.bal_lbl.set_label(tr("centrado"))
        else:
            side = tr("{0:g} hacia la izquierda") if v < 0 else tr("{0:g} hacia la derecha")
            self.bal_lbl.set_label(side.format(abs(v)))

    def _bal_moved(self, s):
        v = int(s.get_value())
        self._bal_label(v)
        if not self._upd:
            self._bal_deb(v)

    def _center_play(self, *_):
        names = (tr("izquierda"), tr("centro"), tr("derecha"), tr("centro"))
        self.center_btn.set_sensitive(False)

        def step(i):
            if i < 0:
                self.center_step.set_label("")
                self.center_btn.set_sensitive(True)
            else:
                self.center_step.set_label(tr("Ahora: {0}").format(names[i]))
        be.center_test(self.win.default_sink, step)

    def _test_all(self, *_):
        for i in range(6):
            GLib.timeout_add(i * 1500, lambda ch=i: (self.map.flash(ch), self._test(ch), False)[2])


# --- Mezclador -----------------------------------------------------------------

_APP_ICONS: dict = {}
# programas que son un dispositivo de audio (p. ej. Scream: la tarjeta de sonido de la máquina virtual)
_DEVICE_APPS = {"scream": "atlas-dev-soundcard", "audio-card": "atlas-dev-soundcard"}


def app_gicon(*candidates):
    """Icono de una aplicación (Gio.Icon) a partir de nombres posibles: icono del tema, .desktop o búsqueda.

    Se guarda en caché: el mezclador se redibuja cada pocos segundos y la búsqueda solo se hace una vez.
    """
    cands = tuple(c.strip().lower() for c in candidates if c and c.strip())
    if cands in _APP_ICONS:
        return _APP_ICONS[cands]
    found = None
    theme = Gtk.IconTheme.get_for_display(Gdk.Display.get_default())
    for c in cands:
        if c in _DEVICE_APPS:
            found = Gio.ThemedIcon.new(_DEVICE_APPS[c])
            break
        if theme.has_icon(c):
            found = Gio.ThemedIcon.new(c)
            break
        info = None
        try:
            info = Gio.DesktopAppInfo.new(c + ".desktop")
        except TypeError:
            info = None
        if not info:
            for group in Gio.DesktopAppInfo.search(c):
                for did in group:
                    cand = Gio.DesktopAppInfo.new(did)
                    if cand and (c in did.lower() or c in (cand.get_executable() or "").lower()):
                        info = cand
                        break
                if info:
                    break
        if info and info.get_icon():
            found = info.get_icon()
            break
    _APP_ICONS[cands] = found
    return found


def app_icon_widget(gicon, fallback="atlas-dev-app", size=28):
    if not gicon and not fallback.endswith("-symbolic"):
        gicon = Gio.ThemedIcon.new(fallback)
    if gicon:
        im = Gtk.Image.new_from_gicon(gicon)
        im.set_pixel_size(size)
        im.set_size_request(size + 4, size + 4)
        im.set_valign(Gtk.Align.CENTER)
        return im
    return badge(fallback, "", 16, ["small-badge"])


def device_icon_widget(name, desc, kind, size=28):
    """Icono de un dispositivo: el del programa si es virtual (EasyEffects, Zebamp…), si no, el del hardware."""
    n, d = (name or "").lower(), (desc or "").lower()
    if not n.startswith(("alsa_", "bluez_", "v4l2_")):
        token = n.replace(".", "_").replace("-", "_").split("_")[0]
        gi_ = app_gicon(token) if token else None
        if gi_:
            return app_icon_widget(gi_, size=size)
        return badge("atlas-mixer-symbolic", "violet", 16, ["small-badge"])
    return app_icon_widget(Gio.ThemedIcon.new(hardware_icon(n, d, kind)), size=size)


def hardware_icon(n, d, kind):
    """Icono a color (gui/data/icons/atlas-dev-*) según el tipo de dispositivo físico."""
    if n.startswith("bluez_") or "headphone" in n or "headset" in d:
        return "atlas-dev-headphones"
    if "hdmi" in n or "displayport" in d or "hdmi" in d:
        return "atlas-dev-display"
    if "webcam" in d or "camera" in d:
        return "atlas-dev-webcam"
    if kind == "source":
        return "atlas-dev-mic"
    if kind == "sink" and ("surround" in n or "speaker" in d or "analog" in n):
        return "atlas-dev-speakers"
    return "atlas-dev-soundcard"


class MixerPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        box = page_box()
        box.append(page_header(tr("Mezclador"), tr("Dispositivos y volumen por aplicación."),
                                            "atlas-mixer-symbolic"))
        self.apps = panel(tr("Aplicaciones"), icon_name="application-x-executable-symbolic")
        self.apps_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.apps.append(self.apps_box)
        box.append(self.apps)
        self.outs = panel(tr("Salidas"), icon_name="audio-speakers-symbolic")
        self.outs_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.outs.append(self.outs_box)
        box.append(self.outs)
        self.ins = panel(tr("Entradas"), icon_name="audio-input-microphone-symbolic")
        self.ins_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.ins.append(self.ins_box)
        box.append(self.ins)
        self.append(scrolled(box))
        self._sig = None

    def _row(self, title, sub, vol, mute, on_vol, on_mute, default=None, on_default=None, lead=None):
        r = Gtk.Box(spacing=10, css_classes=["check-row"])
        if lead:
            r.append(lead)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=False, width_request=260,
                      valign=Gtk.Align.CENTER)
        col.append(lbl(title, ellipsize=Pango.EllipsizeMode.END, max_width_chars=34))
        if sub:
            col.append(lbl(sub, ["dim", "small"], ellipsize=Pango.EllipsizeMode.END, max_width_chars=40))
        r.append(col)
        sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 150, 1)
        sc.set_hexpand(True)
        sc.set_draw_value(False)
        sc.add_css_class("accent")
        sc.add_mark(100, Gtk.PositionType.BOTTOM, None)
        sc.set_value(vol)
        val = lbl(f"{vol:.0f}%", ["mono"], width_chars=5, xalign=1)
        deb = Debounce(80, on_vol)
        sc.connect("value-changed", lambda s: (val.set_label(f"{s.get_value():.0f}%"), deb(int(s.get_value()))))
        r.append(sc)
        r.append(val)
        mb = Gtk.ToggleButton(icon_name="audio-volume-muted-symbolic", active=mute, tooltip_text=tr("Silenciar"))
        mb.connect("toggled", lambda b: be.run_async(on_mute, lambda *_: None, b.get_active()))
        r.append(mb)
        if on_default:
            db = Gtk.Button(label=tr("Por defecto") if not default else tr("✓ Por defecto"), sensitive=not default)
            db.connect("clicked", lambda *_: be.run_async(on_default, lambda *_: self.win.refresh()))
            r.append(db)
        return r

    def update(self, st):
        audio = st.get("health", {}).get("audio", {})
        sig = (tuple((s["name"], s["default"], s["mute"]) for s in audio.get("sinks", [])),
               tuple((s["name"], s["default"], s["mute"]) for s in audio.get("sources", [])))
        if sig != self._sig:
            self._sig = sig
            clear(self.outs_box)
            for s in audio.get("sinks", []):
                n = s["name"]
                self.outs_box.append(self._row(
                    dev_name(s["description"]), n, max(0, s["volume_percent"]), s["mute"],
                    lambda v, n=n: be.set_volume("sink", n, v), lambda m, n=n: be.set_mute("sink", n, m),
                    s["default"], lambda n=n: be.set_default("sink", n),
                    device_icon_widget(n, s["description"], "sink")))
            clear(self.ins_box)
            for s in audio.get("sources", []):
                n = s["name"]
                self.ins_box.append(self._row(
                    dev_name(s["description"]), n, max(0, s["volume_percent"]), s["mute"],
                    lambda v, n=n: be.set_volume("source", n, v), lambda m, n=n: be.set_mute("source", n, m),
                    s["default"], lambda n=n: be.set_default("source", n),
                    device_icon_widget(n, s["description"], "source")))
        be.run_async(be.sink_inputs, self._apps)

    def _apps(self, inputs, err):
        clear(self.apps_box)
        shown = 0
        for i in inputs or []:
            props = i.get("properties", {})
            media = props.get("media.name", "")
            if "Atlas" in media:
                continue
            vols = [v.get("value", 0) for v in i.get("volume", {}).values()]
            pct = (sum(vols) / len(vols) * 100 / 65536) if vols else 100
            idx = i["index"]
            node = props.get("node.name", "")
            title = props.get("application.name") or media or node or "?"
            sub = media if media != title else node
            gicon = app_gicon(props.get("application.icon_name"), props.get("pipewire.access.portal.app_id"),
                              props.get("application.id"), props.get("application.process.binary"),
                              props.get("application.name"),
                              node.replace(".", "_").replace("-", "_").split("_")[0])
            self.apps_box.append(self._row(title, sub, pct, i.get("mute", False),
                                           lambda v, idx=idx: be.set_input_volume(idx, v),
                                           lambda m, idx=idx: be.set_input_mute(idx, m),
                                           lead=app_icon_widget(gicon)))
            shown += 1
        if not shown:
            self.apps_box.append(lbl(tr("Ninguna aplicación está reproduciendo."), ["dim", "small"]))


# --- Recuperación ----------------------------------------------------------------

class RecoverPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        self.running = False
        box = page_box()
        box.append(page_header(tr("Recuperación"), tr("Diagnóstico funcional y recuperación escalonada (BUG-001: audio "
                                               "perdido tras suspender)."),
                                               "atlas-recover-symbolic"))
        act = panel()
        row = Gtk.Box(spacing=8)
        self.btn_check = Gtk.Button(css_classes=["big-button"])
        self.btn_check.set_child(Adw.ButtonContent(icon_name="atlas-diag-symbolic", label=tr("Comprobar")))
        self.btn_check.connect("clicked", lambda *_: self.run(["check"]))
        row.append(self.btn_check)
        self.btn_rec = Gtk.Button(css_classes=["big-button", "suggested-action"])
        self.btn_rec.set_child(Adw.ButtonContent(icon_name="atlas-recover-symbolic", label=tr("Recuperar")))
        self.btn_rec.connect("clicked", lambda *_: self.run(["recover"]))
        row.append(self.btn_rec)
        self.btn_force = Gtk.Button(css_classes=["big-button"])
        self.btn_force.set_child(Adw.ButtonContent(icon_name="atlas-warn-symbolic", label=tr("Forzar (se oye mal)")))
        self.btn_force.set_tooltip_text(tr("Ejecuta la escalera aunque la sonda diga que todo va bien"))
        self.btn_force.connect("clicked", lambda *_: self.run(["recover", "--force"]))
        row.append(self.btn_force)
        tone = Gtk.Button(css_classes=["big-button"])
        tone.set_child(Adw.ButtonContent(icon_name="media-playback-start-symbolic", label=tr("Tono de prueba")))
        tone.connect("clicked", lambda *_: self.win.test_tone())
        row.append(tone)
        row.append(Gtk.Box(hexpand=True))
        rep = Gtk.Button()
        rep.set_child(Adw.ButtonContent(icon_name="document-save-symbolic", label=tr("Crear informe")))
        rep.connect("clicked", self._report)
        row.append(rep)
        act.append(row)
        act.append(lbl(tr("Escalera: 1 · reabrir la tarjeta → 2 · reiniciar pipewire-pulse → 3 · reiniciar PipeWire "
                       "completo y reparar el portal. Tras cada paso se verifica en hardware y solo se sube si "
                       "sigue fallando."), ["dim", "small"], wrap=True))
        self.log = Gtk.TextView(editable=False, monospace=True, cursor_visible=False, wrap_mode=Gtk.WrapMode.WORD_CHAR,
                                top_margin=10, bottom_margin=10, left_margin=12, right_margin=12)
        sw = Gtk.ScrolledWindow(min_content_height=220, css_classes=["log"])
        sw.set_child(self.log)
        act.append(sw)
        box.append(act)

        prot = panel(tr("Protección al suspender"), icon_name="atlas-shield-symbolic")
        self.sw_watch = self._switch(prot, tr("Daemon de Atlas (audio-profile-watch)"),
                                     tr("Vigila la suspensión y aplica los perfiles automáticos."), self._watch)
        self.sw_quiesce = self._switch(prot, tr("Cerrar la tarjeta antes de dormir"),
                                       tr("Evita que el DMA quede atascado al reanudar (causa de BUG-001)."),
                                       lambda on: be.conf_set("watch.quiesce_before_sleep", "yes" if on else "no"))
        self.sw_auto = self._switch(prot, tr("Verificar y recuperar al reanudar"), "",
                                    lambda on: be.conf_set("watch.auto_recover", "yes" if on else "no"))
        self.sw_notify = self._switch(prot, tr("Avisarme si no se pudo recuperar"), "",
                                      lambda on: be.conf_set("watch.notify", "yes" if on else "no"))
        box.append(prot)

        hist = panel(tr("Historial de reanudaciones y recuperaciones"), icon_name="atlas-latency-symbolic")
        self.hist_sum = lbl("", ["dim"], wrap=True)
        hist.append(self.hist_sum)
        self.hist = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        hist.append(self.hist)
        box.append(hist)
        self.append(scrolled(box))

    def _switch(self, parent, title, sub, fn):
        r = Gtk.Box(spacing=8, css_classes=["check-row"])
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title))
        if sub:
            col.append(lbl(sub, ["dim", "small"], wrap=True))
        r.append(col)
        s = Gtk.Switch(valign=Gtk.Align.CENTER)
        s.connect("notify::active", lambda w, _p: None if self._upd else fn(w.get_active()))
        r.append(s)
        parent.append(r)
        return s

    def _watch(self, on):
        be.run_async(be.watch_enable, lambda r, e: (
            self.win.toast(tr("Daemon activado") if on else tr("Daemon detenido")) if r and r.returncode == 0
            else self.win.toast((r.stderr.strip() if r else str(e)) or tr("No se pudo cambiar el servicio")),
            self.win.refresh_watch()), on)

    def update_settings(self, w):
        self._upd = True
        self.sw_watch.set_active(bool(w.get("active")))
        self.sw_watch.set_sensitive(bool(w.get("loaded")))
        self.sw_quiesce.set_active(be.conf_get("watch.quiesce_before_sleep", "yes") == "yes")
        self.sw_auto.set_active(be.conf_get("watch.auto_recover", "yes") == "yes")
        self.sw_notify.set_active(be.conf_get("watch.notify", "yes") == "yes")
        self._upd = False

    def write(self, text, tag=None):
        buf = self.log.get_buffer()
        buf.insert(buf.get_end_iter(), text + "\n")
        mark = buf.create_mark(None, buf.get_end_iter(), False)
        self.log.scroll_mark_onscreen(mark)

    def run(self, args):
        if self.running:
            return
        self.running = True
        for b in (self.btn_check, self.btn_rec, self.btn_force):
            b.set_sensitive(False)
        self.log.get_buffer().set_text("")
        self.write(f"$ audio-profile {' '.join(args)}")
        if args[0] == "check":
            be.run_async(lambda: be.run("check", timeout=20), self._checked)
            return
        icons = {"ok": "✓", "fail": "✗", "warn": "⚠", "info": "·"}

        def line(ev):
            k = ev.get("event")
            if k == "level":
                self.write(tr("\n== Nivel {0}: {1} ==").format(ev.get('level'), ev.get('message')))
            elif k == "result":
                ok = ev.get('message') == 'recovered'
                self.write(tr("\nResultado: recuperado") if ok else tr("\nResultado: SIN RECUPERAR"))
            else:
                self.write(f"  {icons.get(k, '·')} {ev.get('message')}")

        be.stream_lines(args, line, self._done)

    def _checked(self, r, err):
        if err:
            self.write(f"✗ {err}")
        else:
            for k, name in (("services", tr("Servicios")), ("connection", tr("Conexión")), ("hardware", tr("Hardware")),
                            ("acoustic", tr("Acústica"))):
                d = r["levels"][k]
                ic = {"ok": "✓", "warn": "⚠", "fail": "✗"}.get(d["level"], "?")
                self.write(f"  {ic} {name:<10} {d['detail']}")
        self._done(0)

    def _done(self, rc):
        self.running = False
        for b in (self.btn_check, self.btn_rec, self.btn_force):
            b.set_sensitive(True)
        self.win.refresh()
        self.load_history()

    def _report(self, *_):
        be.run_async(be.report, lambda r, e: self.win.toast(tr("Informe: {0}").format(r['report']) if r else str(e)))

    def load_history(self):
        be.run_async(be.history, self._hist)

    def _hist(self, items, err):
        clear(self.hist)
        items = list(reversed(items or []))
        resumes = [i for i in items if i.get("trigger") == "resume"]
        clean = sum(1 for i in resumes if i.get("final_ok") and not i.get("steps"))
        self.hist_sum.set_label(
            tr("{0} reanudación(es) registradas · {1} sanas sin necesitar acción · {2} con audio al final. "
               "BUG-001 se considera cerrado tras varios ciclos seguidos sanos sin acción.").format(
                len(resumes), clean, sum(1 for i in resumes if i.get('final_ok'))))
        for it in items[:30]:
            r = Gtk.Box(spacing=10, css_classes=["check-row"])
            ok = it.get("final_ok")
            r.append(icon("atlas-ok-symbolic" if ok else "atlas-fail-symbolic", 16,
                          ["icon-ok" if ok else "icon-fail"]))
            r.append(lbl(it.get("time", "")[:19].replace("T", " "), ["mono", "small"]))
            r.append(pill({"resume": tr("reanudación"), "manual": "manual", "gui": "manual"}.get(it.get("trigger"),
                                                                                           it.get("trigger", "")),
                          "accent" if it.get("trigger") == "resume" else ""))
            steps = it.get("steps") or []
            if it.get("dry_run"):
                desc = tr("simulación")
            elif not steps:
                desc = tr("sano, sin acciones")
            else:
                desc = " → ".join(f"{s['action']}{'✓' if s['ok'] else '✗'}" for s in steps)
            r.append(lbl(desc, ["mono", "small"], hexpand=True, ellipsize=Pango.EllipsizeMode.END))
            r.append(lbl(it.get("initial_probe", ""), ["dim", "small"]))
            self.hist.append(r)
        if not items:
            self.hist.append(lbl(tr("Sin historial todavía. Cada reanudación quedará registrada aquí."), ["dim"]))


# --- Hardware ---------------------------------------------------------------------

class HardwarePage(Gtk.Box):
    MATCH: ClassVar[dict] = {"unique": (tr("registrada"), "ok"), "none": (tr("no registrada"), "unknown"),
             "partial": (tr("posible coincidencia"), "warn"), "ambiguous": (tr("ambigua"), "fail")}

    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        box = page_box()
        hdr = Gtk.Box(spacing=12)
        hdr.append(page_header(tr("Hardware"), tr("Tarjetas detectadas y su ficha en la Hardware DB. La identidad es "
                                           "estable (PCI/USB + códec), no los números temporales de PipeWire."),
                                           "atlas-hardware-symbolic"))
        hdr.get_first_child().set_hexpand(True)
        val = Gtk.Button(valign=Gtk.Align.CENTER)
        val.set_child(Adw.ButtonContent(icon_name="atlas-ok-symbolic", label=tr("Validar base de datos")))
        val.connect("clicked", self._validate)
        hdr.append(val)
        box.append(hdr)
        self.list = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        box.append(self.list)
        self.append(scrolled(box))

    def load(self):
        be.run_async(be.devices, self._loaded)

    def _loaded(self, devs, err):
        if devs:
            set_card_names(devs)
        clear(self.list)
        if err:
            self.list.append(lbl(str(err), ["warnbox"]))
            return
        for d in devs:
            hw = d["hardware"]
            p = panel()
            top = Gtk.Box(spacing=10)
            caps = d.get("capabilities", {})
            name = d.get("description") or hw["longname"]
            kind_icon = ("atlas-dev-webcam" if "webcam" in name.lower() else
                         "atlas-dev-display" if caps.get("hdmi") and not caps.get("capture") else
                         "atlas-dev-soundcard")
            top.append(app_icon_widget(Gio.ThemedIcon.new(kind_icon), size=40))
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
            col.append(lbl(d.get("display_name") or short_dev(d.get("description") or hw["longname"]),
                           ["section-title"],
                           ellipsize=Pango.EllipsizeMode.END))
            col.append(lbl(f"{hw['stable_key']}  ·  {hw['codec'] or hw['longname']}", ["mono", "small", "dim"]))
            top.append(col)
            txt, kind = self.MATCH.get(d["match"], (d["match"], ""))
            top.append(pill(f"{d['db_id']} · {txt}" if d["db_id"] else txt, kind))
            p.append(top)
            info = Gtk.Box(spacing=8)
            info.append(pill(f"ALSA {hw['alsa_card']}"))
            info.append(pill(hw["driver"] or "?"))
            if d.get("active_profile"):
                info.append(pill(d["active_profile"] if d["active_profile"] != "off" else tr("apagada")))
            caps = d.get("capabilities", {})
            if caps.get("max_output_channels"):
                info.append(pill(tr("{0} canales").format(caps['max_output_channels'])))
            if caps.get("capture"):
                info.append(pill(tr("entrada")))
            if caps.get("spdif"):
                info.append(pill("S/PDIF"))
            if caps.get("hdmi"):
                info.append(pill("HDMI"))
            info.append(Gtk.Box(hexpand=True))
            card = hw["alsa_card"]
            if d["match"] == "unique":
                b = Gtk.Button(label=tr("Ver ficha"))
                b.connect("clicked", lambda *_, i=d["db_id"]: self._info(i))
                info.append(b)
            elif d["match"] == "partial":
                b = Gtk.Button(label=tr("Es la misma que {0}").format(d['db_id']))
                b.connect("clicked", lambda *_, c=card, i=d["db_id"]: self._register(c, ["--link", i]))
                info.append(b)
                b2 = Gtk.Button(label=tr("Registrar como nueva"))
                b2.connect("clicked", lambda *_, c=card: self._register(c, ["--new"]))
                info.append(b2)
            elif d["match"] == "none":
                b = Gtk.Button(label=tr("Registrar"), css_classes=["suggested-action"])
                b.connect("clicked", lambda *_, c=card: self._register(c, []))
                info.append(b)
            p.append(info)
            if hw.get("missing"):
                p.append(lbl(tr("No se pudieron leer: {0}. Obténlos con: udevadm info -a "
                                "/sys/class/sound/card{1}").format(hw['missing'], card), ["warnbox"], wrap=True))
            self.list.append(p)

    def _register(self, card, extra):
        be.run_async(be.hardware_register, lambda r, e: (self.win.toast(r[1] if r else str(e)), self.load()),
                     card, extra)

    def _info(self, hw_id):
        def shown(info, err):
            if err:
                self.win.toast(str(err))
                return
            body = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
            body.append(lbl(f"{info['name']} · {info.get('chip', '')}", ["section-title"]))
            if info.get("speakers"):
                body.append(lbl(tr("Altavoces: {0}").format(info['speakers']), ["dim"]))
            if info.get("quirks"):
                body.append(lbl(f"Quirks: {info['quirks']}", ["mono", "small"]))
            if info.get("dsp_presets"):
                body.append(lbl(tr("Presets DSP: {0}").format(info['dsp_presets']), ["small"], wrap=True))
            kb = info.get("known_bugs") or {}
            for b in kb.get("known_bugs", []):
                card = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4, css_classes=["tile"])
                h = Gtk.Box(spacing=8)
                h.append(lbl(b.get("id", ""), ["mono"], hexpand=True))
                sev = b.get("severity", "")
                h.append(pill(sev, "fail" if sev == "high" else ("warn" if sev in ("important", "warning") else "")))
                card.append(h)
                card.append(lbl(b.get("description", ""), wrap=True))
                card.append(lbl("→ " + b.get("workaround", ""), ["dim", "small"], wrap=True))
                body.append(card)
            for n in kb.get("notes", []):
                body.append(lbl("· " + n, ["dim", "small"], wrap=True))
            sw = Gtk.ScrolledWindow(min_content_height=360, min_content_width=560)
            sw.set_child(body)
            dlg = Adw.AlertDialog(heading=tr("Hardware DB · {0}").format(hw_id))
            dlg.set_extra_child(sw)
            dlg.add_response("close", tr("Cerrar"))
            dlg.present(self.win)

        be.run_async(be.hardware_info, shown, hw_id)

    def _validate(self, *_):
        def done(r, err):
            if err:
                self.win.toast(str(err))
                return
            if not r["errors"] and not r["warnings"]:
                self.win.toast(tr("Hardware DB correcta ({0} entradas)").format(r['entries']))
                return
            body = "\n".join(f"{'✗' if i['level'] == 'error' else '⚠'} {i['where']}: {i['message']}"
                             for i in r["issues"])
            dlg = Adw.AlertDialog(heading=tr("Validación de la Hardware DB"), body=body)
            dlg.add_response("close", tr("Cerrar"))
            dlg.present(self.win)

        be.run_async(be.hardware_validate, done)


# --- Diagnóstico ------------------------------------------------------------------

class DiagPage(Gtk.Box):
    SECTIONS: ClassVar[dict] = {"servicios": tr("Servicios"), "audio": tr("Audio"), "pipewire": "PipeWire",
                                "hardware": tr("Hardware"),
                "kernel": tr("Kernel"), "bug-001": tr("BUG-001 · suspensión"), "perfiles": tr("Perfiles")}
    SECTION_ICONS: ClassVar[dict] = {"servicios": "atlas-services-symbolic", "audio": "atlas-acoustic-symbolic",
                                     "pipewire": "atlas-latency-symbolic", "hardware": "atlas-hardware-symbolic",
                                     "kernel": "emblem-system-symbolic", "bug-001": "atlas-shield-symbolic",
                                     "perfiles": "atlas-profiles-symbolic", "ecualizador": "atlas-eq-symbolic"}

    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        box = page_box()
        hdr = Gtk.Box(spacing=12)
        hdr.append(page_header(tr("Diagnóstico"), tr("Comprobación completa con el comando exacto para cada arreglo."),
                                              "atlas-diag-symbolic"))
        hdr.get_first_child().set_hexpand(True)
        self.summary = pill("…")
        self.summary.set_valign(Gtk.Align.CENTER)
        hdr.append(self.summary)
        again = Gtk.Button(valign=Gtk.Align.CENTER)
        again.set_child(Adw.ButtonContent(icon_name="view-refresh-symbolic", label=tr("Ejecutar de nuevo")))
        again.connect("clicked", lambda *_: self.load())
        hdr.append(again)
        box.append(hdr)
        self.body = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12)
        box.append(self.body)
        self.append(scrolled(box))

    def load(self):
        clear(self.body)
        self.body.append(Adw.Spinner(halign=Gtk.Align.CENTER, width_request=32, height_request=32))
        be.run_async(be.doctor, self._loaded)

    def _loaded(self, r, err):
        clear(self.body)
        if err:
            self.body.append(lbl(str(err), ["warnbox"], wrap=True))
            return
        f, w = r["fails"], r["warnings"]
        self.summary.set_label(tr("{0} fallo(s) · {1} aviso(s)").format(f, w))
        self.summary.set_css_classes(["pill", "fail" if f else ("warn" if w else "ok")])
        groups = {}
        for c in r["checks"]:
            groups.setdefault(c["section"], []).append(c)
        for sec, checks in groups.items():
            p = panel(self.SECTIONS.get(sec, sec), spacing=0,
                      icon_name=self.SECTION_ICONS.get(sec, "atlas-diag-symbolic"))
            for c in checks:
                row = Gtk.Box(spacing=12, css_classes=["check-row"])
                row.append(icon(LEVEL_ICON.get(c["level"], LEVEL_ICON["unknown"]), 18, [f"icon-{c['level']}"]))
                col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4, hexpand=True)
                col.append(lbl(c["title"]))
                if c["detail"]:
                    col.append(lbl(with_card_names(c["detail"]), ["dim", "small"], wrap=True,
                                   wrap_mode=Pango.WrapMode.WORD_CHAR))
                if c["fix"]:
                    fx = Gtk.Box(spacing=6)
                    fx.append(lbl(c["fix"], ["fix"], hexpand=True, selectable=True, wrap=True,
                                  wrap_mode=Pango.WrapMode.WORD_CHAR))
                    cp = Gtk.Button(icon_name="edit-copy-symbolic", valign=Gtk.Align.CENTER, tooltip_text=tr("Copiar"))
                    cp.connect("clicked", lambda *_, t=c["fix"]: self.win.copy(t))
                    fx.append(cp)
                    col.append(fx)
                row.append(col)
                p.append(row)
            self.body.append(p)


# --- Ventana ------------------------------------------------------------------------

# --- Opciones -----------------------------------------------------------------

def last_line(r, err) -> str:
    """Última línea de una respuesta de la CLI (o el error)."""
    if err:
        return str(err)
    text = (r[1] if isinstance(r, tuple) else str(r or "")).strip()
    return text.splitlines()[-1] if text else tr("Hecho")


class OptionsPage(Gtk.Box):
    """Interruptores de todo lo que no es un perfil: EasyEffects, mezcla a 5 altavoces,
    5.1 directo, bajar la música, noche, crossfeed, bandeja, móvil y copia de ajustes."""

    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        self.sw = {}
        box = page_box()
        box.append(page_header(tr("Opciones"), tr("EasyEffects, cómo se reparte la música, horarios y acceso rápido."),
                               "emblem-system-symbolic"))

        ee = panel("EasyEffects", icon_name="atlas-effects-symbolic",
                   subtitle=tr("El ecualizador según lo que suena vive en EasyEffects. Atlas lo arranca sin el fallo "
                            "de Qt que lo dejaba congelado y lo reinicia solo si se bloquea."))
        st = Gtk.Box(spacing=8)
        self.ee_lbl = lbl("—", ["dim"], hexpand=True, wrap=True)
        st.append(self.ee_lbl)
        rb = Gtk.Button(label=tr("Reiniciar ahora"))
        rb.connect("clicked", lambda *_: self._run(be.ee_restart, tr("Reiniciando EasyEffects…")))
        st.append(rb)
        ee.append(st)
        self._row(ee, "ee_auto", tr("Abrir al iniciar sesión"), tr("En segundo plano, sin ventana."),
                  lambda on: self._run(be.ee_autostart, None, on))
        self._row(ee, "ee_watch", tr("Vigilar y reiniciar si se bloquea"), tr("Lo comprueba cada dos minutos."),
                  lambda on: self._run(be.ee_watchdog, None, on))
        box.append(ee)

        spk = panel(tr("Altavoces y vídeo"), icon_name="audio-speakers-symbolic")
        self._row(spk, "upmix", tr("Música en todos los altavoces"),
                  tr("Lo que suena igual en los dos canales (la voz) va al central y el ambiente a los traseros, "
                  "como un decodificador Pro Logic II. Solo con los altavoces; activarlo reinicia EasyEffects."),
                  lambda on: self._run(be.feature_set, tr("Reiniciando EasyEffects…"), "upmix", on))
        mr = Gtk.Box(spacing=10)
        mr.append(lbl(tr("Modo"), ["dim"]))
        self.up_mode = Gtk.DropDown.new_from_strings([tr("Suave: voz delante y ambiente discreto detrás"),
                                                      tr("Fiesta: los traseros casi al nivel de los frontales")])
        self.up_mode.set_hexpand(True)
        self.up_mode.connect("notify::selected", lambda d, _p: None if self._upd else self._run(
            be.upmix_mode, None, "fiesta" if d.get_selected() == 1 else "suave"))
        mr.append(self.up_mode)
        spk.append(mr)
        self._row(spk, "surround", tr("5.1 directo para vídeo y juegos"),
                  tr("Los reproductores de vídeo (mpv, VLC, Kodi…) y los juegos de Wine/Proton van a la tarjeta sin "
                  "pasar por EasyEffects: el 5.1 de una película o de un juego llega con sus 6 canales en vez de "
                  "mezclado a estéreo."),
                  lambda on: self._run(be.feature_set, tr("Reiniciando EasyEffects…"), "surround", on))
        self.sur_apps = lbl("", ["dim", "small"], wrap=True)
        spk.append(self.sur_apps)
        box.append(spk)

        mus = panel(tr("Música"), icon_name="atlas-mixer-symbolic")
        self._row(mus, "duck", tr("Bajar música y juegos en llamadas"),
                  tr("En una llamada (Discord, o WhatsApp Web y Meet en el navegador) los juegos y la música de MPD "
                  "bajan solo mientras alguien habla y vuelven tras 4 s de silencio; con un vídeo baja la música. "
                  "Si cambias tú el volumen durante la llamada, Atlas ya no lo toca."),
                  lambda on: self._run(be.feature_set, None, "duck", on))
        dl = Gtk.Box(spacing=10)
        dl.append(lbl(tr("Baja al"), ["dim"]))
        self.duck_sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 5, 90, 5)
        self.duck_sc.set_hexpand(True)
        self.duck_sc.set_draw_value(False)
        self.duck_sc.add_css_class("accent")
        self.duck_val = lbl("30 %", ["fx-value"], width_chars=5)
        self._duck_deb = Debounce(400, lambda v: be.run_async(be.duck_level, lambda *_: None, v))
        self.duck_sc.connect("value-changed", self._duck_moved)
        dl.append(self.duck_sc)
        dl.append(self.duck_val)
        mus.append(dl)
        box.append(mus)

        sv = panel("Smart Volume", icon_name="atlas-mixer-symbolic")
        self._row(sv, "smartvol", tr("Nivelar el volumen (Smart Volume)"),
                  tr("Sube lo que suena flojo y baja lo fuerte en toda la mezcla: si entra un vídeo encima de la "
                  "música, la música queda debajo pero se sigue oyendo. Si la tarjeta lo trae (Sound Blaster), "
                  "lo hace su chip; si no, Atlas lo hace por software. En los juegos se pausa."),
                  lambda on: self._run(be.feature_set, None, "smartvol", on))
        self.sv_engine = lbl("", ["dim", "small"], wrap=True)
        sv.append(self.sv_engine)
        smr = Gtk.Box(spacing=10)
        smr.append(lbl(tr("Modo"), ["dim"]))
        self.sv_mode = Gtk.DropDown.new_from_strings(["Normal", tr("Fuerte"), tr("Noche")])
        self.sv_mode.connect("notify::selected", self._sv_mode_changed)
        smr.append(self.sv_mode)
        sv.append(smr)
        slr = Gtk.Box(spacing=10)
        slr.append(lbl(tr("Nivel"), ["dim"]))
        self.sv_sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 100, 1)
        self.sv_sc.set_hexpand(True)
        self.sv_sc.set_draw_value(False)
        self.sv_sc.add_css_class("accent")
        self.sv_val = lbl("74", ["fx-value"], width_chars=4)
        self._sv_deb = Debounce(500, lambda v: be.run_async(be.smartvol_level, lambda *_: None, v))
        self.sv_sc.connect("value-changed", self._sv_moved)
        slr.append(self.sv_sc)
        slr.append(self.sv_val)
        self.sv_level_row = slr
        sv.append(slr)
        box.append(sv)

        night = panel(tr("Noche"), icon_name="weather-clear-night-symbolic")
        self._row(night, "night", tr("Perfil de noche por horario"),
                  tr("En ese horario, música, vídeo y navegación usan el perfil Noche (menos graves y picos más "
                  "suaves). Los juegos conservan el suyo."),
                  lambda on: self._run(be.feature_set, None, "night", on))
        hr = Gtk.Box(spacing=8)
        hr.append(lbl(tr("De"), ["dim"]))
        self.n_start = Gtk.Entry(width_chars=6, max_length=5, placeholder_text="23:00")
        hr.append(self.n_start)
        hr.append(lbl(tr("a"), ["dim"]))
        self.n_end = Gtk.Entry(width_chars=6, max_length=5, placeholder_text="07:00")
        hr.append(self.n_end)
        hb = Gtk.Button(label=tr("Guardar horario"))
        hb.connect("clicked", self._save_hours)
        hr.append(hb)
        night.append(hr)
        box.append(night)

        hp = panel(tr("Auriculares"), icon_name="audio-headphones-symbolic")
        self._row(hp, "crossfeed", tr("Crossfeed"),
                  tr("Mezcla un poco de cada canal en el otro, como pasa con altavoces: la música deja de sonar "
                  "«dentro de la cabeza». Solo con auriculares."),
                  lambda on: self._run(be.crossfeed, None, on))
        box.append(hp)

        acc = panel(tr("Acceso rápido"), icon_name="input-keyboard-symbolic",
                    subtitle=tr("Atajos en sway: $mod+Shift+a y una tecla (u: 5 altavoces, d: 5.1 directo, b: bajar "
                             "música, z: noche, k: reiniciar EasyEffects, h: auriculares…)."))
        self._row(acc, "tray", tr("Icono en la bandeja"), tr("Perfil, salida y estas opciones desde la barra."),
                  lambda on: self._run(be.feature_set, None, "tray", on))
        self._row(acc, "remote", tr("Control desde el móvil"),
                  tr("Una página para el móvil en tu red local: volumen, música, salida y perfiles. Pide una clave "
                  "que va en el enlace; nadie fuera de tu red puede abrirla."),
                  lambda on: self._run(be.feature_set, None, "remote", on))
        ur = Gtk.Box(spacing=8)
        self.url = lbl("", ["mono", "small"], hexpand=True, selectable=True, wrap=True)
        ur.append(self.url)
        self.copy_btn = Gtk.Button(icon_name="edit-copy-symbolic", tooltip_text=tr("Copiar el enlace"))
        self.copy_btn.connect("clicked", lambda *_: (self.get_clipboard().set(self.url.get_label()),
                                                     self.win.toast(tr("Enlace copiado"))))
        ur.append(self.copy_btn)
        nk = Gtk.Button(label=tr("Clave nueva"), tooltip_text=tr("El enlace anterior deja de funcionar"))
        nk.connect("clicked", lambda *_: self._run(be.remote_new_key, None))
        ur.append(nk)
        self.url_row = ur
        acc.append(ur)
        box.append(acc)

        lang = panel(tr("Idioma"), icon_name="preferences-desktop-locale-symbolic",
                     subtitle=tr("El de la ventana, la bandeja, la página del móvil y los mensajes de "
                                 "audio-profile. Se aplica al volver a abrir Atlas Audio."))
        lr = Gtk.Box(spacing=10)
        lr.append(lbl(tr("Idioma"), ["dim"], hexpand=True))
        self.lang_dd = Gtk.DropDown.new_from_strings([LANG_NAMES[k] for k in i18n.SETTINGS])
        self.lang_dd.set_selected(i18n.SETTINGS.index(i18n.setting()))
        self.lang_dd.connect("notify::selected", self._lang_changed)
        lr.append(self.lang_dd)
        lang.append(lr)
        box.append(lang)

        tsec = panel(tr("Tus ajustes"), icon_name="document-save-symbolic",
                   subtitle=tr("Guarda en un archivo tu configuración de Atlas y tus presets de EasyEffects, para "
                            "otro PC o una instalación nueva. Al importar, los de ahora se guardan antes."))
        trb = Gtk.Box(spacing=8)
        ex = Gtk.Button(label=tr("Exportar…"))
        ex.connect("clicked", self._export)
        trb.append(ex)
        im = Gtk.Button(label=tr("Importar…"))
        im.connect("clicked", self._import)
        trb.append(im)
        tsec.append(trb)
        box.append(tsec)
        self.append(scrolled(box))

    def _lang_changed(self, dd, _p):
        setting = i18n.SETTINGS[dd.get_selected()]

        def done(_r, err):
            if err:
                self.win.toast(err)
                return
            t = Adw.Toast(title=tr("Idioma guardado: se verá al volver a abrir Atlas Audio"), timeout=8,
                          button_label=tr("Reabrir ahora"))
            t.connect("button-clicked", lambda *_: reopen("options"))
            self.win.toasts.add_toast(t)
        be.run_async(be.lang_set, done, setting)

    # --- filas ---
    def _row(self, parent, key, title, sub, on_change):
        r = Gtk.Box(spacing=12, css_classes=["check-row"])
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title))
        col.append(lbl(sub, ["dim", "small"], wrap=True))
        r.append(col)
        sw = Gtk.Switch(valign=Gtk.Align.CENTER)
        sw.connect("notify::active", lambda s, _p: None if self._upd else on_change(s.get_active()))
        r.append(sw)
        parent.append(r)
        self.sw[key] = sw

    def _run(self, fn, pending, *args):
        if pending:
            self.win.toast(pending)
        be.run_async(fn, lambda r, e: (self.win.toast(last_line(r, e)), self.load()), *args)

    def _duck_moved(self, sc):
        v = int(sc.get_value())
        self.duck_val.set_label(f"{v} %")
        if not self._upd:
            self._duck_deb(v)

    def _sv_moved(self, sc):
        v = int(sc.get_value())
        self.sv_val.set_label(str(v))
        if not self._upd:
            self._sv_deb(v)

    def _sv_mode_changed(self, dd, _p):
        modes = ("normal", "loud", "night")
        self.sv_level_row.set_sensitive(dd.get_selected() == 0)   # el nivel solo cuenta en Normal
        if not self._upd:
            self._run(be.smartvol_mode, None, modes[dd.get_selected()])

    def _save_hours(self, *_):
        a, b = self.n_start.get_text().strip(), self.n_end.get_text().strip()
        self._run(be.night_hours, None, a, b)

    # --- estado ---
    def load(self):
        def read():
            st = {k: be.feature_status(k)
                  for k in ("ee", "upmix", "surround", "duck", "night", "tray", "remote", "smartvol")}
            st["eq"] = be.eq_status()
            return st
        be.run_async(read, self._show)

    def _show(self, st, err):
        if err or not st:
            return
        self._upd = True
        try:
            ee = st["ee"]
            text = {"running": tr("Abierto y responde"), "stuck": tr("Bloqueado (no responde)"),
                    "closed": tr("Cerrado"), "missing": tr("No instalado")}.get(ee.get("state"), "—")
            self.ee_lbl.set_label(text + ("" if ee.get("service") else tr(" · servicio sin instalar (make install)")))
            self.sw["ee_auto"].set_active(bool(ee.get("autostart")))
            self.sw["ee_watch"].set_active(bool(ee.get("watchdog")))
            for k in ("upmix", "surround", "duck", "night", "tray", "remote"):
                self.sw[k].set_active(bool(st[k].get("enabled")))
            self.up_mode.set_selected(1 if st["upmix"].get("mode") == "fiesta" else 0)
            self.sur_apps.set_label(tr("Programas: {0}").format(st["surround"].get("apps", "").replace(",", ", ")))
            self.duck_sc.set_value(st["duck"].get("level") or 30)
            self.duck_val.set_label(f"{int(self.duck_sc.get_value())} %")
            sv = st["smartvol"]
            self.sw["smartvol"].set_active(bool(sv.get("enabled", True)))
            mode = {"normal": 0, "loud": 1, "night": 2}.get(sv.get("mode"), 0)
            self.sv_mode.set_selected(mode)
            self.sv_level_row.set_sensitive(mode == 0)
            self.sv_sc.set_value(sv.get("level", 74))
            self.sv_val.set_label(str(int(self.sv_sc.get_value())))
            if sv.get("engine") == "hardware":
                eng = tr("Lo hace el chip de la tarjeta (se guarda con tu volumen).")
            else:
                eng = tr("Lo hace Atlas por software, en EasyEffects.")
                if sv.get("game_paused"):
                    eng += tr(" Ahora en pausa: perfil de juego.")
            self.sv_engine.set_label(eng)
            if not self.n_start.has_focus():
                self.n_start.set_text(st["night"].get("start", ""))
            if not self.n_end.has_focus():
                self.n_end.set_text(st["night"].get("end", ""))
            self.sw["crossfeed"].set_active(bool((st["eq"] or {}).get("tune", {}).get("crossfeed")))
            url = st["remote"].get("url", "") if st["remote"].get("active") else ""
            self.url.set_label(url)
            self.url_row.set_visible(bool(url))
        finally:
            self._upd = False

    # --- exportar / importar ---
    def _export(self, *_):
        d = Gtk.FileDialog(title=tr("Exportar ajustes"), initial_name="atlas-ajustes.tar.gz")
        d.save(self.win, None, self._export_done)

    def _export_done(self, d, res):
        try:
            f = d.save_finish(res)
        except GLib.Error:
            return
        self._run(be.settings_export, tr("Exportando…"), f.get_path())

    def _import(self, *_):
        d = Gtk.FileDialog(title=tr("Importar ajustes"))
        filt = Gtk.FileFilter(name=tr("Ajustes de Atlas (.tar.gz)"))
        filt.add_pattern("*.tar.gz")
        store = Gio.ListStore.new(Gtk.FileFilter)
        store.append(filt)
        d.set_filters(store)
        d.open(self.win, None, self._import_done)

    def _import_done(self, d, res):
        try:
            f = d.open_finish(res)
        except GLib.Error:
            return
        self._run(be.settings_import, tr("Importando…"), f.get_path())


class MainWindow(Adw.ApplicationWindow):
    PAGES = (("home", tr("Inicio"), "go-home-symbolic"),
             ("profiles", tr("Perfiles"), "atlas-profiles-symbolic"),
             ("effects", tr("Efectos"), "atlas-effects-symbolic"),
             ("eq", tr("Ecualizador"), "atlas-eq-symbolic"),
             ("speakers", tr("Altavoces"), "audio-speakers-symbolic"),
             ("mixer", tr("Mezclador"), "atlas-mixer-symbolic"),
             ("options", tr("Opciones"), "emblem-system-symbolic"),
             ("recover", tr("Recuperación"), "atlas-recover-symbolic"),
             ("hardware", tr("Hardware"), "atlas-hardware-symbolic"),
             ("diag", tr("Diagnóstico"), "atlas-diag-symbolic"))
    GROUPS: ClassVar[dict] = {"home": "AUDIO", "recover": tr("SISTEMA")}

    def __init__(self, app):
        super().__init__(application=app, title="Atlas Audio", default_width=1280, default_height=880)
        self.add_css_class("atlas")
        self.status = {}
        self.auto = {}
        self.watch = {}
        self.profiles = []
        self.dsp = None
        self.default_sink = None
        self._busy = False
        self._out_busy = False

        self.toasts = Adw.ToastOverlay()
        view = Adw.ToolbarView()
        hb = Adw.HeaderBar()
        tbox = Gtk.Box(spacing=10)
        # el logo por su nombre fijo (no por APP_ID: una copia de pruebas con otro id se quedaba sin él)
        tbox.append(icon(LOGO_ICON, 26))
        tcol = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, valign=Gtk.Align.CENTER)
        tcol.append(lbl("Atlas Audio", ["brand"]))
        tcol.append(lbl(tr("CENTRO DE CONTROL DE AUDIO"), ["brand-sub"]))
        tbox.append(tcol)
        hb.set_title_widget(tbox)
        dev = Gtk.Box(spacing=6, css_classes=["title-chip"], valign=Gtk.Align.CENTER)
        dev.append(icon("audio-speakers-symbolic", 14))
        self.dev_lbl = lbl("", ellipsize=Pango.EllipsizeMode.END, max_width_chars=44)
        dev.append(self.dev_lbl)
        self.dev_chip = dev
        hb.pack_start(dev)
        self.health_pill = hb_chip(LEVEL_ICON["unknown"], tr("Comprobando…"), "unknown")
        hb.pack_end(self.health_pill)
        self.prof_pill = hb_chip("atlas-profiles-symbolic", "", "profile")
        self.prof_pill.set_tooltip_text(tr("Perfil activo"))
        hb.pack_end(self.prof_pill)
        self.mode_sw = ModeSwitch(self.set_mode)
        hb.pack_end(self.mode_sw)
        self.out_sw = OutputSwitch(self.set_output)
        self.out_sw.set_visible(False)   # hasta saber si la tarjeta tiene salida de auriculares
        hb.pack_end(self.out_sw)
        self.output = {}
        view.add_top_bar(hb)
        self.banner = Adw.Banner(button_label=tr("Recuperar ahora"))
        self.banner.connect("button-clicked", lambda *_: self.go("recover", run=True))
        view.add_top_bar(self.banner)

        body = Gtk.Box()
        side = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, css_classes=["sidebar"])
        side.set_size_request(210, -1)
        self.side = Gtk.ListBox(css_classes=["navigation-sidebar"], vexpand=True)
        self.side.set_header_func(self._side_header)
        side.append(self.side)
        self.stack = Gtk.Stack(transition_type=Gtk.StackTransitionType.CROSSFADE, hexpand=True)
        self.pages = {
            "home": HomePage(self), "profiles": ProfilesPage(self), "effects": EffectsPage(self),
            "eq": EqPage(self), "speakers": SpeakersPage(self), "mixer": MixerPage(self),
            "options": OptionsPage(self), "recover": RecoverPage(self), "hardware": HardwarePage(self),
            "diag": DiagPage(self),
        }
        self.rows = {}
        for key, text, ic in self.PAGES:
            self.stack.add_named(self.pages[key], key)
            row = Gtk.ListBoxRow()
            rb = Gtk.Box(spacing=10)
            rb.append(icon(ic, 16))
            rb.append(lbl(text, hexpand=True))
            row.set_child(rb)
            row.key = key
            self.rows[key] = row
            self.side.append(row)
        self.side.connect("row-selected", self._selected)
        body.append(side)
        body.append(self.stack)
        view.set_content(body)
        self.statusbar = lbl("", ["statusbar", "mono"])
        view.add_bottom_bar(self.statusbar)
        self.toasts.set_child(view)
        self.set_content(self.toasts)

        self.side.select_row(self.rows.get(self.get_application().start_page, self.rows["home"]))
        self.load_profiles()
        self.refresh_auto()
        self.refresh_watch()
        self.refresh_output()
        self.refresh()
        # nombre real de las tarjetas: se pide una vez (la identidad del hardware no cambia con la sesión)
        be.run_async(be.devices, lambda r, e: (set_card_names(r), self.refresh()) if r else None)
        self._timer = GLib.timeout_add(REFRESH_MS, self._tick)
        self.connect("close-request", self._close)
        self.connect("notify::is-active", lambda w, _p: w.refresh() if w.is_active() else None)

    def _side_header(self, row, before):
        g = self.GROUPS.get(row.key)
        row.set_header(lbl(g, ["side-title"]) if g else None)

    def _selected(self, lb, row):
        if not row:
            return
        self.stack.set_visible_child_name(row.key)
        if row.key in ("effects", "eq", "speakers"):
            self.load_dsp()
            if row.key == "speakers":
                self.refresh_output()
                self.pages["speakers"].load_tune()
                self.pages["speakers"].load_levels()
            elif row.key == "eq":
                self.pages["eq"].load_tune()
        elif row.key == "hardware":
            self.pages["hardware"].load()
        elif row.key == "diag":
            self.pages["diag"].load()
        elif row.key == "recover":
            self.pages["recover"].load_history()
            self.pages["recover"].update_settings(self.watch)
        elif row.key == "mixer":
            self.pages["mixer"].update(self.status)
        elif row.key == "profiles":
            self.refresh_auto()
        elif row.key == "options":
            self.pages["options"].load()

    def go(self, key, run=False):
        self.side.select_row(self.rows[key])
        if run and key == "recover":
            self.pages["recover"].run(["recover"])

    # --- datos ---
    def profile_name(self, pid):
        p = next((x for x in self.profiles if x["id"] == pid), None)
        return p["name"] if p else (pid or "—")

    def load_profiles(self):
        def done(r, err):
            if err:
                self.toast(tr("No pude leer los perfiles: {0}").format(err))
                return
            self.profiles = r
            self.pages["home"].set_profiles(r)
            self.pages["profiles"].set_profiles(r, self.status.get("profile"))
        be.run_async(be.profiles, done)

    def refresh(self, probe=False):
        if self._busy:
            return
        self._busy = True

        def done(r, err):
            self._busy = False
            if err:
                set_hb_chip(self.health_pill, LEVEL_ICON["fail"], tr("Sin CLI"), "fail")
                self.statusbar.set_label(str(err))
                return
            prev = self.status.get("profile")
            self.status = r
            h = r.get("health", {})
            overall = h.get("overall", "unknown")
            health_text = {"ok": tr("Audio correcto"), "warn": tr("Con avisos"), "fail": tr("Sin audio"),
                           "unknown": tr("Sin verificar")}
            set_hb_chip(self.health_pill, LEVEL_ICON.get(overall, LEVEL_ICON["unknown"]),
                        health_text.get(overall, overall), overall if overall in LEVELS else "unknown")
            self.health_pill.set_tooltip_text(h.get("levels", {}).get("hardware", {}).get("detail") or None)
            set_hb_chip(self.prof_pill, text=self.profile_name(r.get("profile")))
            cur = next((p for p in self.profiles if p["id"] == r.get("profile")), None)
            set_hb_chip(self.prof_pill, (cur or {}).get("icon") or "atlas-profiles-symbolic")
            sink = next((s for s in h.get("audio", {}).get("sinks", []) if s.get("default")), None)
            self.default_sink = sink["name"] if sink else None
            self.dev_lbl.set_label(dev_name(sink["description"]) if sink else "")
            self.dev_chip.set_visible(sink is not None)
            # el nombre técnico completo sigue a mano, al pasar el ratón
            self.dev_chip.set_tooltip_text(sink["description"] if sink else None)
            detail = h.get("levels", {}).get("hardware", {}).get("detail", "")[:120]
            # el aviso interpreta etiquetas: sin escapar, un «&» lo dejaría en blanco
            self.banner.set_title(GLib.markup_escape_text(tr("El audio no llega al hardware: ") + detail))
            self.banner.set_revealed(overall == "fail")
            self.pages["home"].update(r)
            if self.stack.get_visible_child_name() == "mixer":
                self.pages["mixer"].update(r)
            if prev != r.get("profile") and self.profiles:
                self.pages["profiles"].set_profiles(self.profiles, r.get("profile"))
            c = r.get("clock", {})
            self.statusbar.set_label(
                tr("Atlas {0} · CLI {1} · {2} Hz / quantum {3} · {4} stream(s)").format(
                    __version__, be.display_path(be.CLI), c.get('rate', '?'),
                    c.get('force_quantum') or c.get('quantum', '?'), h.get('audio', {}).get('playback_streams', 0)))
        be.run_async(be.status, done, probe)

    def refresh_auto(self):
        def done(r, err):
            if not err:
                self.auto = r
                self.pages["profiles"].set_auto(r)
            self.update_mode()
        be.run_async(be.auto_status, done)

    def update_mode(self):
        m = be.auto_mode()
        self.mode_sw.set_mode(m["mode"], self.profile_name(m["current"]))

    def set_mode(self, mode):
        def done(r, err):
            self.toast(tr("Modo automático: Atlas elige el perfil según lo que suena") if mode == "auto"
                       else tr("Modo manual: los perfiles solo cambian cuando los eliges"))
            self.refresh_auto()
        be.run_async(be.auto_set, done, mode == "auto")

    def refresh_output(self):
        def done(r, err):
            # durante un cambio la CLI aún da la salida anterior: el selector saltaría atrás
            if not err and not self._out_busy:
                self.output = r
                self.pages["speakers"].update_output(r)
                self.out_sw.set_output(r.get("mode"))
                self.out_sw.set_visible(bool(r.get("supported")))
        be.run_async(be.output_status, done)

    def set_output(self, mode):
        """Cambia entre altavoces y auriculares desde cualquier página."""
        if self._out_busy:
            return
        self._out_busy = True
        switches = (self.out_sw, self.pages["speakers"].out_sw)
        for sw in switches:
            sw.set_output(mode)
            sw.set_sensitive(False)
        self.toast(tr("Cambiando a ") + ("auriculares…" if mode == "headphones" else "altavoces…"))

        def done(r, err):
            self._out_busy = False
            for sw in switches:
                sw.set_sensitive(True)
            rc, out = r if r else (1, str(err))
            last = out.strip().splitlines()[-1] if out.strip() else tr("sin respuesta de la CLI")
            self.toast(last if rc == 0 else tr("No pude cambiar la salida: {0}").format(last))
            self.refresh_output()   # si falló, el selector vuelve a la salida real
            self.load_dsp()
            self.refresh()
        be.run_async(be.output_set, done, mode)

    def refresh_watch(self):
        def done(r, err):
            if not err:
                self.watch = r
                self.pages["recover"].update_settings(r)
        be.run_async(be.watch_state, done)

    def load_dsp(self):
        def done(r, err):
            if err:
                self.toast(tr("DSP no disponible: {0}").format(err))
                return
            state, presets = r
            self.dsp = state
            self.pages["effects"].update(state, presets)
            self.pages["eq"].update(state)
            self.pages["speakers"].update(state)
        be.run_async(lambda: (be.dsp_state(), be.dsp_presets()), done)

    def _tick(self):
        # sin foco (otro escritorio, minimizada): no consultar; se refresca al volver
        if not self.is_active():
            return True
        self.update_mode()   # lectura de archivo, sin lanzar la CLI
        # la salida también cambia desde la bandeja o al enchufar los auriculares
        if self.output and be.output_mode() != self.output.get("mode"):
            self.refresh_output()
        self.refresh()
        if self.stack.get_visible_child_name() == "profiles":
            self.refresh_auto()
        return True

    # --- acciones ---
    def apply_profile(self, pid):
        self.toast(tr("Aplicando «{0}»…").format(self.profile_name(pid)))

        def done(r, err):
            rc, out = r if r else (1, str(err))
            paused = rc == 0 and be.auto_mode()["mode"] == "auto-paused"
            self.toast(tr("Perfil «{0}» aplicado").format(self.profile_name(pid))
                       + (tr(" · el automático vuelve cuando cambie lo que suena") if paused else "")
                       if rc == 0 else f"Error: {out[-200:]}")
            self.refresh()
            self.refresh_auto()
            if self.stack.get_visible_child_name() in ("effects", "eq", "speakers"):
                self.load_dsp()
        be.run_async(be.apply_profile, done, pid)

    def test_tone(self):
        self.toast(tr("Tono de prueba…"))
        be.run_async(be.test_tone, lambda r, e: None, self.default_sink)

    def copy(self, text):
        self.get_clipboard().set(text)
        self.toast(tr("Copiado"))

    def toast(self, text):
        self.toasts.add_toast(Adw.Toast(title=GLib.markup_escape_text(str(text)), timeout=4))

    def _close(self, *_):
        GLib.source_remove(self._timer)
        return False


class App(Adw.Application):
    def __init__(self, start_page="home"):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.DEFAULT_FLAGS)
        self.start_page = start_page

    def do_startup(self):
        Adw.Application.do_startup(self)
        Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        prov = Gtk.CssProvider()
        prov.load_from_string(CSS + (CSS_ACCENT_VARS if Gtk.get_minor_version() >= 16 else CSS_ACCENT_OLD))
        disp = Gdk.Display.get_default()
        Gtk.StyleContext.add_provider_for_display(disp, prov, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        # iconos simbólicos coherentes aunque el tema del sistema sea a color (Breeze, Papirus...)
        Gtk.Settings.get_default().set_property("gtk-icon-theme-name", "Adwaita")
        theme = Gtk.IconTheme.get_for_display(disp)
        base = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        for d in (os.path.join(base, "data"), os.path.join(base, "data", "icons"), os.path.join(base, "icons")):
            if os.path.isdir(d):
                theme.add_search_path(d)

    def do_activate(self):
        win = self.props.active_window or MainWindow(self)
        win.present()


def main(argv=None) -> int:
    argv = list(argv or sys.argv)
    start_page = "home"
    if "--page" in argv:
        i = argv.index("--page")
        if i + 1 < len(argv):
            start_page = argv[i + 1]
            del argv[i:i + 2]
    if not os.environ.get("WAYLAND_DISPLAY"):
        print(tr("Atlas Audio requiere una sesión Wayland (WAYLAND_DISPLAY no está definido)."), file=sys.stderr)
        return 1
    return App(start_page).run(argv)
