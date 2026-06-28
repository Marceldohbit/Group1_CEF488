# Chat Server — Setup Guide

## Architecture

```
Mobile/Browser  ──WS──▶  ws_bridge.py :9001  ──TLS──▶  chatserver :9000
Windows Client  ──────────────────────TLS──────────────▶  chatserver :9000
```

---

## 1. Ubuntu Server Setup

### Install dependencies
```bash
sudo apt update
sudo apt install -y gcc make libssl-dev libsqlite3-dev python3 python3-pip
pip3 install websockets
```

### Generate TLS certificate
```bash
cd ~/project1/server
bash gen_certs.sh 192.168.1.10      # ← replace with your VM's LAN IP
```

### Build and run the C server
```bash
make
./chatserver
# Listens on port 9000 (TLS)
```

### Run the WebSocket bridge (mobile/browser support)
```bash
# In a second terminal:
python3 ws_bridge.py
# HTTP UI  → http://<vm-ip>:8080
# WebSocket → ws://<vm-ip>:9001
```

### Open firewall ports (if using ufw)
```bash
sudo ufw allow 9000/tcp   # chat server (Windows client)
sudo ufw allow 9001/tcp   # WebSocket bridge (mobile)
sudo ufw allow 8080/tcp   # web UI
```

---

## 2. Windows Desktop Client

Requires Python 3.11+ (ships with tkinter).

```cmd
python client\client.py
```

- Enter your nickname and the server IP → Connect
- No extra packages needed.

---

## 3. Mobile / Browser (any device on the network)

Open a browser and go to:
```
http://<vm-ip>:8080
```

- Enter nickname and WebSocket address: `ws://<vm-ip>:9001`
- Works on Android, iPhone, tablet, any browser.
- No app install needed.

**Shortcut URL with pre-filled server:**
```
http://<vm-ip>:8080/?server=ws://192.168.1.10:9001
```

---

## Chat Commands

| Command | Description |
|---|---|
| `/msg <nick> <text>` | Private message to a user |
| `/join <room>` | Join or create a room |
| `/leave` | Return to #general |
| `/history <n>` | Show last n messages (default 50) |
| `/users` | List users in current room |
| `/rooms` | List all active rooms |
| `/nick <name>` | Change your nickname |
| `/quit` | Disconnect |

---

## Protocol (TCP, length-prefixed)

Each message is:  `[4-byte big-endian length][UTF-8 text]`

**Client → Server**
```
NICK <nickname>
MSG <text>
PRIVMSG <target> <text>
JOIN <room>
LEAVE
HISTORY <n>
USERS
ROOMS
QUIT
```

**Server → Client**
```
OK <info>
ERROR <reason>
BROADCAST <nick>|<room>|<text>
PRIVATE <from>|<text>
PRIVATE_SENT <to>|<text>
SYSTEM <text>
HISTORY <nick>|<unix_ts>|<room>|<text>
USERLIST <nick1,nick2,...>
ROOMLIST <room1,room2,...>
```
