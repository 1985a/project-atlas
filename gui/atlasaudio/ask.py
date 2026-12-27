"""Pregunta al enchufar unos auriculares: ¿suena por ellos o sigue por los altavoces?

La abre el servicio (`atlas-audio --ask-output`), que lee la respuesta en el código de salida. No usa
una notificación con botones porque dunst y otros no los muestran. Es de tamaño fijo para que los
gestores en mosaico, como sway, la dejen flotando.
"""

from __future__ import annotations

import signal

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
# gi.require_version() debe ir antes de importar gi.repository (por eso E402)
from gi.repository import Adw, GLib, Gdk, Gio, Gtk  # noqa: E402

from . import APP_ID  # noqa: E402
from . import backend as be  # noqa: E402
from .common import icon, lbl  # noqa: E402
from .i18n import tr  # noqa: E402
from .style import CSS, CSS_ACCENT_OLD, CSS_ACCENT_VARS  # noqa: E402

# los mismos valores que espera src/atlas_output.c
HEADPHONES, FAILED, SPEAKERS = 0, 1, 10
WAIT_S = 20


class AskWindow(Adw.ApplicationWindow):
    """Dos botones y una cuenta atrás; sin respuesta, auriculares."""

    def __init__(self, app, on_answer):
        super().__init__(application=app, title=tr("Auriculares conectados"), resizable=False,
                         css_classes=["atlas"])
        self._on_answer, self._left = on_answer, WAIT_S
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14, margin_top=20, margin_bottom=18,
                      margin_start=22, margin_end=22)
        box.append(lbl(tr("Auriculares conectados"), ["page-title"], xalign=0.5))
        box.append(lbl(tr("¿Por dónde quieres escuchar?"), ["dim"], xalign=0.5))
        row = Gtk.Box(spacing=12, homogeneous=True)
        first = self._choice(tr("Usar los auriculares"), "audio-headphones-symbolic", HEADPHONES)
        first.add_css_class("suggested-action")
        row.append(first)
        row.append(self._choice(tr("Seguir por los altavoces"), "audio-speakers-symbolic", SPEAKERS))
        box.append(row)
        self.never = Gtk.CheckButton(label=tr("No volver a preguntar: usar siempre los auriculares"),
                                     halign=Gtk.Align.CENTER)
        self.never.connect("toggled", lambda c: be.conf_set("output.ask", "no" if c.get_active() else "yes"))
        box.append(self.never)
        self.wait = lbl("", ["dim", "small"], xalign=0.5)
        box.append(self.wait)
        self.set_content(box)
        self.set_default_widget(first)
        self.connect("close-request", lambda *_: self._on_answer(HEADPHONES))
        first.grab_focus()
        keys = Gtk.EventControllerKey()
        keys.connect("key-pressed", self._key)
        self.add_controller(keys)
        self._show_left()
        GLib.timeout_add_seconds(1, self._second)

    def _choice(self, text, icon_name, code):
        button = Gtk.Button()
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin_top=12, margin_bottom=12,
                      margin_start=10, margin_end=10)
        col.append(icon(icon_name, 32))
        col.append(lbl(text, xalign=0.5))
        button.set_child(col)
        button.connect("clicked", lambda *_: self._on_answer(code))
        return button

    def _key(self, _controller, key, _code, _state):
        if key == Gdk.KEY_Escape:
            self._on_answer(HEADPHONES)
            return True
        return False

    def _show_left(self):
        self.wait.set_label(tr("Si no eliges, sonará por los auriculares ({0} s)").format(self._left))

    def _second(self):
        self._left -= 1
        self._show_left()
        if self._left <= 0:
            self._on_answer(HEADPHONES)
            return False
        return True


def _load_style():
    provider = Gtk.CssProvider()
    provider.load_from_string(CSS + (CSS_ACCENT_VARS if Adw.get_minor_version() >= 6 else CSS_ACCENT_OLD))
    Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), provider,
                                              Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)


def main(_argv: list[str]) -> int:
    if not Gtk.init_check() or not Gdk.Display.get_default():
        return FAILED   # sin pantalla: el servicio usa los auriculares y avisa
    app = Adw.Application(application_id=f"{APP_ID}.Ask", flags=Gio.ApplicationFlags.NON_UNIQUE)
    answer = [FAILED]   # hasta que alguien conteste o se acabe el tiempo

    def done(code):
        answer[0] = code
        app.quit()

    def show(_app):
        Adw.StyleManager.get_default().set_color_scheme(Adw.ColorScheme.FORCE_DARK)
        _load_style()
        AskWindow(app, done).present()

    app.connect("activate", show)
    # el servicio la cierra si se desenchufan antes de contestar
    GLib.unix_signal_add(GLib.PRIORITY_DEFAULT, signal.SIGTERM, app.quit)
    app.run(None)
    return answer[0]
