#!/usr/bin/env python3
"""range_server.py PORT: a 100000-byte file (byte k is k % 251) served with Range, a misbehaviour per path:
good, star (size "*"), nocr (no Content-Range), two (two Content-Range lines), junk (trailing junk), badtotal (total at
the end), other (another part), short (body cut short), long (more body than the range), whole (200, whole file), longjunk (junk after 600 spaces), trailer
(Content-Range only as a chunked trailer)."""
import http.server
import re
import socketserver
import sys

SIZE = 100000
DATA = bytes(k % 251 for k in range(SIZE))


class H(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        mode = self.path.strip("/")
        m = re.match(r"bytes=(\d+)-(\d+)", self.headers.get("Range", ""))
        a, b = (int(m.group(1)), int(m.group(2))) if m else (0, SIZE - 1)
        b = min(b, SIZE - 1)
        if mode == "whole":
            self.send_response(200)
            self.send_header("Content-Length", str(SIZE))
            self.end_headers()
            self.wfile.write(DATA)
            return
        if mode == "trailer":  # chunked 206, its Content-Range only in a trailer
            body = DATA[a:b + 1]
            crlf = b"\r\n"
            head = [b"HTTP/1.1 206 Partial Content", b"Transfer-Encoding: chunked", b"Trailer: Content-Range",
                    b"Connection: close", b"", b""]
            self.wfile.write(crlf.join(head))
            self.wfile.write(b"%x" % len(body) + crlf + body + crlf + b"0" + crlf)
            self.wfile.write(b"Content-Range: bytes %d-%d/%d" % (a, b, SIZE) + crlf + crlf)
            return
        if mode == "other":
            a, b = a + 10, b + 10
        body = DATA[a:b + 1]
        cr = "bytes %d-%d/%d" % (a, b, SIZE)
        if mode == "star":
            cr = "bytes %d-%d/*" % (a, b)
        elif mode == "junk":
            cr += "xyz"
        elif mode == "longjunk":
            cr += " " * 600 + "xyz"
        elif mode == "badtotal":
            cr = "bytes %d-%d/%d" % (a, b, b)
        clen = len(body)
        if mode == "short":
            body = body[:len(body) // 2]
        elif mode == "long":
            body = body + b"\0" * 100
            clen = len(body)
        self.send_response(206)
        if mode != "nocr":
            self.send_header("Content-Range", cr)
        if mode == "two":
            self.send_header("Content-Range", "bytes 0-9/%d" % SIZE)
        self.send_header("Content-Length", str(clen))
        self.send_header("Connection", "close")
        self.end_headers()
        try:
            self.wfile.write(body)
        except OSError:
            pass


class S(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True
    allow_reuse_address = True


S(("127.0.0.1", int(sys.argv[1])), H).serve_forever()
