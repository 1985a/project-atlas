"""Página Hardware."""

from __future__ import annotations

from typing import ClassVar

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gio, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    clear,
    lbl,
    page_box,
    page_header,
    panel,
    pill,
    scrolled,
    set_card_names,
    short_dev,
    wrap_row,
)
from .i18n import tr  # noqa: E402
from .page_mixer import app_icon_widget  # noqa: E402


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
            col.append(lbl(f"{hw['stable_key']}  ·  {hw['codec'] or hw['longname']}", ["mono", "small", "dim"],
                           ellipsize=Pango.EllipsizeMode.END, tooltip_text=hw["stable_key"]))
            top.append(col)
            txt, kind = self.MATCH.get(d["match"], (d["match"], ""))
            top.append(pill(f"{d['db_id']} · {txt}" if d["db_id"] else txt, kind))
            p.append(top)
            info = wrap_row()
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
