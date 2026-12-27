"""Página Perfiles."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    CATEGORIES,
    NARROW,
    badge,
    clear,
    icon,
    lbl,
    page_box,
    page_header,
    panel,
    pill,
    scrolled,
    stack_at,
)
from .i18n import tr  # noqa: E402
from .page_mixer import app_gicon, app_icon_widget  # noqa: E402
from .switches import ModeSwitch  # noqa: E402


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
        self.mode_sw.set_halign(Gtk.Align.START)
        top.append(self.mode_sw)
        self.responsive = [stack_at(top, NARROW)]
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
            fb = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, max_children_per_line=4, min_children_per_line=1,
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
