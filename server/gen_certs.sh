#!/usr/bin/env bash
# Generate a self-signed TLS certificate for the chat server.
# Replace SERVER_IP with your actual VM IP address.

SERVER_IP="${1:-127.0.0.1}"

echo "[certs] Generating self-signed cert for IP: $SERVER_IP"

openssl req -x509 -newkey rsa:4096 -sha256 -days 3650 \
  -nodes \
  -keyout server.key \
  -out    server.crt \
  -subj   "/CN=chatserver" \
  -addext "subjectAltName=IP:${SERVER_IP},IP:127.0.0.1,DNS:localhost"

echo "[certs] Done: server.crt + server.key"
echo "[certs] Copy server.crt to Windows client directory for verification (optional)."
