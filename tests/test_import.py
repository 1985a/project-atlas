"""«settings import» con archivos malintencionados: nada puede salir de las dos carpetas de Atlas."""
import io
import os
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path

CLI = Path(__file__).resolve().parent.parent / "audio-profile"
CONFIG = ".config/audio-profile"


class ImportTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="atlas-import-")
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.config = self.home / CONFIG
        self.config.mkdir(parents=True)
        (self.config / "atlas.conf").write_text("ui.language=es\n")
        (self.config / "remote.key").write_text("MIA")
        (self.home / ".bashrc").write_text("mío")

    def cli(self, *args) -> int:
        # carpeta personal de mentira y sin sesión de audio: no toca nada del usuario
        env = {"HOME": str(self.home), "PATH": os.environ["PATH"], "XDG_RUNTIME_DIR": str(self.home)}
        return subprocess.run([CLI, "settings", *args], env=env, cwd=self.home, capture_output=True,
                              stdin=subprocess.DEVNULL, timeout=30, check=False).returncode

    def archive(self, *members, name="a.tgz") -> str:
        """Crea un .tar.gz; cada miembro es (ruta, contenido) o (ruta, tipo, destino)."""
        with tarfile.open(self.home / name, "w:gz") as tar:
            for path, *rest in members:
                info = tarfile.TarInfo(path)
                if len(rest) == 2:
                    info.type, info.linkname = rest
                    tar.addfile(info)
                else:
                    info.size = len(rest[0])
                    tar.addfile(info, io.BytesIO(rest[0]))
        return name

    def test_links_are_rejected(self):
        for kind, target in ((tarfile.SYMTYPE, "../.."), (tarfile.SYMTYPE, "/etc"), (tarfile.LNKTYPE, ".bashrc"),
                             (tarfile.FIFOTYPE, "")):
            self.assertNotEqual(self.cli("import", self.archive((f"{CONFIG}/d", kind, target))), 0)
            self.assertFalse(os.path.lexists(self.config / "d"))
        self.cli("import", self.archive((f"{CONFIG}/d/.bashrc", b"MAL")))
        self.assertEqual((self.home / ".bashrc").read_text(), "mío")

    def test_paths_outside_are_rejected(self):
        for path in (f"{CONFIG}/../../.bashrc", ".bashrc", f"{CONFIG}/a\n.bashrc"):
            self.assertNotEqual(self.cli("import", self.archive((path, b"MAL"))), 0)
        self.assertEqual((self.home / ".bashrc").read_text(), "mío")

    def test_phone_key_is_never_imported(self):
        self.assertEqual(self.cli("import", self.archive((f"{CONFIG}/remote.key", b"SUYA"),
                                                         (f"{CONFIG}/auto.rules", b"# x\n"))), 0)
        self.assertEqual((self.config / "remote.key").read_text(), "MIA")
        self.assertTrue((self.config / "auto.rules").exists())

    def test_round_trip_with_links_and_colon_in_the_name(self):
        (self.home / "mis-reglas").write_text("# mías\n")
        (self.config / "auto.rules").symlink_to(self.home / "mis-reglas")
        self.assertEqual(self.cli("export", "copia 10:30.tgz"), 0)
        (self.config / "auto.rules").unlink()
        self.assertEqual(self.cli("import", "copia 10:30.tgz"), 0)
        self.assertEqual((self.config / "auto.rules").read_text(), "# mías\n")


if __name__ == "__main__":
    unittest.main()
