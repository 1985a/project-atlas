"""Piezas comunes de las páginas: textos, paneles, insignias y lectura de controles."""

from __future__ import annotations

import os
import sys

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .i18n import tr  # noqa: E402

LEVEL_ICON = {"ok": "atlas-ok-symbolic", "warn": "atlas-warn-symbolic",
              "fail": "atlas-fail-symbolic", "unknown": "atlas-unknown-symbolic"}

LEVELS = ("ok", "warn", "fail", "unknown")

CATEGORIES = [("juegos", tr("Juegos")), ("multimedia", tr("Vídeo y navegación")), ("musica", tr("Música")),
              ("comunicacion", tr("Comunicación")), ("sistema", tr("Sistema"))]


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


# --- anchos de ventana ---------------------------------------------------------
# La ventana avisa a cada página de su nivel de ancho (MainWindow.set_level) y la
# página recoloca sus piezas con las funciones de `self.responsive`.
WIDE, MEDIUM, NARROW = 0, 1, 2


def stack_at(box: Gtk.Box, level: int):
    """La fila `box` pasa a columna cuando la ventana baja a ese nivel de ancho."""
    homogeneous = box.get_homogeneous()

    def apply(now):
        vertical = now >= level
        box.set_orientation(Gtk.Orientation.VERTICAL if vertical else Gtk.Orientation.HORIZONTAL)
        box.set_homogeneous(homogeneous and not vertical)
    return apply


class Tiles(Gtk.Grid):
    """Tarjetas iguales en 4 columnas, o en 2 si la ventana no es ancha."""

    def __init__(self, children, spacing=12):
        super().__init__(column_spacing=spacing, row_spacing=spacing, column_homogeneous=True)
        self.children = list(children)
        self.set_level(WIDE)

    def set_level(self, level):
        columns = 4 if level == WIDE else 2
        for c in self.children:
            if c.get_parent() is self:
                self.remove(c)
        for i, c in enumerate(self.children):
            self.attach(c, i % columns, i // columns, 1, 1)


def wrap_row(*children, spacing=8) -> Adw.WrapBox:
    """Fila de botones que sigue en otra línea cuando no cabe."""
    w = Adw.WrapBox(child_spacing=spacing, line_spacing=spacing)
    for c in children:
        w.append(c)
    return w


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
    col.append(lbl(title, ["tile-title"], ellipsize=Pango.EllipsizeMode.END))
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


# nombre real de cada tarjeta (Hardware DB o driver), por su descripción de PipeWire y por su
# dirección («pci-0000_00_1f.3»): dos tarjetas pueden llamarse igual («Built-in Audio»)
_CARD_NAMES: dict[str, str] = {}
_NODE_NAMES: dict[str, tuple[str, str]] = {}


def set_card_names(devs):
    """Guarda el nombre real de las tarjetas (audio-profile devices → display_name)."""
    _CARD_NAMES.clear()
    _NODE_NAMES.clear()
    names: dict[str, set] = {}
    for d in devs or []:
        desc, name = d.get("description") or "", d.get("display_name") or ""
        if not desc or not name:
            continue
        names.setdefault(desc, set()).add(name)
        card = d.get("pipewire_card") or ""
        if card.startswith("alsa_card."):
            _NODE_NAMES[card.removeprefix("alsa_card.")] = (desc, name)
    for desc, found in names.items():
        name = next(iter(found))
        if len(found) == 1 and name != desc:
            _CARD_NAMES[desc] = name


def dev_name(desc: str, node: str = "") -> str:
    """'CA0132 Sound Core3D [...] (...) Analog Surround 5.1' -> 'Creative Sound Blaster Z · Analog Surround 5.1'.

    `node` es el nombre del nodo de PipeWire («alsa_output.pci-0000_00_1f.3.analog-stereo»): dice de qué
    tarjeta es aunque haya dos con la misma descripción. Si no se conoce la tarjeta, vale short_dev.
    """
    address = node.partition(".")[2]
    known = [v for card, v in _NODE_NAMES.items() if address.startswith(card + ".")]
    for card, name in known or _CARD_NAMES.items():
        if name != card and desc.startswith(card):
            rest = desc[len(card):].strip()
            return f"{name} · {rest}" if rest else name
    return short_dev(desc)


def with_card_names(text: str) -> str:
    """Cambia en un texto de la CLI la descripción técnica de cada tarjeta por su nombre real."""
    for card, name in _CARD_NAMES.items():
        text = text.replace(card, name)
    return text


def last_line(r, err) -> str:
    """Última línea de una respuesta de la CLI (o el error)."""
    if err:
        return str(err)
    text = (r[1] if isinstance(r, tuple) else str(r or "")).strip()
    return text.splitlines()[-1] if text else tr("Hecho")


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
