"""Print a loopback URL to pass as the optional argument to Smoke.m."""

from http.server import BaseHTTPRequestHandler, HTTPServer


class ResponseHandler(BaseHTTPRequestHandler):
    asset_requests = 0

    def do_GET(self):
        if self.path == "/encoding-fixture":
            body = "<title>café</title>".encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=windows-1252")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/reload-asset.js":
            if self.headers.get("If-None-Match") == '"darling-cache-fixture"':
                self.send_response(304)
                self.end_headers()
                return
            type(self).asset_requests += 1
            body = f"document.title = 'Reload asset {self.asset_requests}';".encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/javascript")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "public, max-age=3600")
            self.send_header("ETag", '"darling-cache-fixture"')
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/reload-fixture":
            body = b"<title>Reload fixture</title><script src='/reload-asset.js'></script>"
            self.send_response(200)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path == "/policy-response-allow":
            title = "Allowed response"
        elif self.path == "/policy-response-cancel":
            title = "Cancelled response"
        elif self.path == "/history-one":
            title = "History one"
        elif self.path == "/history-two":
            title = "History two"
        elif self.path == "/history-three":
            title = "History three"
        elif self.path == "/history-middle":
            title = "History middle"
        elif self.path == "/history-last":
            title = "History last"
        else:
            self.send_error(404)
            return

        body = (
            f"<title>{title}</title>"
            "<form method='POST' action='/policy-post'>"
            "<input name='value' value='test'></form>"
        ).encode("utf-8")
        self.send_response(203)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Darling-Fixture", "present")
        self.send_header("X-Darling-Agent", self.headers.get("User-Agent", ""))
        if self.path == "/policy-response-allow":
            seen = self.headers.get("X-Darling-Request", "") == "guest-navigation"
            self.send_header("X-Darling-Request-Seen", "yes" if seen else "no")
        self.send_header("X-Darling-Repeated", "first")
        self.send_header("x-darling-repeated", "second")
        self.end_headers()
        self.wfile.write(body)


if __name__ == "__main__":
    with HTTPServer(("127.0.0.1", 0), ResponseHandler) as server:
        print(f"http://127.0.0.1:{server.server_port}", flush=True)
        server.serve_forever()
