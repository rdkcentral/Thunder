#!/usr/bin/env python3

import gzip
import http.client
import json
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from urllib.parse import urljoin, urlsplit


THUNDER = sys.argv.pop(1)


class WebServerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = tempfile.TemporaryDirectory(prefix="thunder-webserver-")
        cls.addClassCleanup(temporary.cleanup)
        root = Path(temporary.name)
        ui = root / "data" / "Controller" / "UI"
        (ui / "nested").mkdir(parents=True)
        cls.html = b'<!doctype html><script src="bundle.js"></script>'
        cls.script = b'document.body.textContent = "Thunder UI loaded";'
        (ui / "index.html").write_bytes(cls.html)
        (ui / "nested" / "index.html").write_bytes(cls.html)
        (ui / "bundle.js").write_bytes(cls.script)
        (ui / "bundle.js.gz").write_bytes(gzip.compress(cls.script))

        with socket.socket() as listener:
            listener.bind(("127.0.0.1", 0))
            cls.port = listener.getsockname()[1]

        config = {
            "port": cls.port,
            "binding": "127.0.0.1",
            "ipv6": False,
            "persistentpath": str(root / "persistent"),
            "volatilepath": str(root / "volatile"),
            "datapath": str(root / "data"),
            "communicator": str(root / "communicator"),
            "redirect": "/Service/Controller/UI",
            "plugins": [{"callsign": "Controller"}],
        }
        config_path = root / "config.json"
        config_path.write_text(json.dumps(config), encoding="utf-8")
        cls.log = (root / "thunder.log").open("w+")
        cls.addClassCleanup(cls.log.close)
        cls.process = subprocess.Popen(
            [THUNDER, "-c", str(config_path)],
            stdin=subprocess.PIPE,
            stdout=cls.log,
            stderr=subprocess.STDOUT,
        )
        cls.addClassCleanup(cls.process.stdin.close)
        cls.addClassCleanup(cls.stop_server)
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline and cls.process.poll() is None:
            with socket.socket() as connection:
                connection.settimeout(0.1)
                if connection.connect_ex(("127.0.0.1", cls.port)) == 0:
                    return
            time.sleep(0.05)
        cls.log.seek(0)
        raise AssertionError("Thunder failed to start:\n" + cls.log.read())

    @classmethod
    def stop_server(cls):
        try:
            cls.process.communicate(input=b"Q\n", timeout=10)
        except subprocess.TimeoutExpired:
            cls.process.kill()
            cls.process.communicate(timeout=5)
            cls.log.seek(0)
            raise AssertionError("Thunder shutdown timed out:\n" + cls.log.read())
        if cls.process.returncode != 0:
            cls.log.seek(0)
            raise AssertionError(
                f"Thunder exited with status {cls.process.returncode}:\n" + cls.log.read()
            )

    def get(self, path):
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=5)
        self.addCleanup(connection.close)
        connection.request("GET", path)
        response = connection.getresponse()
        return response.status, dict(response.getheaders()), response.read()

    def test_slashless_web_root_redirects_and_relative_script_loads(self):
        for query in ("", "?", "?ip=192.0.2.1&port=9998&token=a%2Fb"):
            with self.subTest(query=query):
                status, headers, body = self.get("/Service/Controller/UI" + query)
                self.assertEqual(status, 301)
                self.assertEqual(headers["Location"], "/Service/Controller/UI/" + query)
                self.assertEqual(body, b"")
                document_url = urljoin(
                    f"http://127.0.0.1:{self.port}/Service/Controller/UI" + query,
                    headers["Location"],
                )
                document = urlsplit(document_url)
                status, headers, body = self.get(document.path + query)
                self.assertEqual(status, 200)
                self.assertEqual(body, self.html)
                script_url = urlsplit(urljoin(document_url, "bundle.js"))
                self.assertEqual(script_url.path, "/Service/Controller/UI/bundle.js")
                status, headers, body = self.get(script_url.path)
                self.assertEqual(status, 200)
                self.assertEqual(headers["Content-Type"], "application/javascript")
                self.assertEqual(body, self.script)

    def test_canonical_urls_serve_index_without_redirect(self):
        for suffix in ("/", "/index.html", "/nested/"):
            with self.subTest(suffix=suffix):
                status, headers, body = self.get("/Service/Controller/UI" + suffix)
                self.assertEqual(status, 200)
                self.assertNotIn("Location", headers)
                self.assertEqual(headers["Content-Type"], "text/html")
                self.assertEqual(body, self.html)

    def test_compressed_script_preserves_mime_type_and_encoding(self):
        status, headers, body = self.get("/Service/Controller/UI/bundle.js.gz")
        self.assertEqual(status, 200)
        self.assertEqual(headers["Content-Type"], "application/javascript")
        self.assertEqual(headers["Content-Encoding"].lower(), "gzip")
        self.assertEqual(gzip.decompress(body), self.script)

    def test_web_root_requires_complete_segment(self):
        for suffix in ("/U", "/UIextra", "/UI.js"):
            with self.subTest(suffix=suffix):
                status, headers, body = self.get("/Service/Controller" + suffix)
                self.assertNotEqual(status, 200)
                self.assertNotEqual(headers.get("Content-Type"), "text/html")
                self.assertNotIn("Location", headers)
                self.assertNotEqual(body, self.html)

    def test_daemon_root_redirect_chain(self):
        status, headers, body = self.get("/")
        self.assertEqual(status, 301)
        target = urlsplit(headers["Location"])
        self.assertEqual(target.path, "/Service/Controller/UI")
        status, headers, body = self.get(target.path + "?" + target.query)
        self.assertEqual(status, 301)
        self.assertEqual(headers["Location"], target.path + "/?" + target.query)


if __name__ == "__main__":
    unittest.main()
