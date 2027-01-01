"""Small two-player matchmaking service for AGR games on a trusted LAN."""
import argparse
import json
import re
import secrets
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

PATH = re.compile(r"/tickets/([0-9a-f]{32})")


class Lobby:
    def __init__(self, clock=time.monotonic, capacity=4096):
        self.clock = clock
        self.capacity = capacity
        self.tickets = {}

    def request(self, method, path, ip, data=None):
        now = self.clock()
        self.tickets = {k: t for k, t in self.tickets.items() if t["until"] > now}
        if method == "POST" and path == "/tickets":
            queue = data.get("queue")
            if not isinstance(queue, str) or not re.fullmatch(r"[a-zA-Z0-9_-]{1,48}", queue):
                return 400, {"error": "invalid queue"}
            if len(self.tickets) >= self.capacity:
                return 503, {"error": "queue full"}
            token = secrets.token_hex(16)
            view = dict(status="waiting", ticket=token)
            current = dict(until=now + 10, ip=ip, queue=queue, view=view)
            for key, other in self.tickets.items():
                if other["queue"] != queue or other["view"]["status"] != "waiting":
                    continue
                match = secrets.token_hex(16)
                # The older player opens a password-protected AGR host. Reveal only
                # its observed address, and only to its assigned opponent.
                other["view"].update(status="host", match=match)
                other.update(partner=token, until=now + 20)
                current.update(partner=key, until=now + 20)
                view.update(status="starting", match=match)
                break
            self.tickets[token] = current
            return 201, view
        found = PATH.fullmatch(path)
        key = found and found[1]
        ticket = self.tickets.get(key)
        if not ticket or ticket["ip"] != ip:
            return 404, {"error": "unknown or expired ticket"}
        view = ticket["view"]
        other = self.tickets.get(ticket.get("partner"))
        if method == "GET":
            if view["status"] == "waiting":
                ticket["until"] = now + 10
            return 200, view
        if method == "DELETE":
            if other and other["view"]["status"] in ("starting", "host"):
                other["view"]["status"] = "cancelled"
            del self.tickets[key]
            return 200, {"status": "cancelled"}
        port = data.get("port")
        if type(port) is not int or not 1 <= port <= 65535:
            return 400, {"error": "invalid port"}
        if not other or view["status"] != "host" or other["view"]["status"] != "starting":
            return 409, {"error": "no pending match"}
        other["view"].update(status="join", address=ip, port=port)
        view["status"] = "ready"
        return 200, view


class Handler(BaseHTTPRequestHandler):
    # Keep ticket credentials out of access logs.
    def log_request(self, *args):
        pass

    def setup(self):
        super().setup()
        self.connection.settimeout(3)

    def serve_request(self):
        try:
            data = {}
            if self.command == "POST":
                length = int(self.headers.get("Content-Length", "0"))
                if not 0 < length <= 2048:
                    raise ValueError()
                data = json.loads(self.rfile.read(length))
                if not isinstance(data, dict):
                    raise ValueError()
            status, response = self.server.lobby.request(self.command, self.path, self.client_address[0], data)
        except (ValueError, RecursionError):
            status, response = 400, {"error": "invalid body"}
        payload = json.dumps(response).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(payload)

    do_GET = do_POST = do_DELETE = serve_request


def server(bind="127.0.0.1", port=8085):
    httpd = HTTPServer((bind, port), Handler)
    httpd.lobby = Lobby()
    return httpd


if __name__ == "__main__":
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("--bind", default="127.0.0.1")
    options.add_argument("--port", type=int, default=8085)
    args = options.parse_args()
    with server(args.bind, args.port) as httpd:
        print("AGR matchmaker running on", httpd.server_address, flush=True)
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            pass
