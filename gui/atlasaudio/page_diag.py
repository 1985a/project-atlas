"""Página Diagnóstico."""

from __future__ import annotations

from typing import ClassVar

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    LEVEL_ICON,
    NARROW,
    clear,
    icon,
    lbl,
    page_box,
    page_header,
    panel,
    pill,
    scrolled,
    stack_at,
    with_card_names,
)
from .i18n import tr  # noqa: E402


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
        self.summary.set_halign(Gtk.Align.START)
        hdr.append(self.summary)
        again = Gtk.Button(valign=Gtk.Align.CENTER, halign=Gtk.Align.START)
        again.set_child(Adw.ButtonContent(icon_name="view-refresh-symbolic", label=tr("Ejecutar de nuevo")))
        again.connect("clicked", lambda *_: self.load())
        hdr.append(again)
        box.append(hdr)
        self.responsive = [stack_at(hdr, NARROW)]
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
                col.append(lbl(c["title"], wrap=True, wrap_mode=Pango.WrapMode.WORD_CHAR))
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
