"""Serves a published page with the headers threads need (COOP, COEP) and writes the lines the page posts to a log
(and its picture to shot.png in the folder).
Usage: python serve.py <folder> <port> <log file>"""
import http.server
import os
import sys

folder, port, log = os.path.abspath(sys.argv[1]), int(sys.argv[2]), os.path.abspath(sys.argv[3])
open(log, "w").close()


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args):
        super().__init__(*args, directory=folder)

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def do_POST(self):
        data = self.rfile.read(int(self.headers["Content-Length"]))
        if self.path == "/shot":
            with open(os.path.join(folder, "shot.png"), "wb") as out:
                out.write(data)
        else:
            with open(log, "a", encoding="utf-8") as out:
                out.write(data.decode("utf-8", "replace") + "\n")
        self.send_response(204)
        self.end_headers()

    def log_message(self, *args):
        pass


http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
