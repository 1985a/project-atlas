"""Página Efectos (DSP de la tarjeta)."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gtk  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    Debounce,
    badge,
    clear,
    ctl_enum,
    ctl_int,
    ctl_on,
    dsp_map,
    lbl,
    page_box,
    page_header,
    panel,
    scrolled,
    xover_hz,
)
from .i18n import tr  # noqa: E402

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
        # se reconstruye siempre: un perfil cambia también modo y crossover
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
