"""Página Ecualizador."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    Debounce,
    clear,
    ctl_enum,
    ctl_int,
    ctl_on,
    dsp_map,
    icon,
    lbl,
    page_box,
    page_header,
    panel,
    scrolled,
)
from .i18n import tr  # noqa: E402
from .widgets import EqCurve  # noqa: E402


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
