"""Control de Atlas Audio desde el móvil (red local).

Un servidor HTTP mínimo (solo biblioteca estándar) con una página para el
móvil. Cada petición lleva la clave de ~/.config/audio-profile/remote.key en
la cabecera X-Atlas-Key; la página la toma del fragmento del enlace (#clave),
que el navegador nunca envía al servidor ni queda en sus registros.

Solo hace lo que está en la lista: perfil, salida, volumen, silencio,
reproducción de MPD y los interruptores de Atlas. Nunca pasa por un shell.
"""
from __future__ import annotations

import contextlib
import hmac
import json
import os
import re
import shutil
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from . import backend as be
from .i18n import N_, language, tr

PROFILE_RE = re.compile(r"^[a-z0-9_-]{1,48}$")
FAIL_DELAY_S = 1.0          # cada clave errónea cuesta un segundo
MAX_BODY = 4096
CLIENT_TIMEOUT_S = 10       # quien conecta y no habla, se desconecta
MAX_CLIENTS = 16            # conexiones a la vez; de sobra para unos móviles
TOGGLES = {"upmix": "upmix", "duck": "duck", "night": "night", "surround": "surround"}

PAGE = """<!DOCTYPE html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="theme-color" content="#1b1b22">
<title>Atlas Audio</title>
<style>
:root{color-scheme:dark;--bg:#16161c;--card:#22222b;--fg:#ececf1;--dim:#a2a2b0;--acc:#e0559a}
*{box-sizing:border-box}body{margin:0;font:16px system-ui,sans-serif;background:var(--bg);color:var(--fg)}
header{padding:18px 16px 6px;display:flex;align-items:center;gap:10px}
header h1{font-size:20px;margin:0}header small{color:var(--dim)}
section{background:var(--card);margin:12px;border-radius:14px;padding:14px}
h2{font-size:13px;letter-spacing:.06em;text-transform:uppercase;color:var(--dim);margin:0 0 10px}
.grid{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}
button{font:inherit;color:var(--fg);background:#2e2e39;border:0;border-radius:10px;padding:13px 10px;
min-height:48px;cursor:pointer}button.on{background:var(--acc);color:#fff}
.row{display:flex;gap:8px}.row button{flex:1}
input[type=range]{width:100%;accent-color:var(--acc);height:36px}
.now{color:var(--dim);font-size:14px;margin-top:6px;overflow-wrap:anywhere}
#err{color:#ff8a8a;margin:12px;display:none}
</style></head><body>
<header><h1>Atlas Audio</h1><small id="mode"></small></header>
<div id="err"></div>
<section><h2>Volumen</h2>
<input id="vol" type="range" min="0" max="100" step="1">
<div class="row"><button data-act="mute" id="mute">Silencio</button></div></section>
<section><h2>Música</h2>
<div class="row"><button data-act="prev">⏮</button><button data-act="toggle">⏯</button>
<button data-act="next">⏭</button></div><div class="now" id="now"></div></section>
<section><h2>Salida</h2><div class="row">
<button data-out="speakers" id="o-speakers">Altavoces 5.1</button>
<button data-out="headphones" id="o-headphones">Auriculares</button></div></section>
<section><h2>Perfil</h2><div class="grid" id="profiles"></div>
<div class="row" style="margin-top:8px"><button data-act="auto" id="auto">Automático</button></div></section>
<section><h2>Opciones</h2><div class="grid">
<button data-tog="upmix" id="t-upmix">Música en todos los altavoces</button>
<button data-tog="duck" id="t-duck">Bajar volumen en llamadas</button>
<button data-tog="night" id="t-night">Noche por horario</button>
<button data-tog="surround" id="t-surround">5.1 directo (vídeo y juegos)</button></div></section>
<script>
const key = location.hash.slice(1);
const err = document.getElementById("err");
async function api(path, body) {
  const r = await fetch(path, {method: body ? "POST" : "GET", headers: {"X-Atlas-Key": key,
    "Content-Type": "application/json"}, body: body ? JSON.stringify(body) : undefined});
  if (!r.ok) throw new Error(r.status === 403 ? "Clave incorrecta: abre el enlace completo."
                                              : "Error " + r.status);
  return r.json();
}
function show(e) { err.textContent = e.message; err.style.display = "block"; }
let sliding = false;
function render(s) {
  err.style.display = "none";
  document.getElementById("mode").textContent = s.auto ? "perfil automático" : "perfil fijo";
  if (!sliding) document.getElementById("vol").value = s.volume;
  document.getElementById("mute").classList.toggle("on", s.muted);
  document.getElementById("now").textContent = s.now || "";
  for (const o of ["speakers", "headphones"]) document.getElementById("o-" + o).classList.toggle("on", s.output === o);
  document.getElementById("auto").classList.toggle("on", s.auto);
  for (const t of ["upmix", "duck", "night", "surround"])
    document.getElementById("t-" + t).classList.toggle("on", !!s[t]);
  const box = document.getElementById("profiles");
  if (box.childElementCount !== s.profiles.length) {
    box.replaceChildren(...s.profiles.map(p => { const b = document.createElement("button");
      b.dataset.profile = p.id; b.textContent = p.name; return b; }));
  }
  for (const b of box.children) b.classList.toggle("on", b.dataset.profile === s.profile);
}
async function refresh() { try { render(await api("/api/state")); } catch (e) { show(e); } }
async function act(body) { try { render(await api("/api/do", body)); } catch (e) { show(e); } }
document.body.addEventListener("click", ev => {
  const b = ev.target.closest("button"); if (!b) return;
  if (b.dataset.profile) act({profile: b.dataset.profile});
  else if (b.dataset.out) act({output: b.dataset.out});
  else if (b.dataset.tog) act({toggle: b.dataset.tog});
  else if (b.dataset.act) act({action: b.dataset.act});
});
const vol = document.getElementById("vol");
vol.addEventListener("input", () => { sliding = true; });
vol.addEventListener("change", () => { sliding = false; act({volume: +vol.value}); });
if (!key) show(new Error("Falta la clave: abre el enlace que da «audio-profile remote status»."));
else { refresh(); setInterval(refresh, 4000); }
</script></body></html>
"""

# Textos de PAGE: se traducen al servirla (los más largos primero, para que
# «Música» no pise «Música en todos los altavoces»)
PAGE_TEXTS = (N_("Volumen"), N_("Silencio"), N_("Música"), N_("Salida"), N_("Altavoces 5.1"), N_("Auriculares"),
              N_("Perfil"), N_("Automático"), N_("Opciones"), N_("Música en todos los altavoces"),
              N_("Bajar volumen en llamadas"), N_("Noche por horario"), N_("5.1 directo (vídeo y juegos)"),
              N_("Clave incorrecta: abre el enlace completo."), N_("perfil automático"), N_("perfil fijo"),
              N_("Falta la clave: abre el enlace que da «audio-profile remote status»."))


def page() -> bytes:
    """PAGE en el idioma de Atlas."""
    html = PAGE.replace('<html lang="es">', f'<html lang="{language()}">', 1)
    for text in sorted(PAGE_TEXTS, key=len, reverse=True):
        html = html.replace(text, tr(text))
    return html.encode()


def _key() -> str:
    try:
        return (be.CONFIG_DIR / "remote.key").read_text().strip()
    except OSError:
        return ""


def _run(*cmd: str, timeout: float = 15) -> str:
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, check=False)
        return p.stdout
    except (OSError, subprocess.TimeoutExpired):
        return ""


def _master() -> tuple[int, bool]:
    out = _run("amixer", "get", "Master")
    m = re.search(r"\[(\d+)%\].*?\[(on|off)\]", out)
    return (int(m.group(1)), m.group(2) == "off") if m else (0, False)


def _cli_json(*args: str):
    try:
        return be.run(*args, timeout=15)
    except (be.CliError, ValueError):
        return {}


_cache: dict = {}
_cache_lock = threading.Lock()


def _profiles() -> list[dict]:
    with _cache_lock:
        if "profiles" not in _cache:
            data = _cli_json("profiles")
            _cache["profiles"] = [{"id": p["id"], "name": p.get("name", p["id"])}
                                  for p in data if isinstance(p, dict) and p.get("enabled", True)] \
                if isinstance(data, list) else []
        return _cache["profiles"]


def state() -> dict:
    auto = _cli_json("auto", "status")
    out = _cli_json("output", "status")
    eq = _cli_json("eq", "status")
    vol, muted = _master()
    now = ""
    if shutil.which("mpc"):
        now = _run("mpc", "current", timeout=3).strip()
    if eq.get("preset") and eq.get("family"):
        now = f"{now}  ·  {eq['family']} → {eq['preset']}" if now else f"{eq['family']} → {eq['preset']}"
    flags = {name: bool(_cli_json(cmd, "status").get("enabled")) for name, cmd in TOGGLES.items()}
    return {"profile": auto.get("current", ""), "auto": auto.get("mode") == "auto",
            "output": out.get("mode", ""), "volume": vol, "muted": muted, "now": now,
            "profiles": _profiles(), **flags}


def do(body: dict) -> None:
    """Ejecuta una orden de la lista; ValueError si no es válida."""
    cli = be.CLI
    if "profile" in body:
        pid = str(body["profile"])
        if not PROFILE_RE.match(pid) or pid not in {p["id"] for p in _profiles()}:
            raise ValueError("perfil")
        _run(cli, "apply", pid, timeout=30)
    elif "output" in body:
        if body["output"] not in ("speakers", "headphones"):
            raise ValueError("salida")
        _run(cli, "output", body["output"], timeout=30)
    elif "volume" in body:
        v = body["volume"]
        if isinstance(v, bool) or not isinstance(v, (int, float)) or not 0 <= v <= 100:
            raise ValueError("volumen")
        _run("amixer", "-q", "set", "Master", f"{int(v)}%")
    elif "toggle" in body:
        name = body["toggle"]
        if not isinstance(name, str) or name not in TOGGLES:
            raise ValueError("opción")
        on = bool(_cli_json(TOGGLES[name], "status").get("enabled"))
        _run(cli, TOGGLES[name], "off" if on else "on", timeout=60)
    elif "action" in body:
        a = body["action"]
        if a == "mute":
            _run("amixer", "-q", "set", "Master", "toggle")
        elif a in ("toggle", "next", "prev") and shutil.which("mpc"):
            _run("mpc", "-q", a, timeout=5)
        elif a == "auto":
            _run(cli, "auto", "on")
        else:
            raise ValueError("acción")
    else:
        raise ValueError("orden")


class Server(ThreadingHTTPServer):
    """Servidor con un tope de conexiones: nadie de la red puede agotar el PC abriendo miles."""

    daemon_threads = True

    def __init__(self, address, handler):
        super().__init__(address, handler)
        self._slots = threading.BoundedSemaphore(MAX_CLIENTS)

    def process_request(self, request, client_address):
        """Atiende la conexión si queda sitio; si no, la cierra."""
        if not self._slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except BaseException:
            self._slots.release()   # no llegó a crearse el hilo que la libera
            raise

    def process_request_thread(self, request, client_address):
        """Libera el sitio al terminar, pase lo que pase."""
        try:
            super().process_request_thread(request, client_address)
        finally:
            self._slots.release()


class Handler(BaseHTTPRequestHandler):
    server_version = "AtlasRemote"
    sys_version = ""
    timeout = CLIENT_TIMEOUT_S

    def log_message(self, fmt, *args):  # sin registros: llevarían IPs de la red
        pass

    def _send(self, code: int, body: bytes, ctype: str):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy",
                         "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                         "connect-src 'self'; frame-ancestors 'none'")
        self.end_headers()
        self.wfile.write(body)

    def _json(self, code: int, obj):
        self._send(code, json.dumps(obj).encode(), "application/json")

    def _authorized(self) -> bool:
        want = _key()
        got = self.headers.get("X-Atlas-Key", "")
        if want and hmac.compare_digest(want.encode(), got.encode()):
            return True
        time.sleep(FAIL_DELAY_S)
        return False

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self._send(200, page(), "text/html; charset=utf-8")
        elif self.path != "/api/state":
            self._json(404, {"error": "no existe"})
        elif not self._authorized():
            self._json(403, {"error": "clave"})
        else:
            self._json(200, state())

    def do_POST(self):
        if self.path != "/api/do":
            self._json(404, {"error": "no existe"})
            return
        if not self._authorized():
            self._json(403, {"error": "clave"})
            return
        try:
            n = int(self.headers.get("Content-Length", "0"))
            if not 0 < n <= MAX_BODY:
                raise ValueError("tamaño")
            body = json.loads(self.rfile.read(n))
            if not isinstance(body, dict):
                raise ValueError("orden")
            do(body)
        except (ValueError, json.JSONDecodeError) as e:
            self._json(400, {"error": str(e)})
            return
        self._json(200, state())


def main(argv: list[str]) -> int:
    port = int(os.environ.get("ATLAS_REMOTE_PORT") or be.conf_get("remote.port", "8765") or 8765)
    if not _key():
        print(tr("Falta la clave: audio-profile remote on"), file=sys.stderr)
        return 1
    srv = Server(("0.0.0.0", port), Handler)
    print(tr("Atlas remote en el puerto {0}").format(port), flush=True)
    with contextlib.suppress(KeyboardInterrupt):
        srv.serve_forever()
    return 0
