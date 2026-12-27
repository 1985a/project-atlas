"""Página Altavoces."""

from __future__ import annotations

import contextlib

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gtk  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    MEDIUM,
    NARROW,
    Debounce,
    ctl_enum,
    ctl_int,
    ctl_on,
    dsp_map,
    lbl,
    page_box,
    page_header,
    panel,
    scrolled,
    stack_at,
    wrap_row,
    xover_hz,
)
from .i18n import tr  # noqa: E402
from .page_options import last_line  # noqa: E402
from .switches import OutputSwitch  # noqa: E402
from .widgets import SpeakerMap  # noqa: E402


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
        self.out_sw.set_halign(Gtk.Align.START)
        orow.append(self.out_sw)
        jcol = Gtk.Box(spacing=6, valign=Gtk.Align.CENTER)
        jcol.append(lbl(tr("Cambiar al enchufar"), ["dim", "small"]))
        self.sw_jack = Gtk.Switch(valign=Gtk.Align.CENTER)
        self.sw_jack.connect("notify::active", lambda s, _p: None if self._upd else
                             be.conf_set("output.follow_jack", "yes" if s.get_active() else "no"))
        jcol.append(self.sw_jack)
        self.ask_lbl = lbl(tr("Preguntar"), ["dim", "small"], visible=False)
        jcol.append(self.ask_lbl)
        self.sw_ask = Gtk.Switch(valign=Gtk.Align.CENTER, visible=False,
                                 tooltip_text=tr("Al enchufar los auriculares, preguntar por dónde suena"))
        self.sw_ask.connect("notify::active", lambda s, _p: None if self._upd else
                            be.conf_set("output.ask", "yes" if s.get_active() else "no"))
        jcol.append(self.sw_ask)
        orow.append(jcol)
        outp.append(orow)
        box.append(outp)

        row = Gtk.Box(spacing=12, homogeneous=True)
        self.responsive = [stack_at(orow, NARROW), stack_at(row, NARROW)]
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
        vrow = wrap_row()
        sv = Gtk.Button(label=tr("Guardar como base"), css_classes=["suggested-action"])
        sv.set_tooltip_text(tr("Guarda los volúmenes y la configuración de altavoces actuales como tu base"))
        sv.connect("clicked", lambda *_: be.run_async(be.base_save, lambda r, e: self.win.toast(
            tr("Base guardada: se mantendrá con todos los perfiles") if r and r[0] == 0 else f"Error: {r or e}")))
        vrow.append(sv)
        rv = Gtk.Button(label=tr("Volver a mi base"))
        rv.connect("clicked", lambda *_: be.run_async(be.base_apply, lambda *_: (
            self.win.toast(tr("Base de volumen y altavoces restaurada")), self.win.load_dsp())))
        vrow.append(rv)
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
        ports = o.get("method") == "ports"   # tarjeta integrada: altavoces y jack de la misma salida
        for w in (self.ask_lbl, self.sw_ask):
            w.set_visible(ports)
        self.sw_ask.set_active(bool(o.get("ask")))
        self.out_lbl.set_label(
            tr("Elige entre los altavoces y los auriculares de esta tarjeta.") if ports else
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
        tests = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, min_children_per_line=2, max_children_per_line=6,
                            column_spacing=6, row_spacing=6, homogeneous=True)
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
        self.responsive.append(stack_at(row, MEDIUM))

        # graves que retumban
        bass = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        bass.append(lbl(tr("Graves que retumban"), ["heading"]))
        bass.append(lbl(tr("Pausa la música y toca cada nota al volumen de siempre. Si alguna suena mucho más fuerte "
                        "o retumba en la habitación, márcala: Atlas le baja el volumen solo a esa nota."),
                        ["dim", "small"], wrap=True))
        tones = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, min_children_per_line=3, max_children_per_line=7,
                            column_spacing=6, row_spacing=6, homogeneous=True)
        self.room_checks = {}
        for hz in be.ROOM_TONES:
            col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4)
            play = Gtk.Button(css_classes=["flat"], tooltip_text=tr("Tocar {0} Hz").format(hz))
            play.set_child(Adw.ButtonContent(icon_name="media-playback-start-symbolic", label=f"{hz} Hz"))
            play.connect("clicked", lambda _b, f=hz: be.room_tone(self.win.default_sink, f))
            col.append(play)
            chk = Gtk.CheckButton(label=tr("retumba"), halign=Gtk.Align.CENTER)
            col.append(chk)
            self.room_checks[hz] = chk
            tones.append(col)
        bass.append(tones)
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
