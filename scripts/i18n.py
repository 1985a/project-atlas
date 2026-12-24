#!/usr/bin/env python3
"""Catálogo de idiomas de Atlas (i18n/<idioma>.json).

Los textos se marcan en el código: _("…") en C y tr("…") en Python (la
ventana, la bandeja y el control desde el móvil); además el nombre y la
descripción de los perfiles de fábrica (profiles/*/profile.conf). Este script los saca y
comprueba el catálogo:

  scripts/i18n.py check [en]     falla si falta alguna traducción o si una
                                 traducción no conserva los %s / {0} del original
  scripts/i18n.py missing [en]   imprime en JSON las frases sin traducir
  scripts/i18n.py merge archivo  añade al catálogo las traducciones de archivo (JSON)
  scripts/i18n.py stats [en]     cuántas frases hay y cuántas sobran

Usa solo la biblioteca estándar.
"""
import ast
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
C_DIRS = [ROOT / "src"]
PY_DIRS = [ROOT / "gui" / "atlasaudio"]

# _( "a" "b" ) o N_( … ): uno o varios literales seguidos, con espacios y saltos
C_CALL = re.compile(r'\bN?_\(\s*((?:"(?:[^"\\\n]|\\.)*"\s*)+)\)')
C_LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
C_FMT = re.compile(r"%(?:%|[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:hh|h|ll|l|z|j|t|L)?[diouxXeEfgGcsp])")
PY_FMT = re.compile(r"\{[^{}]*\}")


def c_unescape(body: str) -> str:
    out, i = [], 0
    simple = {"n": "\n", "t": "\t", "r": "\r", '"': '"', "\\": "\\", "'": "'", "a": "\a", "0": "\0"}
    raw = body.encode("utf-8")
    buf = bytearray()
    while i < len(raw):
        ch = raw[i]
        if ch == 0x5C and i + 1 < len(raw):   # barra invertida
            n = chr(raw[i + 1])
            if n in "01234567":
                j = i + 1
                while j < len(raw) and j < i + 4 and chr(raw[j]) in "01234567":
                    j += 1
                buf.append(int(raw[i + 1:j], 8) & 0xFF)
                i = j
                continue
            if n == "x":
                j = i + 2
                while j < len(raw) and chr(raw[j]) in "0123456789abcdefABCDEF":
                    j += 1
                buf.append(int(raw[i + 2:j], 16) & 0xFF)
                i = j
                continue
            buf.extend(simple.get(n, n).encode("utf-8"))
            i += 2
            continue
        buf.append(ch)
        i += 1
    out.append(buf.decode("utf-8", errors="replace"))
    return "".join(out)


def strip_c_comments(text: str) -> str:
    """Quita comentarios sin tocar los literales (para no sacar _() de un comentario)."""
    out, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
        elif text.startswith("//", i):
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            out.append(" " * 0)
            i = n if j < 0 else j + 2
        else:
            out.append(c)
            i += 1
    return "".join(out)


def c_strings():
    found = {}
    for d in C_DIRS:
        for f in sorted(d.rglob("*.c")):
            text = strip_c_comments(f.read_text(encoding="utf-8"))
            for m in C_CALL.finditer(text):
                s = "".join(c_unescape(x) for x in C_LIT.findall(m.group(1)))
                if s.strip():
                    found.setdefault(s, f"{f.relative_to(ROOT)}")
    return found


def py_strings():
    found = {}
    for d in PY_DIRS:
        for f in sorted(d.rglob("*.py")):
            tree = ast.parse(f.read_text(encoding="utf-8"), str(f))
            for node in ast.walk(tree):
                if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id in ("tr", "N_")
                        and node.args and isinstance(node.args[0], ast.Constant)
                        and isinstance(node.args[0].value, str) and node.args[0].value.strip()):
                    found.setdefault(node.args[0].value, f"{f.relative_to(ROOT)}:{node.lineno}")
    return found


def data_strings():
    """Nombre y descripción de los perfiles de fábrica (la CLI los traduce al cargarlos)."""
    found = {}
    for f in sorted((ROOT / "profiles").glob("*/profile.conf")):
        for n, line in enumerate(f.read_text(encoding="utf-8").splitlines(), 1):
            key, sep, value = line.partition("=")
            if sep and key.strip() in ("name", "description") and value.strip():
                found.setdefault(value, f"{f.relative_to(ROOT)}:{n}")
    return found


def load(lang):
    path = ROOT / "i18n" / f"{lang}.json"
    return path, (json.loads(path.read_text(encoding="utf-8")) if path.exists() else {})


def problems(lang):
    _, cat = load(lang)
    c, py, data = c_strings(), py_strings(), data_strings()
    missing, bad = [], []
    for src, where, fmt in [(c, "C", C_FMT), (py, "Python", PY_FMT), (data, "C", C_FMT)]:
        for s, loc in src.items():
            t = cat.get(s)
            if not t:
                missing.append((s, loc))
                continue
            a, b = fmt.findall(s), fmt.findall(t)
            if (a != b) if where == "C" else (sorted(a) != sorted(b)):
                bad.append((s, t, loc))
    return missing, bad, set(c) | set(py) | set(data), cat


def main(argv):
    cmd = argv[1] if len(argv) > 1 else "check"
    lang = argv[2] if len(argv) > 2 and cmd != "merge" else "en"
    if cmd == "merge":
        path, cat = load("en")
        new = json.loads(Path(argv[2]).read_text(encoding="utf-8"))
        cat.update({k: v for k, v in new.items() if isinstance(v, str) and v})
        path.write_text(json.dumps(dict(sorted(cat.items())), ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
        print(f"{len(new)} añadidas, {len(cat)} en total")
        return 0
    missing, bad, used, cat = problems(lang)
    if cmd == "missing":
        print(json.dumps({s: "" for s, _ in missing}, ensure_ascii=False, indent=1))
        return 0
    if cmd == "stats":
        print(f"marcadas: {len(used)}  traducidas: {len(used) - len(missing)}  sin traducir: {len(missing)}  "
              f"sobran en el catálogo: {len(set(cat) - used)}")
        return 0
    for s, loc in missing[:40]:
        print(f"sin traducir ({loc}): {s!r}")
    for s, t, loc in bad[:40]:
        print(f"formato distinto ({loc}): {s!r} → {t!r}")
    if missing or bad:
        print(f"i18n: {len(missing)} sin traducir, {len(bad)} con formato distinto")
        return 1
    print(f"i18n: {len(used)} frases, todas traducidas")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
