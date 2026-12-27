"""Página Recuperación."""

from __future__ import annotations

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Adw", "1")
from gi.repository import Adw, Gtk, Pango  # noqa: E402

from . import backend as be  # noqa: E402
from .common import clear, icon, lbl, page_box, page_header, panel, pill, scrolled  # noqa: E402
from .i18n import tr  # noqa: E402


class RecoverPage(Gtk.Box):
    def __init__(self, win):
        super().__init__(orientation=Gtk.Orientation.VERTICAL)
        self.win = win
        self._upd = False
        self.running = False
        box = page_box()
        box.append(page_header(tr("Recuperación"), tr("Diagnóstico funcional y recuperación escalonada (BUG-001: audio "
                                               "perdido tras suspender)."),
                                               "atlas-recover-symbolic"))
        act = panel()
        row = Gtk.Box(spacing=8)
        self.btn_check = Gtk.Button(css_classes=["big-button"])
        self.btn_check.set_child(Adw.ButtonContent(icon_name="atlas-diag-symbolic", label=tr("Comprobar")))
        self.btn_check.connect("clicked", lambda *_: self.run(["check"]))
        row.append(self.btn_check)
        self.btn_rec = Gtk.Button(css_classes=["big-button", "suggested-action"])
        self.btn_rec.set_child(Adw.ButtonContent(icon_name="atlas-recover-symbolic", label=tr("Recuperar")))
        self.btn_rec.connect("clicked", lambda *_: self.run(["recover"]))
        row.append(self.btn_rec)
        self.btn_force = Gtk.Button(css_classes=["big-button"])
        self.btn_force.set_child(Adw.ButtonContent(icon_name="atlas-warn-symbolic", label=tr("Forzar (se oye mal)")))
        self.btn_force.set_tooltip_text(tr("Ejecuta la escalera aunque la sonda diga que todo va bien"))
        self.btn_force.connect("clicked", lambda *_: self.run(["recover", "--force"]))
        row.append(self.btn_force)
        tone = Gtk.Button(css_classes=["big-button"])
        tone.set_child(Adw.ButtonContent(icon_name="media-playback-start-symbolic", label=tr("Tono de prueba")))
        tone.connect("clicked", lambda *_: self.win.test_tone())
        row.append(tone)
        row.append(Gtk.Box(hexpand=True))
        rep = Gtk.Button()
        rep.set_child(Adw.ButtonContent(icon_name="document-save-symbolic", label=tr("Crear informe")))
        rep.connect("clicked", self._report)
        row.append(rep)
        act.append(row)
        act.append(lbl(tr("Escalera: 1 · reabrir la tarjeta → 2 · reiniciar pipewire-pulse → 3 · reiniciar PipeWire "
                       "completo y reparar el portal. Tras cada paso se verifica en hardware y solo se sube si "
                       "sigue fallando."), ["dim", "small"], wrap=True))
        self.log = Gtk.TextView(editable=False, monospace=True, cursor_visible=False, wrap_mode=Gtk.WrapMode.WORD_CHAR,
                                top_margin=10, bottom_margin=10, left_margin=12, right_margin=12)
        sw = Gtk.ScrolledWindow(min_content_height=220, css_classes=["log"])
        sw.set_child(self.log)
        act.append(sw)
        box.append(act)

        prot = panel(tr("Protección al suspender"), icon_name="atlas-shield-symbolic")
        self.sw_watch = self._switch(prot, tr("Daemon de Atlas (audio-profile-watch)"),
                                     tr("Vigila la suspensión y aplica los perfiles automáticos."), self._watch)
        self.sw_quiesce = self._switch(prot, tr("Cerrar la tarjeta antes de dormir"),
                                       tr("Evita que el DMA quede atascado al reanudar (causa de BUG-001)."),
                                       lambda on: be.conf_set("watch.quiesce_before_sleep", "yes" if on else "no"))
        self.sw_auto = self._switch(prot, tr("Verificar y recuperar al reanudar"), "",
                                    lambda on: be.conf_set("watch.auto_recover", "yes" if on else "no"))
        self.sw_notify = self._switch(prot, tr("Avisarme si no se pudo recuperar"), "",
                                      lambda on: be.conf_set("watch.notify", "yes" if on else "no"))
        box.append(prot)

        hist = panel(tr("Historial de reanudaciones y recuperaciones"), icon_name="atlas-latency-symbolic")
        self.hist_sum = lbl("", ["dim"], wrap=True)
        hist.append(self.hist_sum)
        self.hist = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        hist.append(self.hist)
        box.append(hist)
        self.append(scrolled(box))

    def _switch(self, parent, title, sub, fn):
        r = Gtk.Box(spacing=8, css_classes=["check-row"])
        col = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, hexpand=True)
        col.append(lbl(title))
        if sub:
            col.append(lbl(sub, ["dim", "small"], wrap=True))
        r.append(col)
        s = Gtk.Switch(valign=Gtk.Align.CENTER)
        s.connect("notify::active", lambda w, _p: None if self._upd else fn(w.get_active()))
        r.append(s)
        parent.append(r)
        return s

    def _watch(self, on):
        be.run_async(be.watch_enable, lambda r, e: (
            self.win.toast(tr("Daemon activado") if on else tr("Daemon detenido")) if r and r.returncode == 0
            else self.win.toast((r.stderr.strip() if r else str(e)) or tr("No se pudo cambiar el servicio")),
            self.win.refresh_watch()), on)

    def update_settings(self, w):
        self._upd = True
        self.sw_watch.set_active(bool(w.get("active")))
        self.sw_watch.set_sensitive(bool(w.get("loaded")))
        self.sw_quiesce.set_active(be.conf_get("watch.quiesce_before_sleep", "yes") == "yes")
        self.sw_auto.set_active(be.conf_get("watch.auto_recover", "yes") == "yes")
        self.sw_notify.set_active(be.conf_get("watch.notify", "yes") == "yes")
        self._upd = False

    def write(self, text, tag=None):
        buf = self.log.get_buffer()
        buf.insert(buf.get_end_iter(), text + "\n")
        mark = buf.create_mark(None, buf.get_end_iter(), False)
        self.log.scroll_mark_onscreen(mark)

    def run(self, args):
        if self.running:
            return
        self.running = True
        for b in (self.btn_check, self.btn_rec, self.btn_force):
            b.set_sensitive(False)
        self.log.get_buffer().set_text("")
        self.write(f"$ audio-profile {' '.join(args)}")
        if args[0] == "check":
            be.run_async(lambda: be.run("check", timeout=20), self._checked)
            return
        icons = {"ok": "✓", "fail": "✗", "warn": "⚠", "info": "·"}

        def line(ev):
            k = ev.get("event")
            if k == "level":
                self.write(tr("\n== Nivel {0}: {1} ==").format(ev.get('level'), ev.get('message')))
            elif k == "result":
                ok = ev.get('message') == 'recovered'
                self.write(tr("\nResultado: recuperado") if ok else tr("\nResultado: SIN RECUPERAR"))
            else:
                self.write(f"  {icons.get(k, '·')} {ev.get('message')}")

        be.stream_lines(args, line, self._done)

    def _checked(self, r, err):
        if err:
            self.write(f"✗ {err}")
        else:
            for k, name in (("services", tr("Servicios")), ("connection", tr("Conexión")), ("hardware", tr("Hardware")),
                            ("acoustic", tr("Acústica"))):
                d = r["levels"][k]
                ic = {"ok": "✓", "warn": "⚠", "fail": "✗"}.get(d["level"], "?")
                self.write(f"  {ic} {name:<10} {d['detail']}")
        self._done(0)

    def _done(self, rc):
        self.running = False
        for b in (self.btn_check, self.btn_rec, self.btn_force):
            b.set_sensitive(True)
        self.win.refresh()
        self.load_history()

    def _report(self, *_):
        be.run_async(be.report, lambda r, e: self.win.toast(tr("Informe: {0}").format(r['report']) if r else str(e)))

    def load_history(self):
        be.run_async(be.history, self._hist)

    def _hist(self, items, err):
        clear(self.hist)
        items = list(reversed(items or []))
        resumes = [i for i in items if i.get("trigger") == "resume"]
        clean = sum(1 for i in resumes if i.get("final_ok") and not i.get("steps"))
        self.hist_sum.set_label(
            tr("{0} reanudación(es) registradas · {1} sanas sin necesitar acción · {2} con audio al final. "
               "BUG-001 se considera cerrado tras varios ciclos seguidos sanos sin acción.").format(
                len(resumes), clean, sum(1 for i in resumes if i.get('final_ok'))))
        for it in items[:30]:
            r = Gtk.Box(spacing=10, css_classes=["check-row"])
            ok = it.get("final_ok")
            r.append(icon("atlas-ok-symbolic" if ok else "atlas-fail-symbolic", 16,
                          ["icon-ok" if ok else "icon-fail"]))
            r.append(lbl(it.get("time", "")[:19].replace("T", " "), ["mono", "small"]))
            r.append(pill({"resume": tr("reanudación"), "manual": "manual", "gui": "manual"}.get(it.get("trigger"),
                                                                                           it.get("trigger", "")),
                          "accent" if it.get("trigger") == "resume" else ""))
            steps = it.get("steps") or []
            if it.get("dry_run"):
                desc = tr("simulación")
            elif not steps:
                desc = tr("sano, sin acciones")
            else:
                desc = " → ".join(f"{s['action']}{'✓' if s['ok'] else '✗'}" for s in steps)
            r.append(lbl(desc, ["mono", "small"], hexpand=True, ellipsize=Pango.EllipsizeMode.END))
            r.append(lbl(it.get("initial_probe", ""), ["dim", "small"]))
            self.hist.append(r)
        if not items:
            self.hist.append(lbl(tr("Sin historial todavía. Cada reanudación quedará registrada aquí."), ["dim"]))
