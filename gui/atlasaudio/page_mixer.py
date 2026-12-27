"""Página Mezclador."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
from gi.repository import Gdk, Gio, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import Debounce, badge, clear, dev_name, lbl, page_box, page_header, panel, scrolled  # noqa: E402
from .i18n import tr  # noqa: E402

_APP_ICONS: dict = {}

# programas que son un dispositivo de audio (p. ej. Scream: la tarjeta de sonido de la máquina virtual)
_DEVICE_APPS = {"scream": "atlas-dev-soundcard", "audio-card": "atlas-dev-soundcard"}


def app_gicon(*candidates):
    """Icono de una aplicación (Gio.Icon) a partir de nombres posibles: icono del tema, .desktop o búsqueda.

    Se guarda en caché: el mezclador se redibuja cada pocos segundos y la búsqueda solo se hace una vez.
    """
    cands = tuple(c.strip().lower() for c in candidates if c and c.strip())
    if cands in _APP_ICONS:
        return _APP_ICONS[cands]
    found = None
    theme = Gtk.IconTheme.get_for_display(Gdk.Display.get_default())
    for c in cands:
        if c in _DEVICE_APPS:
            found = Gio.ThemedIcon.new(_DEVICE_APPS[c])
            break
        if theme.has_icon(c):
            found = Gio.ThemedIcon.new(c)
            break
        info = None
        try:
            info = Gio.DesktopAppInfo.new(c + ".desktop")
        except TypeError:
            info = None
        if not info:
            for group in Gio.DesktopAppInfo.search(c):
                for did in group:
                    cand = Gio.DesktopAppInfo.new(did)
                    if cand and (c in did.lower() or c in (cand.get_executable() or "").lower()):
                        info = cand
                        break
                if info:
                    break
        if info and info.get_icon():
            found = info.get_icon()
            break
    _APP_ICONS[cands] = found
    return found


def app_icon_widget(gicon, fallback="atlas-dev-app", size=28):
    if not gicon and not fallback.endswith("-symbolic"):
        gicon = Gio.ThemedIcon.new(fallback)
    if gicon:
        im = Gtk.Image.new_from_gicon(gicon)
        im.set_pixel_size(size)
        im.set_size_request(size + 4, size + 4)
        im.set_valign(Gtk.Align.CENTER)
        return im
    return badge(fallback, "", 16, ["small-badge"])


def device_icon_widget(name, desc, kind, size=28):
    """Icono de un dispositivo: el del programa si es virtual (EasyEffects, Zebamp…), si no, el del hardware."""
    n, d = (name or "").lower(), (desc or "").lower()
    if not n.startswith(("alsa_", "bluez_", "v4l2_")):
        token = n.replace(".", "_").replace("-", "_").split("_")[0]
        gi_ = app_gicon(token) if token else None
        if gi_:
            return app_icon_widget(gi_, size=size)
        return badge("atlas-mixer-symbolic", "violet", 16, ["small-badge"])
    return app_icon_widget(Gio.ThemedIcon.new(hardware_icon(n, d, kind)), size=size)


def hardware_icon(n, d, kind):
    """Icono a color (gui/data/icons/atlas-dev-*) según el tipo de dispositivo físico."""
    if n.startswith("bluez_") or "headphone" in n or "headset" in d:
        return "atlas-dev-headphones"
    if "hdmi" in n or "displayport" in d or "hdmi" in d:
        return "atlas-dev-display"
    if "webcam" in d or "camera" in d:
        return "atlas-dev-webcam"
    if kind == "source":
        return "atlas-dev-mic"
    if kind == "sink" and ("surround" in n or "speaker" in d or "analog" in n):
        return "atlas-dev-speakers"
    return "atlas-dev-soundcard"


class MixerPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        box = page_box()
        box.append(page_header(tr("Mezclador"), tr("Dispositivos y volumen por aplicación."),
                                            "atlas-mixer-symbolic"))
        self.apps = panel(tr("Aplicaciones"), icon_name="application-x-executable-symbolic")
        self.apps_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.apps.append(self.apps_box)
        box.append(self.apps)
        self.outs = panel(tr("Salidas"), icon_name="audio-speakers-symbolic")
        self.outs_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.outs.append(self.outs_box)
        box.append(self.outs)
        self.ins = panel(tr("Entradas"), icon_name="audio-input-microphone-symbolic")
        self.ins_box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        self.ins.append(self.ins_box)
        box.append(self.ins)
        self.append(scrolled(box))
        self._sig = None

    def _row(self, title, sub, vol, mute, on_vol, on_mute, default=None, on_default=None, lead=None):
        r = Gtk.Box(spacing=10, css_classes=["check-row"])
        if lead:
            r.append(lead)
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=False, width_request=170,
                      valign=Gtk.Align.CENTER)
        col.append(lbl(title, ellipsize=Pango.EllipsizeMode.END, max_width_chars=34))
        if sub:
            col.append(lbl(sub, ["dim", "small"], ellipsize=Pango.EllipsizeMode.END, max_width_chars=40))
        r.append(col)
        sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 150, 1)
        sc.set_hexpand(True)
        sc.set_draw_value(False)
        sc.add_css_class("accent")
        sc.add_mark(100, Gtk.PositionType.BOTTOM, None)
        sc.set_value(vol)
        val = lbl(f"{vol:.0f}%", ["mono"], width_chars=5, xalign=1)
        deb = Debounce(80, on_vol)
        sc.connect("value-changed", lambda s: (val.set_label(f"{s.get_value():.0f}%"), deb(int(s.get_value()))))
        r.append(sc)
        r.append(val)
        mb = Gtk.ToggleButton(icon_name="audio-volume-muted-symbolic", active=mute, tooltip_text=tr("Silenciar"))
        mb.connect("toggled", lambda b: be.run_async(on_mute, lambda *_: None, b.get_active()))
        r.append(mb)
        if on_default:
            db = Gtk.Button(label=tr("Por defecto") if not default else tr("✓ Por defecto"), sensitive=not default)
            db.connect("clicked", lambda *_: be.run_async(on_default, lambda *_: self.win.refresh()))
            r.append(db)
        return r

    def update(self, st):
        audio = st.get("health", {}).get("audio", {})
        sig = (tuple((s["name"], s["default"], s["mute"]) for s in audio.get("sinks", [])),
               tuple((s["name"], s["default"], s["mute"]) for s in audio.get("sources", [])))
        if sig != self._sig:
            self._sig = sig
            clear(self.outs_box)
            for s in audio.get("sinks", []):
                n = s["name"]
                self.outs_box.append(self._row(
                    dev_name(s["description"], n), n, max(0, s["volume_percent"]), s["mute"],
                    lambda v, n=n: be.set_volume("sink", n, v), lambda m, n=n: be.set_mute("sink", n, m),
                    s["default"], lambda n=n: be.set_default("sink", n),
                    device_icon_widget(n, s["description"], "sink")))
            clear(self.ins_box)
            for s in audio.get("sources", []):
                n = s["name"]
                self.ins_box.append(self._row(
                    dev_name(s["description"], n), n, max(0, s["volume_percent"]), s["mute"],
                    lambda v, n=n: be.set_volume("source", n, v), lambda m, n=n: be.set_mute("source", n, m),
                    s["default"], lambda n=n: be.set_default("source", n),
                    device_icon_widget(n, s["description"], "source")))
        be.run_async(be.sink_inputs, self._apps)

    def _apps(self, inputs, err):
        clear(self.apps_box)
        shown = 0
        for i in inputs or []:
            props = i.get("properties", {})
            media = props.get("media.name", "")
            if "Atlas" in media:
                continue
            vols = [v.get("value", 0) for v in i.get("volume", {}).values()]
            pct = (sum(vols) / len(vols) * 100 / 65536) if vols else 100
            idx = i["index"]
            node = props.get("node.name", "")
            title = props.get("application.name") or media or node or "?"
            sub = media if media != title else node
            gicon = app_gicon(props.get("application.icon_name"), props.get("pipewire.access.portal.app_id"),
                              props.get("application.id"), props.get("application.process.binary"),
                              props.get("application.name"),
                              node.replace(".", "_").replace("-", "_").split("_")[0])
            self.apps_box.append(self._row(title, sub, pct, i.get("mute", False),
                                           lambda v, idx=idx: be.set_input_volume(idx, v),
                                           lambda m, idx=idx: be.set_input_mute(idx, m),
                                           lead=app_icon_widget(gicon)))
            shown += 1
        if not shown:
            self.apps_box.append(lbl(tr("Ninguna aplicación está reproduciendo."), ["dim", "small"]))
