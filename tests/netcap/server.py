#!/usr/bin/env python3
"""server.py PORT: /small sends 1 MB, /big 40 MB, /bomb 40 MB of zeros as a gzip answer a few KB long, /ok "ok"
(tests/netcap/run.sh: how much of an answer net.c keeps in memory)."""
import gzip
import http.server
import socketserver
import sys

MB = 1 << 20
BOMB = gzip.compress(bytes(40 * MB))


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        enc = None
        if self.path == "/small":
            n = MB
        elif self.path == "/big":
            n = 40 * MB
        elif self.path == "/bomb":
            n = len(BOMB)
            enc = "gzip"
        else:
            n = 2
        self.send_response(200)
        self.send_header("Content-Length", str(n))
        if enc:
            self.send_header("Content-Encoding", enc)
        self.end_headers()
        try:
            if enc:
                self.wfile.write(BOMB)
            else:
                chunk = b"x" * min(n, MB)
                left = n
                while left > 0:
                    k = min(left, len(chunk))
                    self.wfile.write(chunk[:k])
                    left -= k
        except OSError:
            pass


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


S(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
