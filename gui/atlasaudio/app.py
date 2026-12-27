"""Atlas Audio · interfaz GTK4 + libadwaita (Wayland).

Centro de control de audio al estilo de los paneles de las tarjetas de
sonido (efectos, ecualizador, altavoces, mezclador, perfiles) más todo lo de
Project Atlas: salud por niveles, recuperación escalonada, protección al
suspender, Hardware DB y diagnóstico.
"""

from __future__ import annotations

import os
import sys
from typing import ClassVar

os.environ.setdefault("GDK_BACKEND", "wayland")

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
# gi.require_version() debe ir antes de importar gi.repository (por eso E402)
from gi.repository import Adw, GLib, Gdk, Gio, Gtk, Pango  # noqa: E402

from . import APP_ID, __version__  # noqa: E402
from . import backend as be  # noqa: E402
from .common import (  # noqa: E402
    LEVELS,
    LEVEL_ICON,
    MEDIUM,
    NARROW,
    WIDE,
    dev_name,
    hb_chip,
    icon,
    lbl,
    set_card_names,
    set_hb_chip,
)
from .i18n import tr  # noqa: E402
from .page_diag import DiagPage  # noqa: E402
from .page_effects import EffectsPage  # noqa: E402
from .page_eq import EqPage  # noqa: E402
from .page_hardware import HardwarePage  # noqa: E402
from .page_home import HomePage  # noqa: E402
from .page_mixer import MixerPage  # noqa: E402
from .page_options import OptionsPage  # noqa: E402
from .page_profiles import ProfilesPage  # noqa: E402
from .page_recover import RecoverPage  # noqa: E402
from .page_speakers import SpeakersPage  # noqa: E402
from .style import CSS, CSS_ACCENT_OLD, CSS_ACCENT_VARS  # noqa: E402
from .switches import ModeSwitch, OutputSwitch  # noqa: E402

LOGO_ICON = "org.atlas.AudioControl"   # gui/data/org.atlas.AudioControl.svg

REFRESH_MS = 4000

DEFAULT_SIZE = (1280, 880)
MIN_SIZE = (640, 400)
# anchos (en píxeles lógicos: 1080p al 150 % son 1280x720) por debajo de los que la ventana se recoloca
MEDIUM_BELOW, NARROW_BELOW = 1240, 940


def initial_size() -> tuple[int, int]:
    """El tamaño de siempre, o el 92 % de la pantalla más pequeña si no cabe."""
    w, h = DEFAULT_SIZE
    for m in Gdk.Display.get_default().get_monitors():
        g = m.get_geometry()   # ya descuenta la escala de la pantalla
        if g.width > 0 and g.height > 0:
            w, h = min(w, int(g.width * 0.92)), min(h, int(g.height * 0.92))
    return max(w, MIN_SIZE[0]), max(h, MIN_SIZE[1])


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
        width, height = initial_size()
        super().__init__(application=app, title="Atlas Audio", default_width=width, default_height=height,
                         width_request=MIN_SIZE[0], height_request=MIN_SIZE[1])
        self.add_css_class("atlas")
        self.status = {}
        self.auto = {}
        self.watch = {}
        self.profiles = []
        self.dsp = None
        self.default_sink = None
        self._busy = False
        self._out_busy = False
        self.level = WIDE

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
        self.brand = tcol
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
        self.deps_banner = Adw.Banner(button_label=tr("Instalar"))
        self.deps_banner.connect("button-clicked", lambda *_: self.install_deps())
        view.add_top_bar(self.deps_banner)

        body = Gtk.Box()
        side = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, css_classes=["sidebar"])
        self.side = Gtk.ListBox(css_classes=["navigation-sidebar"], vexpand=True)
        self.side.set_header_func(self._side_header)
        # en pantallas bajas la lista se desplaza en vez de obligar a la ventana a ser más alta
        self.side_scroll = Gtk.ScrolledWindow(hscrollbar_policy=Gtk.PolicyType.NEVER, vexpand=True, child=self.side)
        side.append(self.side_scroll)
        # sin hhomogeneous: la página más ancha no debe marcar el mínimo de todas
        self.stack = Gtk.Stack(transition_type=Gtk.StackTransitionType.CROSSFADE, hexpand=True,
                               hhomogeneous=False, vhomogeneous=False)
        self.pages = {
            "home": HomePage(self), "profiles": ProfilesPage(self), "effects": EffectsPage(self),
            "eq": EqPage(self), "speakers": SpeakersPage(self), "mixer": MixerPage(self),
            "options": OptionsPage(self), "recover": RecoverPage(self), "hardware": HardwarePage(self),
            "diag": DiagPage(self),
        }
        self.rows = {}
        self.side_texts = []
        for key, text, ic in self.PAGES:
            self.stack.add_named(self.pages[key], key)
            row = Gtk.ListBoxRow()
            rb = Gtk.Box(spacing=10)
            rb.append(icon(ic, 16))
            self.side_texts.append(lbl(text, hexpand=True))
            rb.append(self.side_texts[-1])
            row.set_child(rb)
            row.text = text
            row.key = key
            self.rows[key] = row
            self.side.append(row)
        self.side.connect("row-selected", self._selected)
        body.append(side)
        body.append(self.stack)
        view.set_content(body)
        self.statusbar = lbl("", ["statusbar", "mono"], ellipsize=Pango.EllipsizeMode.END)
        view.add_bottom_bar(self.statusbar)
        self.toasts.set_child(view)
        self.set_content(self.toasts)
        self._setup_breakpoints()

        self.side.select_row(self.rows.get(self.get_application().start_page, self.rows["home"]))
        self.load_profiles()
        self.refresh_auto()
        self.refresh_watch()
        self.refresh_output()
        self.refresh_deps()
        self.refresh()
        # nombre real de las tarjetas: se pide una vez (la identidad del hardware no cambia con la sesión)
        be.run_async(be.devices, lambda r, e: (set_card_names(r), self.refresh()) if r else None)
        self._timer = GLib.timeout_add(REFRESH_MS, self._tick)
        self.connect("close-request", self._close)
        self.connect("notify::is-active", lambda w, _p: w.refresh() if w.is_active() else None)

    # --- ancho de la ventana ---
    def _setup_breakpoints(self):
        self._levels = {}
        for level, below in ((MEDIUM, MEDIUM_BELOW), (NARROW, NARROW_BELOW)):   # manda el último que se cumple
            bp = Adw.Breakpoint.new(Adw.BreakpointCondition.parse(f"max-width: {below - 1}sp"))
            self.add_breakpoint(bp)
            self._levels[bp] = level
        self.set_level(WIDE)
        self.connect("notify::current-breakpoint",
                     lambda *_: self.set_level(self._levels.get(self.get_current_breakpoint(), WIDE)))

    def set_level(self, level):
        """Recoloca la ventana para su ancho: WIDE, MEDIUM (cabecera con iconos) o NARROW (también el menú)."""
        self.level = level
        for sw in (self.mode_sw, self.out_sw):
            sw.set_compact(level >= MEDIUM)
        self.dev_chip.set_visible(level == WIDE and self.default_sink is not None)
        self.brand.set_visible(level < NARROW)
        for chip in (self.health_pill, self.prof_pill):
            chip.txt.set_visible(level < NARROW)
        self.side_scroll.set_size_request(210 if level < NARROW else -1, -1)
        for text in self.side_texts:
            text.set_visible(level < NARROW)
        for row in self.rows.values():
            row.set_tooltip_text(row.text if level == NARROW else None)
        self.side.invalidate_headers()
        for page in self.pages.values():
            for apply in getattr(page, "responsive", ()):
                apply(level)

    def _side_header(self, row, before):
        g = self.GROUPS.get(row.key)
        row.set_header(lbl(g, ["side-title"]) if g and self.level < NARROW else None)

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
            self.health_pill.set_tooltip_text(h.get("levels", {}).get("hardware", {}).get("detail")
                                              or health_text.get(overall, overall))
            set_hb_chip(self.prof_pill, text=self.profile_name(r.get("profile")))
            self.prof_pill.set_tooltip_text(tr("Perfil activo") + ": " + self.profile_name(r.get("profile")))
            cur = next((p for p in self.profiles if p["id"] == r.get("profile")), None)
            set_hb_chip(self.prof_pill, (cur or {}).get("icon") or "atlas-profiles-symbolic")
            sink = next((s for s in h.get("audio", {}).get("sinks", []) if s.get("default")), None)
            self.default_sink = sink["name"] if sink else None
            self.dev_lbl.set_label(dev_name(sink["description"], sink["name"]) if sink else "")
            self.dev_chip.set_visible(sink is not None and self.level == WIDE)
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

    def refresh_deps(self):
        def done(missing, err):
            if err:
                return
            self.deps_banner.set_title(tr("Falta instalar: {0}").format(", ".join(missing)))
            self.deps_banner.set_revealed(bool(missing))
        be.run_async(be.deps_missing, done)

    def install_deps(self):
        def done(r, err):
            rc, out = r if r else (1, str(err))
            self.toast(tr("Sigue en la terminal que se abrió") if rc == 0 else out.strip())
        be.run_async(be.deps_install, done)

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
        if self.deps_banner.get_revealed():
            self.refresh_deps()   # hasta que termine la instalación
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
