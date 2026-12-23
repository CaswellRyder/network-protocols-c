# Network Protocols in C

[![Checks](https://github.com/CaswellRyder/network-protocols-c/actions/workflows/checks.yml/badge.svg)](https://github.com/CaswellRyder/network-protocols-c/actions/workflows/checks.yml)

An HTTP client and server, an SMTP client and a reliable transport over UDP,
written in C with POSIX sockets and pthreads. I wrote it for a computer networks
course at Indiana University in fall 2026.

## What's here

| File | What it does |
| --- | --- |
| `src/http_client.c` | Sends a GET request, then reads the headers and exactly as much body as `Content-Length` says. |
| `src/http_server.c` | Answers one GET request with a file or a 404. |
| `src/smtp_agent.c` | Sends an email file, fixing line endings and doubling leading dots. |
| `src/sans_socket.c` | Opens TCP connections, and UDP ones with a three-way handshake. |
| `src/sans_transport.c` | Wraps outgoing data in packets. Delivers incoming ones in order and acknowledges them. |
| `src/sans_backend.c` | The Go-Back-N sender, on its own thread: packet numbering, a 20-packet window, cumulative acknowledgments and a 20 ms timeout. |
| `src/sans_queue.c` | The ring buffer that holds packets until they're acknowledged. |

## Build and run

You need Linux, GCC and Make. The tests also need Python 3. macOS won't work,
because it doesn't support the unnamed semaphores the queue uses.

```sh
make
make test
```

To serve one file and fetch it, use two terminals:

```sh
./build/sans http server 127.0.0.1 8080
echo "GET README.md" | ./build/sans http client 127.0.0.1 8080
```

`make test` includes a run that sends 500 packets through a relay that drops every
fifth datagram after the handshake, then checks that every packet arrives once and
in order.

## Known limits

- The server is for learning, not for the open internet. It handles one request,
  then exits, and it doesn't stop a request from reaching files outside its folder.
- Each process handles one reliable UDP connection at a time.
- If the last packet of the handshake is lost, the accepting side keeps waiting.
- `proxy` mode is an empty stub.

## Credit

The course supplied the program's entry point (`src/sans.c`), the headers in
`src/include/`, and starter comments in the queue and backend files. I wrote the
protocol code, and added the Makefile and tests here for this repo. The
course's own tests and assignment files aren't included.

Released under the [MIT License](LICENSE).
