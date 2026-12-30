# The other end of tests/src/https.c: answers POST /N with N bytes, over TLS. Its certificate is made for this run and
# trusted nowhere. It has some hundred names, so that it is as long as the chains of large sites: lsass.exe gets it in a
# data view then, not in a message. Prints its port and runs until it is ended.
import http.server, os, ssl, subprocess, tempfile, threading

NAMES = 400


class Answer(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        asked = sum(self.rfile.read(int(self.headers["Content-Length"])))
        size = int(self.path[1:])
        body = bytes((i * 7 + (i >> 8) + asked) & 255 for i in range(size))
        self.send_response(200)
        self.send_header("Content-Length", str(size))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


class Server(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def finish_request(self, connection, address):
        # A context of its own for each: no session is taken up again, every request has the whole handshake.
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(self.certificate, self.key)
        with context.wrap_socket(connection, server_side=True) as tls:
            Answer(tls, address, self)

    def handle_error(self, *_):
        pass  # the client that does not trust it


with tempfile.TemporaryDirectory() as d:
    server = Server(("127.0.0.1", 0), Answer)
    server.certificate, server.key, config = (os.path.join(d, n) for n in ("cert.pem", "key.pem", "config"))
    with open(config, "w") as f:
        f.write("[req]\ndistinguished_name=dn\nx509_extensions=ext\nprompt=no\n[dn]\nCN=PocketNT test, trusted nowhere\n[ext]\nsubjectAltName="
                + ",".join("DNS:name-%03d.test.invalid" % i for i in range(NAMES)) + "\n")
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-config", config, "-keyout", server.key,
                    "-out", server.certificate], check=True, stderr=subprocess.DEVNULL)
    print(server.server_port, flush=True)
    server.serve_forever()
