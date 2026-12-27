"""Página Inicio."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    Debounce,
    LEVELS,
    LEVEL_ICON,
    badge,
    clear,
    dev_name,
    icon,
    info_tile,
    lbl,
    page_box,
    panel,
    scrolled,
    set_badge,
    with_card_names,
)
from .i18n import tr  # noqa: E402
from .page_mixer import device_icon_widget  # noqa: E402
from .widgets import Meter  # noqa: E402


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
