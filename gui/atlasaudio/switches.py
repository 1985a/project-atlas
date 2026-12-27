"""Interruptores de la barra de título: modo y salida."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk  # noqa: E402

from .common import icon, lbl  # noqa: E402
from .i18n import tr  # noqa: E402


class ModeSwitch(Gtk.Box):
    """Selector Automático | Manual; refleja el modo que está funcionando."""

    def __init__(self, on_change):
        super().__init__(css_classes=["linked", "mode-switch"], valign=Gtk.Align.CENTER)
        self._upd = False
        self._cb = on_change
        self._compact = False
        self._auto_text = tr("Automático")
        self.auto_content = Adw.ButtonContent(icon_name="atlas-effects-symbolic", label=self._auto_text)
        self.man_content = Adw.ButtonContent(icon_name="atlas-mixer-symbolic", label=tr("Manual"))
        self.auto_btn = Gtk.ToggleButton(child=self.auto_content)
        self.man_btn = Gtk.ToggleButton(child=self.man_content, group=self.auto_btn)
        self.auto_btn.set_tooltip_text(tr("Atlas elige el perfil según la aplicación o el juego que suena"))
        self.man_btn.set_tooltip_text(tr("Los perfiles solo cambian cuando los eliges tú"))
        for b, m in ((self.auto_btn, "auto"), (self.man_btn, "manual")):
            b.connect("toggled", lambda btn, m=m: None if self._upd or not btn.get_active() else self._cb(m))
            self.append(b)

    def set_compact(self, compact):
        """Solo los iconos (el texto queda en el aviso al pasar el ratón y para lectores de pantalla)."""
        self._compact = compact
        self._show_text()

    def _show_text(self):
        for btn, content, text in ((self.auto_btn, self.auto_content, self._auto_text),
                                   (self.man_btn, self.man_content, tr("Manual"))):
            content.set_label("" if self._compact else text)
            btn.update_property([Gtk.AccessibleProperty.LABEL], [text])

    def set_mode(self, mode, current_name=""):
        self._upd = True
        self.auto_btn.set_active(mode != "manual")
        self.man_btn.set_active(mode == "manual")
        self._upd = False
        if mode == "auto-paused":
            self._auto_text = tr("Automático · en pausa")
            self.auto_btn.set_tooltip_text(tr("Elegiste «{0}» a mano: Atlas vuelve a elegir solo cuando cambie lo "
                                              "que suena. Pulsa para volver ya.").format(current_name))
        else:
            self._auto_text = tr("Automático")
            self.auto_btn.set_tooltip_text(tr("Atlas elige el perfil según la aplicación o el juego que suena"))
        self._show_text()


class OutputSwitch(Gtk.Box):
    """Selector Altavoces | Auriculares; refleja la salida que está en uso."""

    def __init__(self, on_change):
        super().__init__(css_classes=["linked", "mode-switch"], valign=Gtk.Align.CENTER)
        self._upd = False
        self._cb = on_change
        self.btns = {}
        self.texts = []
        for mode, text, ic, tip in (
                ("speakers", tr("Altavoces"), "audio-speakers-symbolic", tr("Escuchar por los altavoces")),
                ("headphones", tr("Auriculares"), "audio-headphones-symbolic", tr("Escuchar por los auriculares"))):
            b = Gtk.ToggleButton(group=self.btns.get("speakers"), tooltip_text=tip)
            b.update_property([Gtk.AccessibleProperty.LABEL], [text])
            c = Gtk.Box(spacing=6)
            c.append(icon(ic, 16))
            self.texts.append(lbl(text))
            c.append(self.texts[-1])
            b.set_child(c)
            b.connect("toggled", self._toggled, mode)
            self.btns[mode] = b
            self.append(b)

    def set_compact(self, compact):
        """Solo los iconos, para ventanas que no son anchas."""
        for t in self.texts:
            t.set_visible(not compact)

    def _toggled(self, b, mode):
        if not self._upd and b.get_active():
            self._cb(mode)

    def set_output(self, mode):
        self._upd = True
        self.btns["headphones" if mode == "headphones" else "speakers"].set_active(True)
        self._upd = False
