"""El icono de la bandeja abre la ventana en la pantalla actual, aunque arrancara antes que ella."""
import socket
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gui"))
from atlasaudio import session


class SessionEnvTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.run_dir = Path(tmp.name)

    def screen(self, name: str):
        s = socket.socket(socket.AF_UNIX)
        self.addCleanup(s.close)
        s.bind(str(self.run_dir / name))
        s.listen()

    def env(self, own: dict, systemd: dict) -> dict:
        with mock.patch.object(session, "_systemd_env", lambda: systemd):
            return session.graphical_env({"XDG_RUNTIME_DIR": str(self.run_dir), **own})

    def test_started_before_the_desktop(self):
        self.screen("wayland-1")
        env = self.env({}, {"WAYLAND_DISPLAY": "wayland-1", "DISPLAY": ":0"})
        self.assertEqual((env["WAYLAND_DISPLAY"], env["DISPLAY"]), ("wayland-1", ":0"))

    def test_desktop_changed_since_start(self):
        self.screen("wayland-0")
        env = self.env({"WAYLAND_DISPLAY": "wayland-1"}, {"WAYLAND_DISPLAY": "wayland-0"})
        self.assertEqual(env["WAYLAND_DISPLAY"], "wayland-0")

    def test_systemd_does_not_know_the_screen(self):
        self.screen("wayland-3")
        self.assertEqual(self.env({}, {})["WAYLAND_DISPLAY"], "wayland-3")

    def test_dead_screen_is_not_used(self):
        self.screen("wayland-1")
        env = self.env({"WAYLAND_DISPLAY": "wayland-0"}, {"WAYLAND_DISPLAY": "wayland-0"})
        self.assertEqual(env["WAYLAND_DISPLAY"], "wayland-1")

    def test_no_screen(self):
        self.assertNotIn("WAYLAND_DISPLAY", self.env({"WAYLAND_DISPLAY": "wayland-0"}, {}))


if __name__ == "__main__":
    unittest.main()
