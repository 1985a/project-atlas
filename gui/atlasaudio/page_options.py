"""Página Opciones."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, GLib, Gio, Gtk  # noqa: E402

from . import backend as be  # noqa: E402
from . import i18n  # noqa: E402
from .common import Debounce, last_line, lbl, page_box, page_header, panel, reopen, scrolled  # noqa: E402
from .i18n import tr  # noqa: E402

LANG_NAMES = {"es": "Español", "en": "English", "auto": tr("Automático (el del sistema)")}


class OptionsPage(Gtk.Box):
    """Interruptores de todo lo que no es un perfil: EasyEffects, mezcla a 5 altavoces,
    5.1 directo, bajar la música, noche, crossfeed, bandeja, móvil y copia de ajustes."""

    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        self.sw = {}
        box = page_box()
        box.append(page_header(tr("Opciones"), tr("EasyEffects, cómo se reparte la música, horarios y acceso rápido."),
                               "emblem-system-symbolic"))

        ee = panel("EasyEffects", icon_name="atlas-effects-symbolic",
                   subtitle=tr("El ecualizador según lo que suena vive en EasyEffects. Atlas lo arranca sin el fallo "
                            "de Qt que lo dejaba congelado y lo reinicia solo si se bloquea."))
        st = Gtk.Box(spacing=8)
        self.ee_lbl = lbl("—", ["dim"], hexpand=True, wrap=True)
        st.append(self.ee_lbl)
        rb = Gtk.Button(label=tr("Reiniciar ahora"))
        rb.connect("clicked", lambda *_: self._run(be.ee_restart, tr("Reiniciando EasyEffects…")))
        st.append(rb)
        ee.append(st)
        self._row(ee, "ee_auto", tr("Abrir al iniciar sesión"), tr("En segundo plano, sin ventana."),
                  lambda on: self._run(be.ee_autostart, None, on))
        self._row(ee, "ee_open", tr("Abrirlo solo si está cerrado"),
                  tr("Sin él no hay ecualizador ni Smart Volume por software. Atlas avisa cuando lo abre."),
                  lambda on: self._run(be.ee_keep_open, None, on))
        self._row(ee, "ee_watch", tr("Vigilar y reiniciar si se bloquea"), tr("Lo comprueba cada dos minutos."),
                  lambda on: self._run(be.ee_watchdog, None, on))
        box.append(ee)

        spk = panel(tr("Altavoces y vídeo"), icon_name="audio-speakers-symbolic")
        self._row(spk, "upmix", tr("Música en todos los altavoces"),
                  tr("Lo que suena igual en los dos canales (la voz) va al central y el ambiente a los traseros, "
                  "como un decodificador Pro Logic II. Solo con los altavoces; activarlo reinicia EasyEffects."),
                  lambda on: self._run(be.feature_set, tr("Reiniciando EasyEffects…"), "upmix", on))
        mr = Gtk.Box(spacing=10)
        mr.append(lbl(tr("Modo"), ["dim"]))
        self.up_mode = Gtk.DropDown.new_from_strings([tr("Suave: voz delante y ambiente discreto detrás"),
                                                      tr("Fiesta: los traseros casi al nivel de los frontales")])
        self.up_mode.set_hexpand(True)
        self.up_mode.connect("notify::selected", lambda d, _p: None if self._upd else self._run(
            be.upmix_mode, None, "fiesta" if d.get_selected() == 1 else "suave"))
        mr.append(self.up_mode)
        spk.append(mr)
        self._row(spk, "surround", tr("5.1 directo para vídeo y juegos"),
                  tr("Los reproductores de vídeo (mpv, VLC, Kodi…) y los juegos de Wine/Proton van a la tarjeta sin "
                  "pasar por EasyEffects: el 5.1 de una película o de un juego llega con sus 6 canales en vez de "
                  "mezclado a estéreo."),
                  lambda on: self._run(be.feature_set, tr("Reiniciando EasyEffects…"), "surround", on))
        self.sur_apps = lbl("", ["dim", "small"], wrap=True)
        spk.append(self.sur_apps)
        box.append(spk)

        mus = panel(tr("Música"), icon_name="atlas-mixer-symbolic")
        self._row(mus, "duck", tr("Bajar la música cuando suena otra cosa"),
                  tr("En una llamada (Discord, o WhatsApp Web y Meet en el navegador) los juegos y la música de MPD "
                  "bajan solo mientras alguien habla y vuelven tras 4 s de silencio; con un vídeo baja la música. "
                  "Si cambias tú el volumen durante la llamada, Atlas ya no lo toca."),
                  lambda on: self._run(be.feature_set, None, "duck", on))
        self._row(mus, "duck_games", tr("También con un juego abierto"),
                  tr("La música de MPD baja mientras suena un juego o un emulador (RetroArch, Steam…) y vuelve al "
                  "cerrarlo."),
                  lambda on: self._run(be.duck_with_games, None, on))
        dl = Gtk.Box(spacing=10)
        dl.append(lbl(tr("Baja al"), ["dim"]))
        self.duck_sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 5, 90, 5)
        self.duck_sc.set_hexpand(True)
        self.duck_sc.set_draw_value(False)
        self.duck_sc.add_css_class("accent")
        self.duck_val = lbl("30 %", ["fx-value"], width_chars=5)
        self._duck_deb = Debounce(400, lambda v: be.run_async(be.duck_level, lambda *_: None, v))
        self.duck_sc.connect("value-changed", self._duck_moved)
        dl.append(self.duck_sc)
        dl.append(self.duck_val)
        mus.append(dl)
        box.append(mus)

        sv = panel("Smart Volume", icon_name="atlas-mixer-symbolic")
        self._row(sv, "smartvol", tr("Nivelar el volumen (Smart Volume)"),
                  tr("Sube lo que suena flojo y baja lo fuerte en toda la mezcla: si entra un vídeo encima de la "
                  "música, la música queda debajo pero se sigue oyendo. Si la tarjeta lo trae (Sound Blaster), "
                  "lo hace su chip; si no, Atlas lo hace por software. En los juegos se pausa."),
                  lambda on: self._run(be.feature_set, None, "smartvol", on))
        self.sv_engine = lbl("", ["dim", "small"], wrap=True)
        sv.append(self.sv_engine)
        smr = Gtk.Box(spacing=10)
        smr.append(lbl(tr("Modo"), ["dim"]))
        self.sv_mode = Gtk.DropDown.new_from_strings(["Normal", tr("Fuerte"), tr("Noche")])
        self.sv_mode.connect("notify::selected", self._sv_mode_changed)
        smr.append(self.sv_mode)
        sv.append(smr)
        slr = Gtk.Box(spacing=10)
        slr.append(lbl(tr("Nivel"), ["dim"]))
        self.sv_sc = Gtk.Scale.new_with_range(Gtk.Orientation.HORIZONTAL, 0, 100, 1)
        self.sv_sc.set_hexpand(True)
        self.sv_sc.set_draw_value(False)
        self.sv_sc.add_css_class("accent")
        self.sv_val = lbl("74", ["fx-value"], width_chars=4)
        self._sv_deb = Debounce(500, lambda v: be.run_async(be.smartvol_level, lambda *_: None, v))
        self.sv_sc.connect("value-changed", self._sv_moved)
        slr.append(self.sv_sc)
        slr.append(self.sv_val)
        self.sv_level_row = slr
        sv.append(slr)
        box.append(sv)

        night = panel(tr("Noche"), icon_name="weather-clear-night-symbolic")
        self._row(night, "night", tr("Perfil de noche por horario"),
                  tr("En ese horario, música, vídeo y navegación usan el perfil Noche (menos graves y picos más "
                  "suaves). Los juegos conservan el suyo."),
                  lambda on: self._run(be.feature_set, None, "night", on))
        hr = Gtk.Box(spacing=8)
        hr.append(lbl(tr("De"), ["dim"]))
        self.n_start = Gtk.Entry(width_chars=6, max_length=5, placeholder_text="23:00")
        hr.append(self.n_start)
        hr.append(lbl(tr("a"), ["dim"]))
        self.n_end = Gtk.Entry(width_chars=6, max_length=5, placeholder_text="07:00")
        hr.append(self.n_end)
        hb = Gtk.Button(label=tr("Guardar horario"))
        hb.connect("clicked", self._save_hours)
        hr.append(hb)
        night.append(hr)
        box.append(night)

        hp = panel(tr("Auriculares"), icon_name="audio-headphones-symbolic")
        self._row(hp, "crossfeed", tr("Crossfeed"),
                  tr("Mezcla un poco de cada canal en el otro, como pasa con altavoces: la música deja de sonar "
                  "«dentro de la cabeza». Solo con auriculares."),
                  lambda on: self._run(be.crossfeed, None, on))
        box.append(hp)

        acc = panel(tr("Acceso rápido"), icon_name="input-keyboard-symbolic",
                    subtitle=tr("Atajos en sway: $mod+Shift+a y una tecla (u: 5 altavoces, d: 5.1 directo, b: bajar "
                             "música, z: noche, k: reiniciar EasyEffects, h: auriculares…)."))
        self._row(acc, "tray", tr("Icono en la bandeja"), tr("Perfil, salida y estas opciones desde la barra."),
                  lambda on: self._run(be.feature_set, None, "tray", on))
        self._row(acc, "remote", tr("Control desde el móvil"),
                  tr("Una página para el móvil en tu red local: volumen, música, salida y perfiles. Pide una clave "
                  "que va en el enlace; nadie fuera de tu red puede abrirla."),
                  lambda on: self._run(be.feature_set, None, "remote", on))
        ur = Gtk.Box(spacing=8)
        self.url = lbl("", ["mono", "small"], hexpand=True, selectable=True, wrap=True)
        ur.append(self.url)
        self.copy_btn = Gtk.Button(icon_name="edit-copy-symbolic", tooltip_text=tr("Copiar el enlace"))
        self.copy_btn.connect("clicked", lambda *_: (self.get_clipboard().set(self.url.get_label()),
                                                     self.win.toast(tr("Enlace copiado"))))
        ur.append(self.copy_btn)
        nk = Gtk.Button(label=tr("Clave nueva"), tooltip_text=tr("El enlace anterior deja de funcionar"))
        nk.connect("clicked", lambda *_: self._run(be.remote_new_key, None))
        ur.append(nk)
        self.url_row = ur
        acc.append(ur)
        box.append(acc)

        lang = panel(tr("Idioma"), icon_name="preferences-desktop-locale-symbolic",
                     subtitle=tr("El de la ventana, la bandeja, la página del móvil y los mensajes de "
                                 "audio-profile. Se aplica al volver a abrir Atlas Audio."))
        lr = Gtk.Box(spacing=10)
        lr.append(lbl(tr("Idioma"), ["dim"], hexpand=True))
        self.lang_dd = Gtk.DropDown.new_from_strings([LANG_NAMES[k] for k in i18n.SETTINGS])
        self.lang_dd.set_selected(i18n.SETTINGS.index(i18n.setting()))
        self.lang_dd.connect("notify::selected", self._lang_changed)
        lr.append(self.lang_dd)
        lang.append(lr)
        box.append(lang)

        tsec = panel(tr("Tus ajustes"), icon_name="document-save-symbolic",
                   subtitle=tr("Guarda en un archivo tu configuración de Atlas y tus presets de EasyEffects, para "
                            "otro PC o una instalación nueva. Al importar, los de ahora se guardan antes."))
        trb = Gtk.Box(spacing=8)
        ex = Gtk.Button(label=tr("Exportar…"))
        ex.connect("clicked", self._export)
        trb.append(ex)
        im = Gtk.Button(label=tr("Importar…"))
        im.connect("clicked", self._import)
        trb.append(im)
        tsec.append(trb)
        box.append(tsec)
        self.append(scrolled(box))

    def _lang_changed(self, dd, _p):
        setting = i18n.SETTINGS[dd.get_selected()]

        def done(_r, err):
            if err:
                self.win.toast(err)
                return
            t = Adw.Toast(title=tr("Idioma guardado: se verá al volver a abrir Atlas Audio"), timeout=8,
                          button_label=tr("Reabrir ahora"))
            t.connect("button-clicked", lambda *_: reopen("options"))
            self.win.toasts.add_toast(t)
        be.run_async(be.lang_set, done, setting)

    # --- filas ---
    def _row(self, parent, key, title, sub, on_change):
        r = Gtk.Box(spacing=12, css_classes=["check-row"])
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title))
        col.append(lbl(sub, ["dim", "small"], wrap=True))
        r.append(col)
        sw = Gtk.Switch(valign=Gtk.Align.CENTER)
        sw.connect("notify::active", lambda s, _p: None if self._upd else on_change(s.get_active()))
        r.append(sw)
        parent.append(r)
        self.sw[key] = sw

    def _run(self, fn, pending, *args):
        if pending:
            self.win.toast(pending)
        be.run_async(fn, lambda r, e: (self.win.toast(last_line(r, e)), self.load()), *args)

    def _duck_moved(self, sc):
        v = int(sc.get_value())
        self.duck_val.set_label(f"{v} %")
        if not self._upd:
            self._duck_deb(v)

    def _sv_moved(self, sc):
        v = int(sc.get_value())
        self.sv_val.set_label(str(v))
        if not self._upd:
            self._sv_deb(v)

    def _sv_mode_changed(self, dd, _p):
        modes = ("normal", "loud", "night")
        self.sv_level_row.set_sensitive(dd.get_selected() == 0)   # el nivel solo cuenta en Normal
        if not self._upd:
            self._run(be.smartvol_mode, None, modes[dd.get_selected()])

    def _save_hours(self, *_):
        a, b = self.n_start.get_text().strip(), self.n_end.get_text().strip()
        self._run(be.night_hours, None, a, b)

    # --- estado ---
    def load(self):
        def read():
            st = {k: be.feature_status(k)
                  for k in ("ee", "upmix", "surround", "duck", "night", "tray", "remote", "smartvol")}
            st["eq"] = be.eq_status()
            return st
        be.run_async(read, self._show)

    def _show(self, st, err):
        if err or not st:
            return
        self._upd = True
        try:
            ee = st["ee"]
            text = {"running": tr("Abierto y responde"), "stuck": tr("Bloqueado (no responde)"),
                    "closed": tr("Cerrado"), "missing": tr("No instalado")}.get(ee.get("state"), "—")
            self.ee_lbl.set_label(text + ("" if ee.get("service") else tr(" · servicio sin instalar (make install)")))
            self.sw["ee_auto"].set_active(bool(ee.get("autostart")))
            self.sw["ee_watch"].set_active(bool(ee.get("watchdog")))
            self.sw["ee_open"].set_active(bool(ee.get("keep_open")))
            for k in ("upmix", "surround", "duck", "night", "tray", "remote"):
                self.sw[k].set_active(bool(st[k].get("enabled")))
            self.up_mode.set_selected(1 if st["upmix"].get("mode") == "fiesta" else 0)
            self.sur_apps.set_label(tr("Programas: {0}").format(st["surround"].get("apps", "").replace(",", ", ")))
            self.sw["duck_games"].set_active(bool(st["duck"].get("with_games")))
            self.sw["duck_games"].set_sensitive(bool(st["duck"].get("enabled")))
            self.duck_sc.set_value(st["duck"].get("level") or 30)
            self.duck_val.set_label(f"{int(self.duck_sc.get_value())} %")
            sv = st["smartvol"]
            self.sw["smartvol"].set_active(bool(sv.get("enabled", True)))
            mode = {"normal": 0, "loud": 1, "night": 2}.get(sv.get("mode"), 0)
            self.sv_mode.set_selected(mode)
            self.sv_level_row.set_sensitive(mode == 0)
            self.sv_sc.set_value(sv.get("level", 74))
            self.sv_val.set_label(str(int(self.sv_sc.get_value())))
            if sv.get("engine") == "hardware":
                eng = tr("Lo hace el chip de la tarjeta (se guarda con tu volumen).")
            else:
                eng = tr("Lo hace Atlas por software, en EasyEffects.")
                if sv.get("game_paused"):
                    eng += tr(" Ahora en pausa: perfil de juego.")
            self.sv_engine.set_label(eng)
            if not self.n_start.has_focus():
                self.n_start.set_text(st["night"].get("start", ""))
            if not self.n_end.has_focus():
                self.n_end.set_text(st["night"].get("end", ""))
            self.sw["crossfeed"].set_active(bool((st["eq"] or {}).get("tune", {}).get("crossfeed")))
            url = st["remote"].get("url", "") if st["remote"].get("active") else ""
            self.url.set_label(url)
            self.url_row.set_visible(bool(url))
        finally:
            self._upd = False

    # --- exportar / importar ---
    def _export(self, *_):
        d = Gtk.FileDialog(title=tr("Exportar ajustes"), initial_name="atlas-ajustes.tar.gz")
        d.save(self.win, None, self._export_done)

    def _export_done(self, d, res):
        try:
            f = d.save_finish(res)
        except GLib.Error:
            return
        self._run(be.settings_export, tr("Exportando…"), f.get_path())

    def _import(self, *_):
        d = Gtk.FileDialog(title=tr("Importar ajustes"))
        filt = Gtk.FileFilter(name=tr("Ajustes de Atlas (.tar.gz)"))
        filt.add_pattern("*.tar.gz")
        store = Gio.ListStore.new(Gtk.FileFilter)
        store.append(filt)
        d.set_filters(store)
        d.open(self.win, None, self._import_done)

    def _import_done(self, d, res):
        try:
            f = d.open_finish(res)
        except GLib.Error:
            return
        self._run(be.settings_import, tr("Importando…"), f.get_path())
