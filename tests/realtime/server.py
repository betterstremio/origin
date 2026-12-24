#!/usr/bin/env python3
"""server.py PORT: a stand-in for Supabase Realtime on 127.0.0.1 (plain ws://, standard library only). It checks the Upgrade
request, answers Phoenix's phx_join and heartbeat, sends presence_state, echoes every broadcast the client sends back as an
"echo" broadcast (so the C side sees what an independent reader made of its masked frames) and acts on a broadcast named
"cmd": ping, frag (one big message in three frames, with a ping inside), close (a close frame), drop (the socket is cut).
What it saw goes to stdout, one line each, for tests/realtime/run.sh to check. It is written from the protocol, not from
a capture: it proves the client speaks WebSocket and Phoenix as described, not that Nuvio's server accepts it."""
import base64
import hashlib
import json
import socket
import struct
import sys
import threading
from urllib.parse import urlparse, parse_qs

PORT = int(sys.argv[1])
GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
lock = threading.Lock()
conns = 0


def log(*a):
    with lock:
        print(*a, flush=True)


def recv_exact(c, n):
    b = b""
    while len(b) < n:
        d = c.recv(n - len(b))
        if not d:
            raise EOFError
        b += d
    return b


def read_frame(c):
    h = recv_exact(c, 2)
    fin, op, masked, n = h[0] >> 7, h[0] & 15, h[1] >> 7, h[1] & 127
    if n == 126:
        n = struct.unpack(">H", recv_exact(c, 2))[0]
    elif n == 127:
        n = struct.unpack(">Q", recv_exact(c, 8))[0]
    if not masked:
        log("unmasked frame from the client")
    mask = recv_exact(c, 4) if masked else b"\0\0\0\0"
    data = bytes(b ^ mask[i % 4] for i, b in enumerate(recv_exact(c, n)))
    return fin, op, data


def frame(op, data=b"", fin=1):
    h = bytes([(fin << 7) | op])
    n = len(data)
    if n < 126:
        h += bytes([n])
    elif n < 65536:
        h += bytes([126]) + struct.pack(">H", n)
    else:
        h += bytes([127]) + struct.pack(">Q", n)
    return h + data


def send_json(c, topic, event, payload, ref=None, join_ref=None):
    m = {"topic": topic, "event": event, "payload": payload, "ref": ref}
    if join_ref:
        m["join_ref"] = join_ref
    c.sendall(frame(1, json.dumps(m).encode()))


def serve(c):
    global conns
    buf = b""
    while b"\r\n\r\n" not in buf:
        d = c.recv(4096)
        if not d:
            return  # (the script's probe for the port: it sends nothing)
        buf += d
    with lock:
        conns += 1
        mine = conns
    head = buf.split(b"\r\n\r\n")[0].decode()
    lines = head.split("\r\n")
    method, target, _ = lines[0].split(" ")
    hdr = {l.split(":", 1)[0].strip().lower(): l.split(":", 1)[1].strip() for l in lines[1:]}
    q = parse_qs(urlparse(target).query)
    ok = (method == "GET" and urlparse(target).path == "/realtime/v1/websocket" and q.get("apikey") == ["testkey"]
          and q.get("vsn") == ["1.0.0"] and hdr.get("upgrade", "").lower() == "websocket"
          and hdr.get("sec-websocket-version") == "13" and "authorization" not in hdr)
    log("connection", mine, "request ok" if ok else "request BAD " + lines[0])
    if not ok:
        c.sendall(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n")
        return
    acc = base64.b64encode(hashlib.sha1((hdr["sec-websocket-key"] + GUID).encode()).digest()).decode()
    c.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
    topic = None
    try:
        while True:
            fin, op, data = read_frame(c)
            if op == 8:
                log("connection", mine, "close frame", struct.unpack(">H", data[:2])[0] if len(data) >= 2 else 0)
                c.sendall(frame(8, data[:2]))
                return
            if op == 10:
                log("connection", mine, "pong", data.decode())
                continue
            if op != 1 or not fin:
                continue
            m = json.loads(data)
            ev, ref = m["event"], m.get("ref")
            if m["topic"] == "phoenix" and ev == "heartbeat":
                log("connection", mine, "heartbeat")
                send_json(c, "phoenix", "phx_reply", {"status": "ok", "response": {}}, ref)
            elif ev == "phx_join":
                topic = m["topic"]
                cfg = m["payload"]["config"]
                log("connection", mine, "join", topic, "token", m["payload"].get("access_token") == "tok-test", "private",
                    cfg["private"], "key", cfg["presence"]["key"])
                send_json(c, topic, "phx_reply", {"status": "ok", "response": {"postgres_changes": []}}, ref, m.get("join_ref"))
                send_json(c, topic, "presence_state", {"m2": {"metas": [{"phx_ref": "r1", "member_id": "m2", "status": "ready"}]}})
            elif ev == "phx_leave":
                log("connection", mine, "leave")
                send_json(c, topic, "phx_close", {}, ref, m.get("join_ref"))
            elif ev == "access_token":
                log("connection", mine, "access_token", m["payload"]["access_token"] == "tok-test2")
            elif ev == "presence":
                log("connection", mine, "track", json.dumps(m["payload"]["payload"], sort_keys=True))
            elif ev == "broadcast":
                b = m["payload"]
                if b["event"] == "cmd":
                    do = b["payload"]["do"]
                    if do == "ping":
                        c.sendall(frame(9, b"hello"))
                    elif do == "frag":
                        big = json.dumps({"topic": topic, "event": "broadcast", "ref": None, "payload": {
                            "type": "broadcast", "event": "big", "payload": {"text": "z" * 40000}}}).encode()
                        a, b2, c3 = big[:100], big[100:30000], big[30000:]
                        c.sendall(frame(1, a, 0) + frame(9, b"mid") + frame(0, b2, 0) + frame(0, c3, 1))
                    elif do == "close":
                        c.sendall(frame(8, struct.pack(">H", 1001)))
                    elif do == "drop":
                        c.shutdown(socket.SHUT_RDWR)
                        return
                    continue
                send_json(c, topic, "broadcast", {"type": "broadcast", "event": "echo", "payload": {"got": b["payload"], "as": b["event"]}})
    except (EOFError, OSError):
        log("connection", mine, "gone")
    finally:
        c.close()


s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("127.0.0.1", PORT))
s.listen(8)
while True:
    c, _ = s.accept()
    threading.Thread(target=serve, args=(c,), daemon=True).start()
