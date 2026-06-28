#!/usr/bin/env python3
"""
WebSocket-to-TCP bridge + static HTTP server for the chat web client.

Any browser (phone, tablet, PC) connects to:
  http://<server-ip>:8080        -> serves web/index.html
  ws://<server-ip>:9001  (or wss if certs given)  -> proxies to the C chat server

Usage:
  python3 ws_bridge.py
  python3 ws_bridge.py --certfile server.crt --keyfile server.key   # enables WSS/HTTPS

Dependencies:
  pip3 install websockets
"""

import asyncio
import ssl
import struct
import argparse
import logging
import threading
import os
from http.server import HTTPServer, SimpleHTTPRequestHandler
from functools import partial

try:
    import websockets
except ImportError:
    print("Install dependency first:  pip3 install websockets")
    raise

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [bridge] %(message)s",
    datefmt="%H:%M:%S",
)
log = logging.getLogger(__name__)

# --------------------------------------------------------------------------- #
# TCP helpers (matches the C server's 4-byte length-prefix protocol)
# --------------------------------------------------------------------------- #

async def tcp_send(writer: asyncio.StreamWriter, text: str) -> None:
    data = text.encode()
    header = struct.pack("!I", len(data))
    writer.write(header + data)
    await writer.drain()


async def tcp_recv(reader: asyncio.StreamReader) -> str | None:
    hdr = await reader.readexactly(4)
    length = struct.unpack("!I", hdr)[0]
    if length == 0 or length > 8192:
        return None
    data = await reader.readexactly(length)
    return data.decode(errors="replace")


# --------------------------------------------------------------------------- #
# Bridge: one WebSocket client <-> one TCP connection to the chat server
# --------------------------------------------------------------------------- #

async def bridge(ws, server_host: str, server_port: int, server_ssl: ssl.SSLContext | None):
    peer = ws.remote_address
    log.info("WS connected from %s", peer)

    try:
        reader, writer = await asyncio.open_connection(
            server_host, server_port, ssl=server_ssl
        )
    except Exception as e:
        log.warning("Cannot reach chat server: %s", e)
        await ws.send("ERROR Cannot reach chat server")
        return

    async def ws_to_tcp():
        try:
            async for msg in ws:
                if isinstance(msg, bytes):
                    msg = msg.decode(errors="replace")
                await tcp_send(writer, msg)
        except Exception:
            pass
        finally:
            writer.close()

    async def tcp_to_ws():
        try:
            while True:
                msg = await tcp_recv(reader)
                if msg is None:
                    break
                await ws.send(msg)
        except Exception:
            pass
        finally:
            await ws.close()

    await asyncio.gather(ws_to_tcp(), tcp_to_ws())
    log.info("WS disconnected from %s", peer)


# --------------------------------------------------------------------------- #
# HTTP server that serves the web/ directory (runs in a background thread)
# --------------------------------------------------------------------------- #

class SilentHandler(SimpleHTTPRequestHandler):
    def log_message(self, fmt, *args):
        pass  # suppress per-request noise

    def end_headers(self):
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


def start_http_server(http_host: str, http_port: int,
                      web_dir: str, certfile: str | None, keyfile: str | None):
    handler = partial(SilentHandler, directory=web_dir)
    httpd = HTTPServer((http_host, http_port), handler)
    if certfile and keyfile:
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(certfile, keyfile)
        httpd.socket = ctx.wrap_socket(httpd.socket, server_side=True)
        scheme = "https"
    else:
        scheme = "http"
    log.info("HTTP serving %s on %s://%s:%d", web_dir, scheme, http_host, http_port)
    httpd.serve_forever()


# --------------------------------------------------------------------------- #
# Main
# --------------------------------------------------------------------------- #

def parse_args():
    p = argparse.ArgumentParser(description="Chat WebSocket bridge")
    p.add_argument("--host",        default="0.0.0.0",   help="Bind address")
    p.add_argument("--ws-port",     default=9001, type=int)
    p.add_argument("--http-port",   default=8080, type=int)
    p.add_argument("--server-host", default="127.0.0.1", help="C chat server host")
    p.add_argument("--server-port", default=9000, type=int)
    p.add_argument("--certfile",    default=None)
    p.add_argument("--keyfile",     default=None)
    p.add_argument("--web-dir",     default=os.path.join(os.path.dirname(__file__), "..", "client", "web"))
    return p.parse_args()


async def main():
    args = parse_args()

    # SSL for the C server connection (self-signed → don't verify hostname)
    server_ssl: ssl.SSLContext | None = None
    server_ssl = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    server_ssl.check_hostname = False
    server_ssl.verify_mode = ssl.CERT_NONE

    # SSL for the WebSocket server (optional)
    ws_ssl: ssl.SSLContext | None = None
    if args.certfile and args.keyfile:
        ws_ssl = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ws_ssl.load_cert_chain(args.certfile, args.keyfile)

    # Start HTTP in a daemon thread
    web_dir = os.path.abspath(args.web_dir)
    if not os.path.isdir(web_dir):
        log.warning("Web dir not found: %s  (HTTP server disabled)", web_dir)
    else:
        t = threading.Thread(
            target=start_http_server,
            args=(args.host, args.http_port, web_dir, args.certfile, args.keyfile),
            daemon=True,
        )
        t.start()

    scheme = "wss" if ws_ssl else "ws"
    log.info("WebSocket bridge on %s://%s:%d -> %s:%d",
             scheme, args.host, args.ws_port, args.server_host, args.server_port)
    log.info("Open browser: http://%s:%d", args.host, args.http_port)

    handler = lambda ws: bridge(ws, args.server_host, args.server_port, server_ssl)

    async with websockets.serve(handler, args.host, args.ws_port, ssl=ws_ssl):
        await asyncio.Future()  # run forever


if __name__ == "__main__":
    asyncio.run(main())
