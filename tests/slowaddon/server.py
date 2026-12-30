import sys, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
class H(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *a): pass
    def do_GET(self):
        who = self.path.split('/')[1]
        if who == 'hang':
            time.sleep(8); self.close_connection = True; return
        time.sleep(1 if who == 'late' else 0.02)
        b = b'{"metas":[]}'
        self.send_response(200); self.send_header('Content-Length', str(len(b))); self.end_headers(); self.wfile.write(b)
class S(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 64
S(('127.0.0.1', int(sys.argv[1])), H).serve_forever()
