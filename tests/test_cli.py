"""Runs the sans program against itself, curl-style HTTP and a tiny SMTP server."""

import http.client
import os
import socket
import subprocess
import tempfile
import threading
import time
from pathlib import Path

SANS = str(Path(__file__).resolve().parents[1] / "build" / "sans")
HOST = "127.0.0.1"


def free_port():
    with socket.socket() as s:
        s.bind((HOST, 0))
        return s.getsockname()[1]


def sans(*args, stdin="", cwd=None):
    run = subprocess.run([SANS, *map(str, args)], input=stdin, cwd=cwd,
                         capture_output=True, text=True, timeout=20)
    return run.stdout


def http_server(cwd):
    port = free_port()
    server = subprocess.Popen([SANS, "http", "server", HOST, str(port)], cwd=cwd)
    time.sleep(0.5)
    return server, port


def test_http(folder):
    page = "<h1>Hello from C</h1>\n" * 200
    Path(folder, "page.html").write_text(page)

    server, port = http_server(folder)
    out = sans("http", "client", HOST, port, stdin="GET page.html\n")
    assert "HTTP/1.1 200 OK" in out and out.replace("\r", "").endswith(page)
    server.wait(5)

    server, port = http_server(folder)
    conn = http.client.HTTPConnection(HOST, port, timeout=5)
    conn.request("GET", "/page.html")
    reply = conn.getresponse()
    assert reply.status == 200 and reply.read().decode() == page
    server.wait(5)

    server, port = http_server(folder)
    out = sans("http", "client", HOST, port, stdin="GET missing.html\n")
    assert "HTTP/1.1 404 Not Found" in out
    server.wait(5)
    print("ok: HTTP client and server, 200 and 404")


def test_smtp(folder):
    # Lines that start with a dot must be doubled so they don't end the message early.
    Path(folder, "mail.txt").write_text("Subject: Test\n\nHello\n.hidden dot\nBye")
    port = free_port()
    seen = []

    def serve(listener):
        conn, _ = listener.accept()
        with conn, conn.makefile("rwb") as f:
            def say(line):
                f.write(line + b"\r\n")
                f.flush()

            say(b"220 test")
            for reply in (b"250 OK", b"250 OK", b"250 OK", b"354 Go ahead"):
                seen.append(f.readline())
                say(reply)
            while (line := f.readline()) != b".\r\n":
                seen.append(line)
            say(b"250 OK")
            seen.append(f.readline())
            say(b"221 Bye")

    with socket.create_server((HOST, port)) as listener:
        thread = threading.Thread(target=serve, args=(listener,))
        thread.start()
        sans("smtp", "client", HOST, port, stdin="me@example.com\nmail.txt\n", cwd=folder)
        thread.join(10)

    assert seen == [
        b"HELO localhost\r\n",
        b"MAIL FROM: <me@example.com>\r\n",
        b"RCPT TO: <me@example.com>\r\n",
        b"DATA\r\n",
        b"Subject: Test\r\n",
        b"\r\n",
        b"Hello\r\n",
        b"..hidden dot\r\n",
        b"Bye\r\n",
        b"QUIT\r\n",
    ], seen
    print("ok: SMTP client, line endings and leading dots")


if __name__ == "__main__":
    assert os.path.exists(SANS), "run make first"
    with tempfile.TemporaryDirectory() as folder:
        test_http(folder)
        test_smtp(folder)
