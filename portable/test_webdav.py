"""Exercise the Linux client and its real HTTPS transport on loopback only."""
import base64
import http.server
import json
import os
import pathlib
import ssl
import subprocess
import sys
import tempfile
import threading

class Dav(http.server.BaseHTTPRequestHandler):
    value = b""
    writes = 0
    conflict = False
    redirected = False

    def reply(self, status, data=b"", **headers):
        self.send_response(status)
        for k, v in headers.items():
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if data:
            try:
                self.wfile.write(data)
            except (ConnectionError, ssl.SSLError):
                pass

    def authorized(self):
        return self.headers.get("Authorization") == "Basic " + base64.b64encode(b"test:demo:password").decode()

    def do_GET(self):
        if not self.authorized():
            self.reply(401)
        elif "/redirect/" in self.path:
            self.reply(302, Location="/other")
        elif "/too-large/" in self.path:
            self.reply(200, b"z" * 1048577)
        elif self.path != "/book/remote-desktop-v1.json":
            Dav.redirected = True
            self.reply(403)
        elif Dav.value:
            self.reply(200, Dav.value, ETag=f'"{Dav.writes}"')
        else:
            self.reply(404)

    def do_PUT(self):
        if not self.authorized():
            return self.reply(401)
        if Dav.value:
            if self.headers.get("If-Match") != f'"{Dav.writes}"':
                return self.reply(428)
            if not Dav.conflict:
                Dav.conflict = True
                Dav.writes += 1
                return self.reply(412)
        elif self.headers.get("If-None-Match") != "*":
            return self.reply(428)
        data = self.rfile.read(int(self.headers["Content-Length"]))
        assert len(json.loads(data)["contacts"]) == 1
        assert b"password" not in data
        Dav.value = data
        Dav.writes += 1
        self.reply(201 if Dav.writes == 1 else 204)

with tempfile.TemporaryDirectory() as folder:
    key = pathlib.Path(folder) / "key.pem"
    cert = pathlib.Path(folder) / "test.pem"
    subprocess.run(["openssl", "req", "-x509", "-nodes", "-days", "1",
                    "-newkey", "rsa:2048", "-keyout", key, "-out", cert,
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1"],
                   check=True, stderr=subprocess.PIPE)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(cert, key)
    with http.server.HTTPServer(("127.0.0.1", 0), Dav) as server:
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            subprocess.run([sys.argv[1], f"https://127.0.0.1:{server.server_port}/book"],
                           env=dict(os.environ, RD_TEST_CA_FILE=str(cert), NO_PROXY="127.0.0.1"),
                           check=True, timeout=30)
        finally:
            server.shutdown()
            worker.join()
    assert Dav.writes == 3 and Dav.conflict and not Dav.redirected
