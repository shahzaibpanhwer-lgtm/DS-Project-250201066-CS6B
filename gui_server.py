#!/usr/bin/env python3
"""ChessTrie Web GUI — lightweight server wrapping the C++ engine."""

import http.server
import json
import os
import subprocess
import sys
import threading

PORT = 8080
PROJECT_DIR = os.path.dirname(os.path.abspath(__file__))
EXE = os.path.join(PROJECT_DIR, "build", "chesstrie.exe")
DATA = os.path.join(PROJECT_DIR, "data", "processed", "games_100k.uci")


class Engine:
    def __init__(self):
        self.proc = None
        self.lock = threading.Lock()

    def start(self):
        self.proc = subprocess.Popen(
            [EXE, "--data", DATA, "--top", "10"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            cwd=PROJECT_DIR,
        )
        self._read_until_prompt()

    def _read_until_prompt(self):
        buf = []
        while True:
            ch = self.proc.stdout.read(1)
            if not ch:
                break
            buf.append(ch.decode("utf-8", errors="replace"))
            text = "".join(buf)
            if text.endswith("\n> "):
                return text[:-3]
        return "".join(buf)

    def query(self, moves_str):
        with self.lock:
            if self.proc is None or self.proc.poll() is not None:
                self.start()
            cmd = moves_str.strip() if moves_str.strip() else "start"
            self.proc.stdin.write((cmd + "\n").encode())
            self.proc.stdin.flush()
            return self._read_until_prompt()


engine = Engine()


class Handler(http.server.SimpleHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/" or self.path == "/index.html":
            self.path = "/gui.html"
            return http.server.SimpleHTTPRequestHandler.do_GET(self)
        if self.path == "/api/query":
            self._handle_query("")
            return
        if self.path.startswith("/api/query?moves="):
            moves = self.path.split("moves=", 1)[1]
            from urllib.parse import unquote
            moves = unquote(moves)
            self._handle_query(moves)
            return
        return http.server.SimpleHTTPRequestHandler.do_GET(self)

    def _handle_query(self, moves):
        try:
            raw = engine.query(moves)
            result = parse_output(raw, moves)
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(json.dumps(result).encode())
        except Exception as e:
            self.send_response(500)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(json.dumps({"error": str(e)}).encode())

    def log_message(self, fmt, *args):
        pass


def parse_output(raw, moves_input):
    lines = raw.strip().split("\n")
    board_lines = []
    structures = []
    top_moves_trie = []
    top_moves_hash = []
    transpositions = 0
    position_label = ""
    in_board = False
    in_trie = False
    in_hash = False
    side_to_move = "White"

    for line in lines:
        stripped = line.strip()
        if "Position after" in stripped:
            position_label = stripped.replace("Position after ", "")
        if stripped and len(stripped) >= 15 and stripped[0].isdigit() and "  " in stripped[:5]:
            parts = stripped.split(None, 1)
            if len(parts) == 2 and len(parts[1].replace(" ", "")) == 8:
                rank_num = parts[0]
                pieces = parts[1].strip().split()
                if len(pieces) == 8:
                    board_lines.append({"rank": int(rank_num), "pieces": pieces})
                    in_board = True
                    continue
        if "to move" in stripped:
            if "White to move" in stripped:
                side_to_move = "White"
            else:
                side_to_move = "Black"
        if "array (move order)" in stripped or "trie  (move order)" in stripped or "hash  (position)" in stripped:
            parts = stripped.split()
            name_end = 2 if "move" in parts[1] else 1
            name = " ".join(parts[:name_end])
            nums = [p.replace(",", "").replace("%", "") for p in parts]
            games = 0
            white_pct = draw_pct = black_pct = 0.0
            query_time = ""
            for i, p in enumerate(nums):
                try:
                    val = int(p)
                    if val > 100 and games == 0:
                        games = val
                except ValueError:
                    pass
                try:
                    val = float(p)
                    if 0 < val < 100 and "%" in parts[i]:
                        if white_pct == 0:
                            white_pct = val
                        elif draw_pct == 0:
                            draw_pct = val
                        elif black_pct == 0:
                            black_pct = val
                except ValueError:
                    pass
            for i, p in enumerate(parts):
                if p in ("ms", "us"):
                    query_time = parts[i-1] + " " + p
            structures.append({
                "name": name,
                "games": games,
                "white": white_pct,
                "draw": draw_pct,
                "black": black_pct,
                "time": query_time
            })
        if "found" in stripped and "more game" in stripped:
            for w in stripped.split():
                w2 = w.replace(",", "")
                if w2.isdigit():
                    transpositions = int(w2)
                    break
        if "Most played next moves - trie" in stripped:
            in_trie = True
            in_hash = False
            continue
        if "Most played next moves - hash" in stripped:
            in_hash = True
            in_trie = False
            continue
        if (in_trie or in_hash) and stripped and stripped[0].isdigit() and "." in stripped[:4]:
            parts = stripped.split()
            if len(parts) >= 4:
                move = parts[1]
                games_count = 0
                white_score = 0.0
                for p in parts:
                    p2 = p.replace(",", "")
                    if p2.isdigit() and int(p2) > 0:
                        games_count = int(p2)
                        break
                for p in parts:
                    if p.endswith("%"):
                        try:
                            pct_str = "".join(c for c in p if c in "0123456789.")
                            white_score = float(pct_str)
                        except ValueError:
                            pass
                pct_of_total = ""
                for i, p in enumerate(parts):
                    if p.startswith("("):
                        pct_of_total = p.strip("()")
                entry = {"move": move, "games": games_count, "white_score": white_score, "pct": pct_of_total}
                if in_trie:
                    top_moves_trie.append(entry)
                else:
                    top_moves_hash.append(entry)
        if stripped == "" and (in_trie or in_hash):
            in_trie = False
            in_hash = False

    board_grid = []
    for rank in range(8, 0, -1):
        row = []
        for bl in board_lines:
            if bl["rank"] == rank:
                row = bl["pieces"]
                break
        if not row:
            row = ["."] * 8
        board_grid.append(row)

    return {
        "position": position_label,
        "side_to_move": side_to_move,
        "board": board_grid,
        "structures": structures,
        "transpositions": transpositions,
        "top_moves_trie": top_moves_trie,
        "top_moves_hash": top_moves_hash,
        "moves_input": moves_input,
    }


if __name__ == "__main__":
    os.chdir(PROJECT_DIR)
    print(f"Starting ChessTrie engine...")
    engine.start()
    print(f"Engine ready. Starting web server on http://localhost:{PORT}")
    print(f"Open your browser to: http://localhost:{PORT}")
    server = http.server.HTTPServer(("", PORT), Handler)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nShutting down.")
        if engine.proc:
            engine.proc.terminate()
