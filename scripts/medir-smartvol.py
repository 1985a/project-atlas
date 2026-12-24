#!/usr/bin/env python3
"""Mide la curva del Smart Volume por software (LSP, como en EasyEffects) sin tocar el audio real.

Necesita lsp-plugins-lv2 y, en <dir>, pasos.f32: ruido rosa estéreo f32 48 kHz en escalones
de 3 s a -70 -60 -50 -40 -30 -20 -10 -3 dBFS (se genera con --generar).

Cadena: subida (modo Boosting) -> bajada (Downward) -> limitador, dentro de un filter-chain
de PipeWire en un proceso aparte que sale a un null-sink propio. Uso:
  medir-smartvol.py <dir> [--generar | T_dB B_dB R_down ...] T_dB B_dB R_down [knee_dB] [att_ms] [rel_ms] [ceiling_dB]
"""
import json, math, os, random, signal, struct, subprocess, sys, time

d = os.path.abspath(sys.argv[1])
if len(sys.argv) > 2 and sys.argv[2] == "--generar":
    random.seed(1)
    b, pk = [0.0] * 7, []
    for _ in range(48000 * 3):   # ruido rosa (Voss-McCartney, filtro de Paul Kellet)
        w = random.gauss(0, 1)
        b[0] = 0.99886 * b[0] + w * 0.0555179
        b[1] = 0.99332 * b[1] + w * 0.0750759
        b[2] = 0.96900 * b[2] + w * 0.1538520
        b[3] = 0.86650 * b[3] + w * 0.3104856
        b[4] = 0.55000 * b[4] + w * 0.5329522
        b[5] = -0.7616 * b[5] - w * 0.0168980
        pk.append(sum(b[:6]) + b[6] + w * 0.5362)
        b[6] = w * 0.115926
    rms = math.sqrt(sum(x * x for x in pk) / len(pk))
    with open(os.path.join(d, "pasos.f32"), "wb") as f:
        for lv in (-70, -60, -50, -40, -30, -20, -10, -3):
            g = 10 ** (lv / 20) / rms
            f.write(b"".join(struct.pack("<ff", v, v) for v in (max(-1.0, min(1.0, x * g)) for x in pk)))
    sys.exit(0)
T, B, R = float(sys.argv[2]), float(sys.argv[3]), float(sys.argv[4])
knee = float(sys.argv[5]) if len(sys.argv) > 5 else -6
att = float(sys.argv[6]) if len(sys.argv) > 6 else 20
rel = float(sys.argv[7]) if len(sys.argv) > 7 else 300
ceil = float(sys.argv[8]) if len(sys.argv) > 8 else -1
lin = lambda db: 10 ** (db / 20)
LEVELS = [-70, -60, -50, -40, -30, -20, -10, -3]
URI = "http://lsp-plug.in/plugins/lv2/compressor_stereo"
LIM = "http://lsp-plug.in/plugins/lv2/limiter_stereo"


def comp(name, ctl):
    c = " ".join(f"{k} = {v}" for k, v in ctl.items())
    return f'{{ type = lv2 plugin = "{URI}" name = {name} control = {{ {c} }} }}'


up = comp("up", {"cm": 2, "al": lin(T), "cr": 4, "kn": lin(knee), "bsa": lin(B), "at": att, "rt": rel,
                 "scm": 1, "scr": 10, "mk": 1})
down = comp("down", {"cm": 0, "al": lin(T), "cr": R, "kn": lin(knee), "at": att, "rt": rel, "scm": 1, "scr": 10,
                     "mk": 1})
lim = f'{{ type = lv2 plugin = "{LIM}" name = lim control = {{ th = {lin(ceil)} }} }}'
conf = f"""
context.modules = [
 {{ name = libpipewire-module-rt flags = [ ifexists nofail ] }}
 {{ name = libpipewire-module-protocol-native }}
 {{ name = libpipewire-module-client-node }}
 {{ name = libpipewire-module-adapter }}
 {{ name = libpipewire-module-filter-chain args = {{
    node.description = "Atlas SV prueba"
    filter.graph = {{
      nodes = [ {up} {down} {lim} ]
      links = [ {{ output = "up:out_l" input = "down:in_l" }} {{ output = "up:out_r" input = "down:in_r" }}
                {{ output = "down:out_l" input = "lim:in_l" }} {{ output = "down:out_r" input = "lim:in_r" }} ]
      inputs = [ "up:in_l" "up:in_r" ] outputs = [ "lim:out_l" "lim:out_r" ]
    }}
    audio.channels = 2 audio.position = [ FL FR ]
    capture.props = {{ node.name = atlas_sv_in media.class = Audio/Sink node.passive = true }}
    playback.props = {{ node.name = atlas_sv_play target.object = atlas_sv_out node.dont-reconnect = true
                       node.dont-move = true node.passive = true }}
 }} }}
]
"""
cf = os.path.join(d, "sv.conf")
open(cf, "w").write(conf)
mod = subprocess.run(["pactl", "load-module", "module-null-sink", "sink_name=atlas_sv_out"],
                     capture_output=True, text=True).stdout.strip()
fc = subprocess.Popen(["pipewire", "-c", cf], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
try:
    time.sleep(1.5)
    rec = subprocess.Popen(["pw-record", "--target", "atlas_sv_out", "--format", "f32", "--rate", "48000",
                            "--channels", "2", "--raw", "-P", "{ stream.capture.sink = true node.passive = true }",
                            os.path.join(d, "out.f32")], stderr=subprocess.DEVNULL)
    time.sleep(0.5)
    subprocess.run(["pw-play", "--target", "atlas_sv_in", "--format", "f32", "--rate", "48000", "--channels", "2",
                    "--raw", os.path.join(d, "pasos.f32")], check=True)
    time.sleep(0.8)
    rec.send_signal(signal.SIGINT)
    rec.wait()
finally:
    fc.terminate()
    fc.wait()
    if mod:
        subprocess.run(["pactl", "unload-module", mod])
raw = open(os.path.join(d, "out.f32"), "rb").read()
x = struct.unpack(f"<{len(raw) // 4}f", raw)[0::2]
# alinear: primer punto con señal
start = next((i for i, v in enumerate(x) if abs(v) > 1e-6), 0)
sr, seg = 48000, 48000 * 3
res = []
for k, L in enumerate(LEVELS):
    a = start + k * seg + 2 * sr          # último segundo de cada tramo
    w = x[a:a + sr]
    r = math.sqrt(sum(v * v for v in w) / max(1, len(w)))
    res.append((L, 20 * math.log10(r) if r > 0 else -200))
print(json.dumps({"T": T, "B": B, "R": R, "knee": knee}),
      " ".join(f"{L}->{o:.1f}" for L, o in res))
if fc.returncode not in (0, -15) and fc.stderr:
    sys.stderr.write(fc.stderr.read().decode()[-800:])
