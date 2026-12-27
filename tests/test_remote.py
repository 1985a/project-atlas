"""El control desde el móvil ante peticiones raras o malintencionadas (sin tocar el audio)."""
import json
import socket
import sys
import threading
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "gui"))
from atlasaudio import remote

KEY = "clave-de-prueba"


class RemoteTest(unittest.TestCase):
    def setUp(self):
        self.ran = []
        for name, value in (("_key", lambda: KEY), ("state", lambda: {"ok": True}), ("FAIL_DELAY_S", 0),
                            ("_run", lambda *cmd, **_kw: self.ran.append(cmd) or ""),
                            ("_cli_json", lambda *_a: {}), ("_profiles", lambda: [{"id": "music", "name": "x"}])):
            patch = mock.patch.object(remote, name, value)
            patch.start()
            self.addCleanup(patch.stop)

    def serve(self):
        srv = remote.Server(("127.0.0.1", 0), remote.Handler)
        threading.Thread(target=srv.serve_forever, kwargs={"poll_interval": 0.02}, daemon=True).start()
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        return srv.server_address

    def post(self, address, body: bytes, key=KEY) -> int:
        with socket.create_connection(address, timeout=5) as c:
            c.sendall(f"POST /api/do HTTP/1.1\r\nX-Atlas-Key: {key}\r\nContent-Length: {len(body)}\r\n\r\n".encode()
                      + body)
            return int(c.makefile("rb").readline().split()[1])

    def test_rejects_bad_orders_without_running_anything(self):
        address = self.serve()
        for body in ({"profile": "x;id"}, {"profile": "--help"}, {"profile": "../music"}, {"output": "$(id)"},
                     {"volume": True}, {"volume": 101}, {"volume": "50"}, {"toggle": []}, {"toggle": "remote"},
                     {"action": {}}, {"otra": 1}, []):
            self.assertEqual(self.post(address, json.dumps(body).encode()), 400, body)
        self.assertEqual(self.post(address, b'{"volume": NaN}'), 400)
        self.assertEqual(self.post(address, b"no es json"), 400)
        self.assertEqual(self.ran, [])

    def test_needs_the_key(self):
        address = self.serve()
        self.assertEqual(self.post(address, b'{"volume": 5}', key="otra"), 403)
        self.assertEqual(self.ran, [])
        self.assertEqual(self.post(address, b'{"volume": 5}'), 200)
        self.assertEqual(self.ran, [("amixer", "-q", "set", "Master", "5%")])

    def test_silent_connections_are_limited_and_dropped(self):
        with mock.patch.object(remote.Handler, "timeout", 0.5):
            address = self.serve()
            before = threading.active_count()
            clients = [socket.create_connection(address, timeout=5) for _ in range(60)]
            for c in clients:
                self.addCleanup(c.close)
                with self.subTest():
                    self.assertEqual(c.recv(1), b"")   # el servidor la cierra: por el tope o por callada
                self.assertLessEqual(threading.active_count() - before, remote.MAX_CLIENTS)
            self.assertEqual(self.post(address, b'{"volume": 5}'), 200)   # y sigue atendiendo


if __name__ == "__main__":
    unittest.main()
