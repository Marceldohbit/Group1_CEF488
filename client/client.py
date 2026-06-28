"""
Distributed Chat Client — Windows Desktop (tkinter + TLS)
Connects directly to the C chat server on port 9000.
"""

import tkinter as tk
from tkinter import ttk, messagebox, simpledialog
import threading
import socket
import ssl
import struct
import queue
import time
import os

SERVER_PORT = 9000
RECONNECT_DELAY = 3


class ChatClient:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("Chat")
        self.root.geometry("820x600")
        self.root.configure(bg="#0f1117")
        self.root.minsize(500, 400)

        self._sock: socket.socket | None = None
        self._ssl:  ssl.SSLSocket | None = None
        self._q: queue.Queue = queue.Queue()
        self._nick = ""
        self._room = "general"
        self._connected = False

        self._build_ui()
        self._poll_queue()
        self._ask_connect()

    # ── UI construction ───────────────────────────────────────────────

    def _build_ui(self):
        COLORS = {
            "bg":      "#0f1117", "bg2": "#1a1d27", "bg3": "#252836",
            "accent":  "#7c6af7", "text": "#e2e2e2", "muted": "#7a7f9a",
            "private": "#f0a030", "system": "#4caf82",
        }
        C = COLORS
        root = self.root

        # Header
        hdr = tk.Frame(root, bg=C["bg2"], height=46)
        hdr.pack(fill="x")
        hdr.pack_propagate(False)

        self._lbl_room = tk.Label(hdr, text="#general", bg=C["accent"],
                                  fg="white", font=("Segoe UI", 9, "bold"),
                                  padx=10, pady=3)
        self._lbl_room.pack(side="left", padx=10, pady=8)

        self._lbl_nick = tk.Label(hdr, text="", bg=C["bg2"],
                                  fg=C["muted"], font=("Segoe UI", 9))
        self._lbl_nick.pack(side="left")

        self._lbl_status = tk.Label(hdr, text="● Disconnected", bg=C["bg2"],
                                    fg="#e05c65", font=("Segoe UI", 9))
        self._lbl_status.pack(side="right", padx=12)

        # Main area
        main = tk.Frame(root, bg=C["bg"])
        main.pack(fill="both", expand=True)

        # Sidebar
        sidebar = tk.Frame(main, bg=C["bg2"], width=150)
        sidebar.pack(side="right", fill="y")
        sidebar.pack_propagate(False)

        tk.Label(sidebar, text="ROOMS", bg=C["bg2"], fg=C["muted"],
                 font=("Segoe UI", 8, "bold")).pack(anchor="w", padx=8, pady=(10, 2))
        self._lb_rooms = tk.Listbox(sidebar, bg=C["bg3"], fg=C["text"],
                                    selectbackground=C["accent"], relief="flat",
                                    font=("Segoe UI", 9), highlightthickness=0,
                                    activestyle="none")
        self._lb_rooms.pack(fill="both", expand=True, padx=6)
        self._lb_rooms.bind("<Double-Button-1>", self._on_join_room)

        tk.Label(sidebar, text="USERS", bg=C["bg2"], fg=C["muted"],
                 font=("Segoe UI", 8, "bold")).pack(anchor="w", padx=8, pady=(8, 2))
        self._lb_users = tk.Listbox(sidebar, bg=C["bg3"], fg=C["text"],
                                    selectbackground=C["accent"], relief="flat",
                                    font=("Segoe UI", 9), highlightthickness=0,
                                    activestyle="none")
        self._lb_users.pack(fill="both", expand=True, padx=6, pady=(0, 6))
        self._lb_users.bind("<Double-Button-1>", self._on_private_user)

        # Chat view
        chat_frame = tk.Frame(main, bg=C["bg"])
        chat_frame.pack(side="left", fill="both", expand=True)

        self._txt = tk.Text(chat_frame, bg=C["bg"], fg=C["text"],
                            font=("Consolas", 10), relief="flat", state="disabled",
                            wrap="word", padx=10, pady=8,
                            insertbackground=C["text"],
                            selectbackground=C["accent"],
                            highlightthickness=0)
        sb = ttk.Scrollbar(chat_frame, command=self._txt.yview)
        self._txt.configure(yscrollcommand=sb.set)
        sb.pack(side="right", fill="y")
        self._txt.pack(fill="both", expand=True)

        # Tag styles
        self._txt.tag_config("nick_self",    foreground=C["accent"],  font=("Consolas", 10, "bold"))
        self._txt.tag_config("nick_other",   foreground="#a0c4ff",    font=("Consolas", 10, "bold"))
        self._txt.tag_config("nick_private", foreground=C["private"], font=("Consolas", 10, "bold"))
        self._txt.tag_config("text_self",    foreground=C["text"])
        self._txt.tag_config("text_other",   foreground=C["text"])
        self._txt.tag_config("text_private", foreground=C["private"])
        self._txt.tag_config("system",       foreground=C["system"],  font=("Consolas", 9, "italic"))
        self._txt.tag_config("history",      foreground=C["muted"],   font=("Consolas", 9))
        self._txt.tag_config("error",        foreground="#e05c65")
        self._txt.tag_config("ts",           foreground=C["muted"],   font=("Consolas", 8))

        # Input
        inp_frame = tk.Frame(root, bg=C["bg2"], pady=8)
        inp_frame.pack(fill="x")

        hint = tk.Label(inp_frame, bg=C["bg2"], fg=C["muted"], font=("Segoe UI", 8),
                        text="/msg <nick> text  |  /join <room>  |  /leave  |  /history <n>  |  /users  |  /rooms")
        hint.pack(anchor="w", padx=12, pady=(0, 4))

        row = tk.Frame(inp_frame, bg=C["bg2"])
        row.pack(fill="x", padx=8)

        self._entry = tk.Entry(row, bg=C["bg3"], fg=C["text"], insertbackground=C["text"],
                               relief="flat", font=("Segoe UI", 11),
                               highlightthickness=1, highlightcolor=C["accent"],
                               highlightbackground=C["bg3"])
        self._entry.pack(side="left", fill="x", expand=True, ipady=7, padx=(0, 8))
        self._entry.bind("<Return>", lambda e: self._send_input())

        btn = tk.Button(row, text="Send", bg=C["accent"], fg="white",
                        font=("Segoe UI", 10, "bold"), relief="flat",
                        activebackground="#5b4dd4", activeforeground="white",
                        padx=16, cursor="hand2",
                        command=self._send_input)
        btn.pack(side="right", ipady=6)

    # ── Connection dialog ─────────────────────────────────────────────

    def _ask_connect(self):
        dlg = tk.Toplevel(self.root)
        dlg.title("Connect to Chat")
        dlg.configure(bg="#1a1d27")
        dlg.resizable(False, False)
        dlg.grab_set()

        pad = {"padx": 20, "pady": 6}

        tk.Label(dlg, text="Chat — Connect", bg="#1a1d27", fg="#7c6af7",
                 font=("Segoe UI", 13, "bold")).pack(**pad, pady=(16, 2))

        for label, default, attr in [
            ("Nickname",       "Player1",        "_e_nick"),
            ("Server IP",      "192.168.1.10",   "_e_host"),
            ("Port",           str(SERVER_PORT),  "_e_port"),
            ("Certificate (.crt) — leave blank to skip", "", "_e_cert"),
        ]:
            tk.Label(dlg, text=label, bg="#1a1d27", fg="#7a7f9a",
                     font=("Segoe UI", 9)).pack(anchor="w", **pad, pady=(6, 0))
            e = tk.Entry(dlg, bg="#252836", fg="#e2e2e2", insertbackground="#e2e2e2",
                         relief="flat", font=("Segoe UI", 10),
                         highlightthickness=1, highlightcolor="#7c6af7",
                         highlightbackground="#252836", width=34)
            e.insert(0, default)
            e.pack(**pad, ipady=6)
            setattr(self, attr, e)

        err_lbl = tk.Label(dlg, text="", bg="#1a1d27", fg="#e05c65", font=("Segoe UI", 9))
        err_lbl.pack()

        def do_connect():
            nick = self._e_nick.get().strip()
            host = self._e_host.get().strip()
            port = self._e_port.get().strip()
            cert = self._e_cert.get().strip()

            if not nick:   err_lbl.config(text="Enter a nickname"); return
            if not host:   err_lbl.config(text="Enter server IP"); return
            try:           port = int(port)
            except:        err_lbl.config(text="Invalid port"); return
            if cert and not os.path.isfile(cert):
                err_lbl.config(text="Certificate file not found"); return

            self._nick = nick
            dlg.destroy()
            self._connect(host, port, cert or None)

        tk.Button(dlg, text="Connect", bg="#7c6af7", fg="white",
                  font=("Segoe UI", 11, "bold"), relief="flat",
                  activebackground="#5b4dd4", activeforeground="white",
                  cursor="hand2", command=do_connect).pack(pady=(10, 16), ipadx=20, ipady=8)

        dlg.bind("<Return>", lambda e: do_connect())
        self._e_nick.focus_set()

        # If dialog is closed without connecting, exit
        dlg.protocol("WM_DELETE_WINDOW", self.root.destroy)
        self.root.wait_window(dlg)

    # ── Networking ────────────────────────────────────────────────────

    def _connect(self, host: str, port: int, certfile: str | None):
        def run():
            self._q.put(("system", f"Connecting to {host}:{port}…"))
            ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
            if certfile:
                ctx.load_verify_locations(certfile)
                ctx.verify_mode = ssl.CERT_REQUIRED
                ctx.check_hostname = False
            else:
                ctx.check_hostname = False
                ctx.verify_mode = ssl.CERT_NONE

            while True:
                try:
                    raw = socket.create_connection((host, port), timeout=10)
                    self._ssl = ctx.wrap_socket(raw, server_hostname=host)
                    self._connected = True
                    self._q.put(("connected", self._nick))
                    # Send NICK
                    self._send_raw("NICK " + self._nick)
                    self._recv_loop()
                except Exception as e:
                    self._connected = False
                    self._q.put(("disconnected", str(e)))
                    time.sleep(RECONNECT_DELAY)
                    self._q.put(("system", "Reconnecting…"))

        threading.Thread(target=run, daemon=True).start()

    def _send_raw(self, text: str):
        if not self._ssl:
            return
        try:
            data = text.encode()
            self._ssl.sendall(struct.pack("!I", len(data)) + data)
        except Exception:
            pass

    def _recv_loop(self):
        try:
            while True:
                hdr = self._ssl_read_exact(4)
                if hdr is None:
                    break
                length = struct.unpack("!I", hdr)[0]
                if length == 0 or length > 8192:
                    break
                body = self._ssl_read_exact(length)
                if body is None:
                    break
                self._q.put(("msg", body.decode(errors="replace")))
        except Exception:
            pass
        self._connected = False
        self._q.put(("disconnected", "Connection lost"))

    def _ssl_read_exact(self, n: int) -> bytes | None:
        buf = b""
        while len(buf) < n:
            chunk = self._ssl.recv(n - len(buf))
            if not chunk:
                return None
            buf += chunk
        return buf

    # ── Message queue (UI thread) ─────────────────────────────────────

    def _poll_queue(self):
        try:
            while True:
                kind, data = self._q.get_nowait()
                self._handle_event(kind, data)
        except queue.Empty:
            pass
        self.root.after(50, self._poll_queue)

    def _handle_event(self, kind: str, data):
        if kind == "connected":
            self._lbl_status.config(text="● Connected", fg="#4caf82")
            self._lbl_nick.config(text=data)
        elif kind == "disconnected":
            self._lbl_status.config(text="● Disconnected", fg="#e05c65")
            self._add_system("Disconnected: " + data)
        elif kind == "system":
            self._add_system(data)
        elif kind == "msg":
            self._parse_server_msg(data)

    def _parse_server_msg(self, raw: str):
        sp = raw.find(" ")
        cmd  = raw[:sp] if sp >= 0 else raw
        rest = raw[sp+1:] if sp >= 0 else ""

        if cmd == "OK":
            self._add_system(rest)
            self._send_raw("ROOMS")
            self._send_raw("USERS")

        elif cmd == "ERROR":
            self._add_line("[ERROR] " + rest + "\n", "error")

        elif cmd == "BROADCAST":
            parts = rest.split("|", 2)
            if len(parts) == 3:
                nick, room, text = parts
                is_self = nick == self._nick
                self._add_chat(nick, text, is_self)

        elif cmd == "PRIVATE":
            parts = rest.split("|", 1)
            if len(parts) == 2:
                frm, text = parts
                self._add_private(frm, text, sent=False)

        elif cmd == "PRIVATE_SENT":
            parts = rest.split("|", 1)
            if len(parts) == 2:
                to, text = parts
                self._add_private(to, text, sent=True)

        elif cmd == "SYSTEM":
            self._add_system(rest)
            import re
            m = re.search(r"joined #(\S+)", rest)
            if m and self._nick in rest:
                self._room = m.group(1)
                self._lbl_room.config(text="#" + self._room)
                self._send_raw("ROOMS")
                self._send_raw("USERS")

        elif cmd == "HISTORY":
            parts = rest.split("|", 3)
            if len(parts) == 4:
                nick, ts, room, text = parts
                try:
                    dt = time.strftime("%H:%M", time.localtime(int(ts)))
                except Exception:
                    dt = "??"
                self._add_line(f"[{dt}] [{room}] {nick}: {text}\n", "history")

        elif cmd == "USERLIST":
            users = [u for u in rest.split(",") if u]
            self._lb_users.delete(0, "end")
            for u in users:
                self._lb_users.insert("end", u)

        elif cmd == "ROOMLIST":
            rooms = [r for r in rest.split(",") if r]
            self._lb_rooms.delete(0, "end")
            for r in rooms:
                self._lb_rooms.insert("end", "#" + r)

    # ── Text display ──────────────────────────────────────────────────

    def _add_line(self, text: str, tag: str):
        self._txt.configure(state="normal")
        self._txt.insert("end", text, tag)
        self._txt.see("end")
        self._txt.configure(state="disabled")

    def _add_system(self, text: str):
        self._add_line(f"  ✦ {text}\n", "system")

    def _add_chat(self, nick: str, text: str, is_self: bool):
        ts   = time.strftime("%H:%M")
        ntag = "nick_self" if is_self else "nick_other"
        ttag = "text_self" if is_self else "text_other"
        self._txt.configure(state="normal")
        self._txt.insert("end", f"[{ts}] ", "ts")
        self._txt.insert("end", nick + ": ", ntag)
        self._txt.insert("end", text + "\n", ttag)
        self._txt.see("end")
        self._txt.configure(state="disabled")

    def _add_private(self, other: str, text: str, sent: bool):
        ts     = time.strftime("%H:%M")
        label  = f"→ {other}" if sent else f"🔒 {other}"
        self._txt.configure(state="normal")
        self._txt.insert("end", f"[{ts}] ", "ts")
        self._txt.insert("end", label + ": ", "nick_private")
        self._txt.insert("end", text + "\n", "text_private")
        self._txt.see("end")
        self._txt.configure(state="disabled")

    # ── Input handling ────────────────────────────────────────────────

    def _send_input(self):
        raw = self._entry.get().strip()
        if not raw:
            return
        self._entry.delete(0, "end")

        if raw.startswith("/"):
            self._handle_command(raw)
        else:
            self._send_raw("MSG " + raw)

    def _handle_command(self, raw: str):
        parts = raw[1:].split(" ", 2)
        cmd   = parts[0].lower()

        if cmd in ("msg", "privmsg"):
            if len(parts) < 3:
                self._add_system("Usage: /msg <nick> <text>"); return
            self._send_raw(f"PRIVMSG {parts[1]} {parts[2]}")

        elif cmd == "join":
            if len(parts) < 2:
                self._add_system("Usage: /join <room>"); return
            self._send_raw("JOIN " + parts[1])

        elif cmd == "leave":
            self._send_raw("LEAVE")

        elif cmd == "history":
            n = int(parts[1]) if len(parts) > 1 and parts[1].isdigit() else 50
            self._send_raw(f"HISTORY {n}")

        elif cmd == "users":
            self._send_raw("USERS")

        elif cmd == "rooms":
            self._send_raw("ROOMS")

        elif cmd == "nick":
            if len(parts) < 2:
                self._add_system("Usage: /nick <name>"); return
            self._nick = parts[1]
            self._lbl_nick.config(text=self._nick)
            self._send_raw("NICK " + parts[1])

        elif cmd == "quit":
            self._send_raw("QUIT")
            self.root.after(500, self.root.destroy)

        else:
            self._add_system("Unknown command: " + raw)

    # ── Sidebar events ────────────────────────────────────────────────

    def _on_join_room(self, _event):
        sel = self._lb_rooms.curselection()
        if sel:
            room = self._lb_rooms.get(sel[0]).lstrip("#")
            self._send_raw("JOIN " + room)

    def _on_private_user(self, _event):
        sel = self._lb_users.curselection()
        if sel:
            nick = self._lb_users.get(sel[0])
            if nick != self._nick:
                self._entry.delete(0, "end")
                self._entry.insert(0, f"/msg {nick} ")
                self._entry.focus_set()


# ── Entry point ───────────────────────────────────────────────────────
if __name__ == "__main__":
    root = tk.Tk()
    app  = ChatClient(root)
    root.mainloop()
