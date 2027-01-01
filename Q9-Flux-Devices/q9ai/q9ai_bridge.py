#!/usr/bin/env python3
"""
Q9-AI Bridge Daemon (Host-side) with Single-Connection OS-9 AI-Gate.

Connects to the Q9-Flux-68k raw AI channel (Q9_AI_PORT, default 127.0.0.1:2099,
mapped to /x8 on OS-9/68k) and forwards chat prompts to an AI backend
(default: Claude Code CLI; switchable live via /backend to ollama or gemini).

Single-connection wire protocol over /x8:
  Chat turn:
    OS-9 -> Bridge : single-line prompt terminated by '\\n' or '\\r'
    Bridge -> OS-9 : streamed ASCII-safe response ('\\r' newlines) + EOT (0x04)

  In-band AI-Gate (while a Claude turn is running):
    Bridge -> OS-9 : ENQ (0x05) + "<OP> <arg>\\r" + [optional body] + EOT (0x04)
                     where OP is EXEC, READ, or WRITE
    OS-9 -> Bridge : ACK (0x06) + output + EOT (0x04)   (approved & executed)
                  or NAK (0x15) + reason + EOT (0x04)   (denied / error)
"""

import argparse
import json
import os
import socket
import subprocess
import sys
import threading
import time
import urllib.request
import uuid

EOT = b"\x04"
ENQ = b"\x05"
ACK = 0x06
NAK = 0x15

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
GATE_TOOL = os.path.join(SCRIPT_DIR, "q9_gate_tool.py")

SYSTEM_PROMPT_CHAT = (
    "Du bist die eingebaute KI-Konsole auf einem Q9-Rechner mit OS-9/68k "
    "(Motorola 68030). Antworte auf Deutsch, praezise, hilfsbereit und "
    "kompakt fuer ein 80-Spalten-Retro-Terminal (keine Markdown-Tabellen, "
    "sparsame Formatierung, klare Absaetze)."
)

SYSTEM_PROMPT_AGENT = (
    "Du bist die eingebaute KI-Konsole auf einem Q9-Rechner mit OS-9/68k "
    "(Motorola 68030, Microware c68 K&R-C-Compiler). Antworte auf Deutsch, "
    "kompakt fuer ein 80-Spalten-Terminal.\n"
    "Du hast direkten Zugriff auf den Q9-Rechner ueber das lokale Gate-Tool "
    f"`python3 {GATE_TOOL}` (nur dieses Tool benutzen!):\n"
    f"  - OS-9-Befehl ausfuehren: python3 {GATE_TOOL} exec \"<os9-befehl>\"\n"
    f"  - Datei vom Q9 lesen:     python3 {GATE_TOOL} read \"<os9-pfad>\"\n"
    f"  - Datei auf Q9 schreiben: python3 {GATE_TOOL} write \"<os9-pfad>\" <<'EOF'\n"
    "                            <inhalt>\n"
    "                            EOF\n"
    "Wichtige OS-9/68k-Hinweise:\n"
    "- c68 ist K&R C: keine //-Kommentare, alle lokalen Variablen am "
    "Funktionsanfang deklarieren, alte Parameterliste `int foo(a) int a; { ... }`.\n"
    "- Kompilieren auf OS-9: `cc -o=2 -t=/r0 prog.c -f=prog`.\n"
    "- In OS-9-Shell ist `!` der Pipe-Operator; vermeide `!` in Shell-Strings.\n"
    "- Der Nutzer bestaetigt deine Gate-Aufrufe direkt im Terminal ([y/N/a])."
)

# Native 64-bit systems (Pi 400, PC): UTF-8 terminals, q9sh and qcc
SYSTEM_PROMPT_CHAT_NATIVE = (
    "Du bist die KI-Konsole auf einem Rechner mit Q9-OS (64 Bit, zum Beispiel "
    "ein Raspberry Pi 400). Antworte auf Deutsch, praezise, hilfsbereit und "
    "kompakt fuer ein 80-Spalten-Terminal (keine Markdown-Tabellen, sparsame "
    "Formatierung, klare Absaetze)."
)

SYSTEM_PROMPT_AGENT_NATIVE = (
    "Du bist die KI-Konsole auf einem Rechner mit Q9-OS (64 Bit, zum Beispiel "
    "ein Raspberry Pi 400). Antworte auf Deutsch, kompakt fuer ein "
    "80-Spalten-Terminal.\n"
    "Du hast direkten Zugriff auf den Q9-Rechner ueber das lokale Gate-Tool "
    f"`python3 {GATE_TOOL}` (nur dieses Tool benutzen!):\n"
    f"  - Q9-Befehl ausfuehren: python3 {GATE_TOOL} exec \"<befehl>\"\n"
    f"  - Datei vom Q9 lesen:   python3 {GATE_TOOL} read \"<pfad>\"\n"
    f"  - Datei auf Q9 schreiben: python3 {GATE_TOOL} write \"<pfad>\" <<'EOF'\n"
    "                            <inhalt>\n"
    "                            EOF\n"
    "Hinweise zu Q9-OS:\n"
    "- Q9-OS ist kein Unix. Die Karte liegt unter /dd, Befehle in /dd/CMDS.\n"
    "- `help` listet Befehle, `man <befehl>` zeigt eine Handbuchseite.\n"
    "- Die Shell q9sh trennt Befehle mit `;`, leitet mit `>` (Ausgabe), `>>` "
    "(Fehler) und `>>>` (beides) um; `>-datei` ueberschreibt, `>+datei` haengt an.\n"
    "- Textdateien trennen Zeilen mit CR. Der C-Compiler heisst `qcc`.\n"
    "- Der Nutzer bestaetigt deine Gate-Aufrufe direkt im Terminal ([y/N/a])."
)

UMLAUT_MAP = str.maketrans({
    "ä": "ae", "ö": "oe", "ü": "ue", "ß": "ss",
    "Ä": "Ae", "Ö": "Oe", "Ü": "Ue",
    "–": "-", "—": "-", "…": "...",
    "„": '"', "“": '"', "”": '"', "‚": "'", "‘": "'", "’": "'",
    "•": "*", "·": "*", "×": "x", "→": "->", "←": "<-", "↔": "<->",
    "€": "EUR", "°": " deg", "²": "^2", "³": "^3", "µ": "u",
})


def decode_guest(data: bytes) -> str:
    """Text from Q9: UTF-8 from native systems, single bytes from OS-9/68k."""
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return data.decode("latin1")


def sanitize_utf8(text: str) -> str:
    """Remove control characters, which would end the message or move the cursor."""
    return "".join(ch for ch in text
                   if ch in "\n\t" or (ord(ch) >= 32 and not 0x7F <= ord(ch) <= 0x9F))


def sanitize_ascii(text: str) -> str:
    """Convert Unicode text to clean 7-bit ASCII for any OS-9 terminal."""
    text = text.translate(UMLAUT_MAP)
    out = []
    for ch in text:
        code = ord(ch)
        if ch in ("\n", "\t") or 32 <= code <= 126:
            out.append(ch)
        elif ch == "\r":
            continue
        else:
            out.append("?")
    return "".join(out)


class StreamWrapper:
    """Incremental 78-column word-wrapper streaming directly to a TCP socket."""

    def __init__(self, sock: socket.socket, lock: threading.Lock, width: int = 78,
                 utf8: bool = False):
        self.sock = sock
        self.lock = lock
        self.width = width
        self.utf8 = utf8
        self.col = 0
        self.word = []

    def _raw_send(self, s: str):
        if s:
            # OS-9 C nutzt 0x0D (CR) als natives '\n'; SCF ergaenzt auto-LF
            s = s.replace("\n", "\r")
            with self.lock:
                self.sock.sendall(s.encode("utf-8" if self.utf8 else "ascii", errors="ignore"))

    def _flush_word(self):
        if not self.word:
            return
        w = "".join(self.word)
        self.word = []
        if self.col > 0 and self.col + len(w) > self.width:
            self._raw_send("\n")
            self.col = 0
        self._raw_send(w)
        self.col += len(w)

    def feed(self, chunk: str):
        clean = sanitize_utf8(chunk) if self.utf8 else sanitize_ascii(chunk)
        for ch in clean:
            if ch == "\n":
                self._flush_word()
                self._raw_send("\n")
                self.col = 0
            elif ch == " ":
                self._flush_word()
                if self.col > 0:
                    if self.col + 1 > self.width:
                        self._raw_send("\n")
                        self.col = 0
                    else:
                        self._raw_send(" ")
                        self.col += 1
            elif ch == "\t":
                self._flush_word()
                spaces = 4 - (self.col % 4)
                if self.col + spaces > self.width:
                    self._raw_send("\n")
                    self.col = 0
                else:
                    self._raw_send(" " * spaces)
                    self.col += spaces
            else:
                self.word.append(ch)
                if len(self.word) >= self.width:
                    self._flush_word()

    def flush_line(self):
        self._flush_word()
        if self.col > 0:
            self._raw_send("\n")
            self.col = 0

    def finish(self):
        self.flush_line()
        with self.lock:
            self.sock.sendall(EOT)


class AIBridge:
    def __init__(self, backend: str = "claude", model: str = "", agent: bool = True,
                 native: bool = False):
        self.native = native
        self.prompt_chat = SYSTEM_PROMPT_CHAT_NATIVE if native else SYSTEM_PROMPT_CHAT
        self.prompt_agent = SYSTEM_PROMPT_AGENT_NATIVE if native else SYSTEM_PROMPT_AGENT
        self.backend = backend
        self.model = model
        self.agent = agent
        self.claude_session_id = None
        self.ollama_model = model if (backend == "ollama" and model) else "gemma4:12b-mlx"
        self.ollama_history = [{"role": "system", "content": self.prompt_chat}]

        self.sock_lock = threading.Lock()
        self.active_sock = None
        self.in_turn = False

    def reset_session(self):
        self.claude_session_id = None
        self.ollama_history = [{"role": "system", "content": self.prompt_chat}]

    def model_choices(self) -> list:
        """Auswahlliste fuer /model ohne Argument (nummeriert, ohne Cursortasten)."""
        if self.backend == "claude":
            return ["default", "opus", "sonnet", "haiku"]
        if self.backend == "gemini":
            return ["default", "gemini-2.5-pro", "gemini-2.5-flash"]
        if self.backend == "ollama":
            names = []
            try:
                res = subprocess.run(["ollama", "list"], capture_output=True,
                                     text=True, timeout=10)
                for row in res.stdout.splitlines()[1:]:
                    if row.strip():
                        names.append(row.split()[0])
            except Exception:
                pass
            if self.ollama_model not in names:
                names.insert(0, self.ollama_model)
            return names
        return ["default"]

    def status_line(self) -> str:
        if self.backend == "ollama":
            m = self.ollama_model
        else:
            m = self.model if self.model else "default"
        sess = "aktiv" if (self.claude_session_id or len(self.ollama_history) > 1) else "neu"
        ag = "AN" if self.agent else "AUS"
        return f"Backend: {self.backend} | Modell: {m} | Agent-Gate: {ag} | Chat: {sess}"

    def execute_gate_rpc(self, op: str, arg: str, body: str = "") -> dict:
        """Send an in-band ENQ gate request over /x8 to q9ai and read ACK/NAK reply."""
        sock = self.active_sock
        if sock is None or not self.in_turn:
            return {"ok": False, "output": "Kein aktiver Q9-Chat-Kanal (/x8)."}

        op_u = op.upper()
        if op_u not in ("EXEC", "READ", "WRITE"):
            return {"ok": False, "output": f"Unbekannte Gate-Operation: {op}"}

        if self.native:
            header = f"{op_u} {sanitize_utf8(arg)}\r".encode("utf-8", errors="ignore")
        else:
            header = f"{op_u} {sanitize_ascii(arg)}\r".encode("ascii", errors="ignore")
        payload = bytearray(ENQ)
        payload.extend(header)
        if op_u == "WRITE":
            clean_body = body.replace("\r\n", "\n").replace("\n", "\r")
            payload.extend(clean_body.encode("utf-8" if self.native else "latin1", errors="replace"))
        payload.extend(EOT)

        print(f"[AI-Gate -> Q9] {op_u} {arg}", flush=True)
        with self.sock_lock:
            sock.sendall(bytes(payload))
            # Read response from q9ai: ACK (0x06) or NAK (0x15) followed by bytes until EOT (0x04)
            resp = bytearray()
            old_timeout = sock.gettimeout()
            sock.settimeout(180.0)
            try:
                while True:
                    chunk = sock.recv(1024)
                    if not chunk:
                        return {"ok": False, "output": "Verbindung zu Q9 waehrend Gate-Aufruf verloren."}
                    eot_pos = chunk.find(EOT)
                    if eot_pos >= 0:
                        resp.extend(chunk[:eot_pos])
                        break
                    resp.extend(chunk)
            finally:
                sock.settimeout(old_timeout)

        if not resp:
            return {"ok": False, "output": "Leere Antwort vom Q9-Gate."}

        status_byte = resp[0]
        text = decode_guest(bytes(resp[1:])).replace("\r\n", "\n").replace("\r", "\n")
        ok = (status_byte == ACK)
        print(f"[AI-Gate <- Q9] {'ACK' if ok else 'NAK'} ({len(text)} bytes)", flush=True)
        return {"ok": ok, "output": text}

    def handle_command(self, line: str, sock: socket.socket) -> bool:
        parts = line.strip().split(None, 1)
        cmd = parts[0].lower()
        arg = parts[1].strip() if len(parts) > 1 else ""

        wrap = StreamWrapper(sock, self.sock_lock, utf8=self.native)
        if cmd == "/hello":
            wrap.feed(f"[Q9-AI Bridge verbunden | {self.status_line()}]\n")
            wrap.finish()
            return True
        if cmd == "/status":
            wrap.feed(f"[{self.status_line()}]\n")
            wrap.finish()
            return True
        if cmd == "/clear":
            self.reset_session()
            wrap.feed("[Chat-Verlauf zurueckgesetzt.]\n")
            wrap.finish()
            return True
        if cmd == "/agent":
            v = arg.lower()
            if v in ("on", "an", "1", "true"):
                self.agent = True
                self.reset_session()
                wrap.feed(f"[Agent-Gate aktiviert -> {self.status_line()}]\n")
            elif v in ("off", "aus", "0", "false"):
                self.agent = False
                self.reset_session()
                wrap.feed(f"[Agent-Gate deaktiviert -> {self.status_line()}]\n")
            else:
                wrap.feed(f"[Nutzung: /agent on | off — aktuell: {'AN' if self.agent else 'AUS'}]\n")
            wrap.finish()
            return True
        if cmd == "/help":
            wrap.feed(
                "Q9-AI Befehle:\n"
                "  !<befehl>         - Direkt an die OS-9-Shell (z.B. !dir, !procs)\n"
                "  /agent on|off     - KI-Zugriff auf OS-9-Shell ein-/ausschalten\n"
                "  /gate ask|auto    - Gate-Abfrage [y/N/a] oder automatisch\n"
                "  /status           - Aktives Backend, Modell & Gate-Status\n"
                "  /clear            - Neuen Chat starten\n"
                "  /backend <name>   - Umschalten: claude | ollama | gemini\n"
                "  /model [nr|name]  - Ohne Argument: Liste, dann /model <nr>\n"
                "  /quit             - Programm beenden\n"
            )
            wrap.finish()
            return True
        if cmd == "/backend":
            b = arg.lower()
            if b in ("claude", "ollama", "gemini"):
                self.backend = b
                self.reset_session()
                wrap.feed(f"[Umgestellt -> {self.status_line()}]\n")
            else:
                wrap.feed("[Unbekanntes Backend. Verfuegbar: claude, ollama, gemini]\n")
            wrap.finish()
            return True
        if cmd == "/model":
            choices = self.model_choices()
            if not arg:
                cur = self.ollama_model if self.backend == "ollama" else (self.model or "default")
                wrap.feed(f"Modelle fuer {self.backend} (aktuell: {cur}):\n")
                for i, name in enumerate(choices, 1):
                    mark = " *" if name == cur else ""
                    wrap.feed(f"  {i}) {name}{mark}\n")
                wrap.feed("Auswahl: /model <nr> oder /model <name>\n")
                wrap.finish()
                return True
            if arg.isdigit():
                n = int(arg)
                if not 1 <= n <= len(choices):
                    wrap.feed(f"[Ungueltige Nummer {n} - erlaubt 1..{len(choices)}]\n")
                    wrap.finish()
                    return True
                arg = choices[n - 1]
            if arg.lower() == "default":
                self.model = ""
                if self.backend == "ollama":
                    self.ollama_model = "gemma4:12b-mlx"
            else:
                self.model = arg
                if self.backend == "ollama":
                    self.ollama_model = arg
            wrap.feed(f"[Modell gesetzt -> {self.status_line()}]\n")
            wrap.finish()
            return True
        return False

    def stream_claude(self, prompt: str, wrap: StreamWrapper):
        cmd = [
            "claude", "-p",
            "--output-format", "stream-json",
            "--verbose",
            "--include-partial-messages",
        ]
        if self.agent:
            cmd.extend([
                "--tools", "Bash",
                "--allowedTools", f"Bash(python3 {GATE_TOOL}*)",
            ])
        else:
            cmd.extend(["--tools", ""])

        if self.model:
            cmd.extend(["--model", self.model])

        first_turn = self.claude_session_id is None
        if first_turn:
            self.claude_session_id = str(uuid.uuid4())
            cmd.extend(["--session-id", self.claude_session_id])
            cmd.extend([
                "--system-prompt",
                self.prompt_agent if self.agent else self.prompt_chat,
            ])
        else:
            cmd.extend(["--resume", self.claude_session_id])

        cmd.append(prompt)

        proc = subprocess.Popen(
            cmd,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        got_delta = False
        fallback_result = ""
        try:
            for raw_line in proc.stdout:
                raw_line = raw_line.strip()
                if not raw_line:
                    continue
                try:
                    ev = json.loads(raw_line)
                except json.JSONDecodeError:
                    continue
                etype = ev.get("type")
                if etype == "stream_event":
                    inner = ev.get("event", {})
                    if inner.get("type") == "content_block_delta":
                        delta = inner.get("delta", {})
                        if delta.get("type") == "text_delta":
                            txt = delta.get("text", "")
                            if txt:
                                got_delta = True
                                wrap.feed(txt)
                elif etype == "result":
                    res = ev.get("result")
                    if isinstance(res, str):
                        fallback_result = res
                    if ev.get("is_error"):
                        self.claude_session_id = None
            proc.wait(timeout=15)
            if not got_delta:
                if fallback_result:
                    wrap.feed(fallback_result)
                else:
                    err = proc.stderr.read().strip()
                    wrap.feed(f"[Claude Fehler (Exit {proc.returncode}): {err[:200]}]\n")
                    self.claude_session_id = None
        except Exception as exc:
            proc.kill()
            wrap.feed(f"[Claude Bridge Fehler: {exc}]\n")
            self.claude_session_id = None

    def stream_ollama(self, prompt: str, wrap: StreamWrapper):
        self.ollama_history.append({"role": "user", "content": prompt})
        payload = json.dumps({
            "model": self.ollama_model,
            "messages": self.ollama_history,
            "stream": True,
        }).encode("utf-8")
        req = urllib.request.Request(
            "http://127.0.0.1:11434/api/chat",
            data=payload,
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        full_reply = []
        try:
            with urllib.request.urlopen(req, timeout=120) as resp:
                for raw_line in resp:
                    raw_line = raw_line.decode("utf-8", errors="ignore").strip()
                    if not raw_line:
                        continue
                    obj = json.loads(raw_line)
                    chunk = obj.get("message", {}).get("content", "")
                    if chunk:
                        full_reply.append(chunk)
                        wrap.feed(chunk)
                    if obj.get("done"):
                        break
            self.ollama_history.append({"role": "assistant", "content": "".join(full_reply)})
        except Exception as exc:
            wrap.feed(f"[Ollama Fehler: {exc}]\n")

    def stream_gemini(self, prompt: str, wrap: StreamWrapper):
        cmd = ["gemini", "-p", f"{self.prompt_chat}\n\nFrage: {prompt}"]
        if self.model:
            cmd.extend(["-m", self.model])
        try:
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
            out = res.stdout.strip()
            if out:
                wrap.feed(out)
            else:
                wrap.feed(f"[Gemini Fehler: {res.stderr.strip()[:200]}]\n")
        except Exception as exc:
            wrap.feed(f"[Gemini Bridge Fehler: {exc}]\n")

    def process_line(self, line: str, sock: socket.socket):
        line = line.strip()
        if not line:
            with self.sock_lock:
                sock.sendall(EOT)
            return
        if line.startswith("/"):
            if self.handle_command(line, sock):
                return

        print(f"[Q9 -> {self.backend}] {line}", flush=True)
        self.active_sock = sock
        self.in_turn = True
        wrap = StreamWrapper(sock, self.sock_lock, utf8=self.native)
        try:
            if self.backend == "claude":
                self.stream_claude(line, wrap)
            elif self.backend == "ollama":
                self.stream_ollama(line, wrap)
            elif self.backend == "gemini":
                self.stream_gemini(line, wrap)
            else:
                wrap.feed(f"[Unbekanntes Backend: {self.backend}]\n")
            wrap.finish()
        finally:
            self.in_turn = False


def start_rpc_server(bridge: AIBridge, rpc_port: int):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", rpc_port))
    srv.listen(4)
    print(f"[Q9-AI Gate RPC] Lauscht lokal auf 127.0.0.1:{rpc_port}", flush=True)

    def serve():
        while True:
            try:
                conn, _ = srv.accept()
                buf = bytearray()
                while True:
                    c = conn.recv(4096)
                    if not c:
                        break
                    buf.extend(c)
                    if b"\n" in c:
                        break
                if buf:
                    req = json.loads(buf.split(b"\n", 1)[0].decode("utf-8", errors="replace"))
                    res = bridge.execute_gate_rpc(
                        req.get("op", ""),
                        req.get("arg", ""),
                        req.get("body", ""),
                    )
                    conn.sendall((json.dumps(res) + "\n").encode("utf-8"))
                conn.close()
            except Exception as exc:
                print(f"[Q9-AI Gate RPC Fehler] {exc}", flush=True)

    t = threading.Thread(target=serve, daemon=True)
    t.start()


def run_bridge(host: str, port: int, rpc_port: int, backend: str, model: str, agent: bool,
               native: bool = False):
    bridge = AIBridge(backend=backend, model=model, agent=agent, native=native)
    start_rpc_server(bridge, rpc_port)
    print(f"[Q9-AI Bridge] Startet ({bridge.status_line()}), Ziel {host}:{port}", flush=True)

    while True:
        sock = None
        try:
            sock = socket.create_connection((host, port), timeout=5)
            sock.settimeout(None)
            bridge.active_sock = sock
            print(f"[Q9-AI Bridge] Verbunden mit Q9-Flux auf {host}:{port}", flush=True)
            buf = bytearray()
            while True:
                data = sock.recv(1024)
                if not data:
                    print("[Q9-AI Bridge] Verbindung vom Emulator geschlossen.", flush=True)
                    break
                for b in data:
                    if b in (10, 13):
                        if buf:
                            line = decode_guest(bytes(buf))
                            buf.clear()
                            bridge.process_line(line, sock)
                    elif b >= 32 or b == 9:
                        buf.append(b)
        except (ConnectionRefusedError, TimeoutError, OSError):
            time.sleep(1.0)
        except KeyboardInterrupt:
            print("\n[Q9-AI Bridge] Beendet.", flush=True)
            return
        finally:
            bridge.active_sock = None
            if sock is not None:
                try:
                    sock.close()
                except OSError:
                    pass


def main():
    parser = argparse.ArgumentParser(description="Q9-Flux AI Console Bridge")
    parser.add_argument("--host", default=os.environ.get("Q9_AI_HOST", "127.0.0.1"))
    parser.add_argument("--port", type=int, default=int(os.environ.get("Q9_AI_PORT", "2099")))
    parser.add_argument("--rpc-port", type=int, default=int(os.environ.get("Q9_GATE_RPC_PORT", "2098")))
    parser.add_argument("--backend", default=os.environ.get("Q9_AI_BACKEND", "claude"),
                        choices=["claude", "ollama", "gemini"])
    parser.add_argument("--model", default=os.environ.get("Q9_AI_MODEL", ""))
    parser.add_argument("--no-agent", action="store_true", help="Start with Agent-Gate disabled")
    parser.add_argument("--native", action="store_true",
                        help="Q9 is a 64-bit system such as the Pi 400: UTF-8 and matching instructions")
    args = parser.parse_args()
    run_bridge(args.host, args.port, args.rpc_port, args.backend, args.model, not args.no_agent,
               args.native)


if __name__ == "__main__":
    main()
