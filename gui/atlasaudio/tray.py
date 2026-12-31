"""Icono de Atlas Audio en la bandeja (StatusNotifierItem propio + menú dbusmenu).

Clic izquierdo: abre Atlas Audio. Clic derecho: menú (perfil, salida, opciones);
en swaybar, que no dibuja menús, abre también la ventana.
Rueda: volumen. Sin GTK: el icono y el menú van por D-Bus, y la barra (swaybar,
waybar, KDE…) los dibuja. libayatana-appindicator no atiende al clic izquierdo
(«No handler for Activate»), por eso no se usa.

Las órdenes van a la CLI en un hilo, para que el menú nunca se congele.
"""
from __future__ import annotations

import contextlib
import os
import subprocess
import sys
import threading
from pathlib import Path

import gi

gi.require_version("Dbusmenu", "0.4")
from gi.repository import Dbusmenu, Gio, GLib  # noqa: E402

from . import backend as be  # noqa: E402
from .i18n import tr  # noqa: E402
from .session import graphical_env  # noqa: E402

REFRESH_S = 5
ICON = "org.atlas.AudioControl"
ITEM_PATH = "/StatusNotifierItem"
MENU_PATH = "/MenuBar"
WATCHER = "org.kde.StatusNotifierWatcher"
TOGGLES = (("upmix", tr("Música en todos los altavoces")), ("duck", tr("Bajar la música cuando suena otra cosa")),
           ("night", tr("Perfil de noche por horario")), ("surround", tr("5.1 directo para vídeo y juegos")))

SNI_XML = """
<node>
  <interface name="org.kde.StatusNotifierItem">
    <property name="Category" type="s" access="read"/>
    <property name="Id" type="s" access="read"/>
    <property name="Title" type="s" access="read"/>
    <property name="Status" type="s" access="read"/>
    <property name="IconName" type="s" access="read"/>
    <property name="IconThemePath" type="s" access="read"/>
    <property name="ToolTip" type="(sa(iiay)ss)" access="read"/>
    <property name="Menu" type="o" access="read"/>
    <property name="ItemIsMenu" type="b" access="read"/>
    <method name="Activate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="SecondaryActivate"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="ContextMenu"><arg type="i" direction="in"/><arg type="i" direction="in"/></method>
    <method name="Scroll"><arg type="i" direction="in"/><arg type="s" direction="in"/></method>
    <signal name="NewTitle"/>
    <signal name="NewIcon"/>
    <signal name="NewToolTip"/>
    <signal name="NewStatus"><arg type="s"/></signal>
  </interface>
</node>
"""


def _icon_dir() -> str:
    """Carpeta con el SVG del logo: la barra busca el icono por su nombre en ella."""
    for d in (Path.home() / ".local/share/icons/hicolor/scalable/apps",
              Path("/usr/local/share/icons/hicolor/scalable/apps"),
              Path("/usr/share/icons/hicolor/scalable/apps"), be.HERE.parent / "data"):
        if (d / f"{ICON}.svg").is_file():
            return str(d)
    return ""


def _open_app():
    def work():
        launcher = Path(sys.argv[0]).resolve().with_name("atlas-audio")
        cmd = [str(launcher) if launcher.exists() else "atlas-audio"]
        try:
            # los errores de la ventana quedan en el registro del servicio
            rc = subprocess.run(cmd, env=graphical_env(), stdout=subprocess.DEVNULL, start_new_session=True,
                                check=False).returncode
        except OSError as e:
            print(e, file=sys.stderr)
            rc = 1
        if rc > 0:
            _notify_failure()
    threading.Thread(target=work, daemon=True).start()


def _notify_failure():
    with contextlib.suppress(OSError, subprocess.TimeoutExpired):
        subprocess.run(["notify-send", "-a", "Atlas Audio", "-i", ICON, tr("No se pudo abrir Atlas Audio"),
                        tr("El motivo está en: journalctl --user -u atlas-tray")], timeout=5, check=False)


class Tray:
    def __init__(self):
        self.bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
        self.icon_dir = _icon_dir()
        self.tooltip = "Atlas Audio"
        self.updating = False
        self._build_menu()
        node = Gio.DBusNodeInfo.new_for_xml(SNI_XML)
        self.bus.register_object(ITEM_PATH, node.interfaces[0], self._on_call, self._on_get, None)
        self.name = f"org.kde.StatusNotifierItem-{os.getpid()}-1"
        Gio.bus_own_name_on_connection(self.bus, self.name, Gio.BusNameOwnerFlags.NONE, None, None)
        # registrarse ahora y cada vez que la barra (el watcher) arranque de nuevo
        Gio.bus_watch_name_on_connection(self.bus, WATCHER, Gio.BusNameWatcherFlags.NONE,
                                         lambda *_: self._register(), None)
        self.refresh()
        GLib.timeout_add_seconds(REFRESH_S, self.refresh)

    # --- StatusNotifierItem ---
    def _register(self):
        self.bus.call(WATCHER, "/StatusNotifierWatcher", WATCHER, "RegisterStatusNotifierItem",
                      GLib.Variant("(s)", (self.name,)), None, Gio.DBusCallFlags.NONE, -1, None, None)

    def _on_get(self, _conn, _sender, _path, _iface, prop):
        values = {
            "Category": GLib.Variant("s", "Hardware"),
            "Id": GLib.Variant("s", "atlas-audio"),
            "Title": GLib.Variant("s", "Atlas Audio"),
            "Status": GLib.Variant("s", "Active"),
            "IconName": GLib.Variant("s", ICON if self.icon_dir else "audio-card"),
            "IconThemePath": GLib.Variant("s", self.icon_dir),
            "ToolTip": GLib.Variant("(sa(iiay)ss)", ("", [], "Atlas Audio", self.tooltip)),
            "Menu": GLib.Variant("o", MENU_PATH),
            "ItemIsMenu": GLib.Variant("b", False),   # el clic izquierdo es Activate, no el menú
        }
        return values.get(prop)

    def _on_call(self, _conn, _sender, _path, _iface, method, params, invocation):
        # ContextMenu solo llega de barras que no dibujan el menú (swaybar): ahí el clic
        # derecho abre la ventana, que tiene las mismas opciones
        if method in ("Activate", "SecondaryActivate", "ContextMenu"):
            _open_app()
        elif method == "Scroll":
            delta, orientation = params.unpack()
            if orientation == "vertical" and delta:
                # la rueda hacia arriba da delta negativo en la mayoría de barras
                self._bg(["amixer", "-q", "set", "Master", "2%-" if delta > 0 else "2%+"])
        invocation.return_value(None)

    # --- menú ---
    def _item(self, parent, label="", toggle=None, on_click=None, sep=False, enabled=True):
        it = Dbusmenu.Menuitem.new()
        if sep:
            it.property_set(Dbusmenu.MENUITEM_PROP_TYPE, Dbusmenu.CLIENT_TYPES_SEPARATOR)
        else:
            it.property_set(Dbusmenu.MENUITEM_PROP_LABEL, label)
            it.property_set_bool(Dbusmenu.MENUITEM_PROP_ENABLED, enabled)
            if toggle:
                it.property_set(Dbusmenu.MENUITEM_PROP_TOGGLE_TYPE, toggle)
                it.property_set_int(Dbusmenu.MENUITEM_PROP_TOGGLE_STATE, 0)
            if on_click:
                it.connect("item-activated", lambda *_: on_click())
        parent.child_append(it)
        return it

    def _build_menu(self):
        self.server = Dbusmenu.Server.new(MENU_PATH)
        root = Dbusmenu.Menuitem.new()
        self.header = self._item(root, "Atlas Audio", enabled=False)
        self._item(root, tr("Abrir Atlas Audio"), on_click=_open_app)
        self._item(root, sep=True)
        self.prof_menu = self._item(root, tr("Perfil"))
        self.prof_menu.property_set(Dbusmenu.MENUITEM_PROP_CHILD_DISPLAY, Dbusmenu.MENUITEM_CHILD_DISPLAY_SUBMENU)
        self.prof_items: dict[str, Dbusmenu.Menuitem] = {}
        self.auto = self._item(root, tr("Perfil automático"), Dbusmenu.MENUITEM_TOGGLE_CHECK,
                               lambda: self._cli("auto", "off" if self._on(self.auto) else "on"))
        self.out = self._item(root, tr("Pasar a auriculares"), on_click=lambda: self._cli("output", "toggle"))
        self._item(root, sep=True)
        self.toggles = {}
        for key, label in TOGGLES:
            self.toggles[key] = self._item(root, label, Dbusmenu.MENUITEM_TOGGLE_CHECK,
                                           lambda k=key: self._cli(k, "off" if self._on(self.toggles[k]) else "on"))
        self.fiesta = self._item(root, tr("Modo fiesta (traseros fuertes)"), Dbusmenu.MENUITEM_TOGGLE_CHECK,
                                 lambda: self._cli("upmix", "mode", "suave" if self._on(self.fiesta) else "fiesta"))
        self._item(root, sep=True)
        self._item(root, tr("Silencio"), on_click=lambda: self._bg(["amixer", "-q", "set", "Master", "toggle"]))
        self._item(root, tr("Reiniciar EasyEffects"), on_click=lambda: self._cli("ee", "restart"))
        self.server.set_root(root)

    @staticmethod
    def _on(item) -> bool:
        return item.property_get_int(Dbusmenu.MENUITEM_PROP_TOGGLE_STATE) == 1

    @staticmethod
    def _set(item, on: bool):
        item.property_set_int(Dbusmenu.MENUITEM_PROP_TOGGLE_STATE, 1 if on else 0)

    # --- órdenes en segundo plano ---
    def _bg(self, cmd: list[str]):
        def work():
            subprocess.run(cmd, capture_output=True, timeout=90, check=False)
            GLib.idle_add(self.refresh)
        threading.Thread(target=work, daemon=True).start()

    def _cli(self, *args: str):
        self._bg([be.CLI, *args])

    # --- estado ---
    def refresh(self):
        be.run_async(self._read_state, self._apply_state)
        return True

    @staticmethod
    def _read_state():
        def safe(*a):
            try:
                return be.run(*a, timeout=15)
            except (be.CliError, ValueError):
                return {}
        return {"auto": safe("auto", "status"), "out": safe("output", "status"),
                "profiles": safe("profiles"), "eq": safe("eq", "status"),
                **{k: safe(k, "status") for k, _ in TOGGLES}}

    def _apply_state(self, s, err):
        if err or not s:
            return
        profiles = s["profiles"] if isinstance(s["profiles"], list) else []
        if not self.prof_items and profiles:
            for p in profiles:
                if p.get("enabled", True):
                    self.prof_items[p["id"]] = self._item(self.prof_menu, p.get("name", p["id"]),
                                                          Dbusmenu.MENUITEM_TOGGLE_RADIO,
                                                          lambda i=p["id"]: self._cli("apply", i))
        cur = s["auto"].get("current", "")
        for pid, item in self.prof_items.items():
            self._set(item, pid == cur)
        names = {p["id"]: p.get("name", p["id"]) for p in profiles}
        eq = s["eq"]
        now = f" · {eq['family']} → {eq['preset']}" if eq.get("family") and eq.get("preset") else ""
        name = names.get(cur, cur or "—")
        self.header.property_set(Dbusmenu.MENUITEM_PROP_LABEL, tr("Ahora: {0}{1}").format(name, now))
        self.prof_menu.property_set(Dbusmenu.MENUITEM_PROP_LABEL, tr("Perfil: {0}").format(name))
        self._set(self.auto, s["auto"].get("mode") == "auto")
        hp = s["out"].get("mode") == "headphones"
        out_text = tr("Pasar a los altavoces") if hp else tr("Pasar a auriculares")
        self.out.property_set(Dbusmenu.MENUITEM_PROP_LABEL, out_text)
        for k, item in self.toggles.items():
            self._set(item, bool(s[k].get("enabled")))
        self._set(self.fiesta, s["upmix"].get("mode") == "fiesta")
        tip = tr("Perfil: {0}{1}").format(name, now) + (tr(" · auriculares") if hp else "")
        if tip != self.tooltip:
            self.tooltip = tip
            self.bus.emit_signal(None, ITEM_PATH, "org.kde.StatusNotifierItem", "NewToolTip", None)


def main(argv: list[str]) -> int:
    Tray()
    GLib.MainLoop().run()
    return 0
