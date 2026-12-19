// ChessTrie web interface - drawing and clicks only.
//
// Every answer (board position, statistics, next moves) comes from the C++
// server, src/web_server.cpp, which queries the three data structures:
//
//   GET /api/info                    sizes of the structures
//   GET /api/query?moves=e2e4,e7e5   position after those moves
//
// This file never decides chess rules: the moves it lets you click are
// exactly the moves the hash table says were played from this position.

"use strict";

// ---- state ----------------------------------------------------------------
const state = {
  line: [],          // every move of the current line, including "future" ones
  ply: 0,            // how many of them are on the board now
  flipped: false,    // Black at the bottom?
  selected: null,    // square index (0 = a1) of the clicked piece, or null
  answer: null,      // last /api/query answer
  request: 0,        // counter, to ignore answers that arrive out of order
};

const FILES = "abcdefgh";
// Solid glyphs for both sides; CSS colours them. U+FE0E asks for the text
// form of the pawn, which some systems would otherwise draw as an emoji.
const GLYPH = { k: "\u265A", q: "\u265B", r: "\u265C", b: "\u265D", n: "\u265E", p: "\u265F\uFE0E" };
const NAME = { k: "king", q: "queen", r: "rook", b: "bishop", n: "knight", p: "pawn" };
const STRUCT = {
  array: { label: "Array", desc: "linear scan, move order" },
  trie:  { label: "Trie",  desc: "move-sequence tree" },
  hash:  { label: "Hash table", desc: "Zobrist key, position" },
};

const $ = (id) => document.getElementById(id);

// ---- helpers --------------------------------------------------------------
function squareName(sq) { return FILES[sq % 8] + (Math.floor(sq / 8) + 1); }
function squareIndex(name) { return (name.charCodeAt(1) - 49) * 8 + (name.charCodeAt(0) - 97); }
function fmt(n) { return n.toLocaleString("en-US"); }
function pct(part, whole) { return whole ? (100 * part / whole) : 0; }

function timeText(us) {
  if (us >= 1000) return (us / 1000).toFixed(2) + " ms";
  if (us >= 100) return us.toFixed(0) + " µs";
  return us.toFixed(2) + " µs";
}

// FEN piece placement -> array of 64 ("" or e.g. "P", "n"), index 0 = a1.
function parseFen(fen) {
  const board = new Array(64).fill("");
  const rows = fen.split(" ")[0].split("/");
  rows.forEach((row, i) => {
    const rank = 7 - i;
    let file = 0;
    for (const ch of row) {
      if (ch >= "1" && ch <= "8") file += Number(ch);
      else board[rank * 8 + file++] = ch;
    }
  });
  return board;
}

function currentBoard() {
  return state.answer ? parseFen(state.answer.fen) : parseFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR");
}

// Moves the hash table says were played from here (the trie's list is
// always a subset of these: the same position, but one move order only).
function playableMoves() {
  return state.answer && state.answer.ok ? state.answer.hash_next.map((c) => c.move) : [];
}

// ---- talking to the C++ server ----------------------------------------------
async function loadInfo() {
  try {
    const info = await (await fetch("/api/info")).json();
    $("dataset").textContent =
      `${fmt(info.games)} real games from ${info.data} · indexed by three C++ data structures`;
    $("sizes").innerHTML = info.structures.map((s) => `
      <tr>
        <td><span class="sname"><span class="dot ${s.name}"></span>${STRUCT[s.name].label}</span></td>
        <td class="num">${fmt(s.entries)}</td>
        <td class="num">${s.memory_mb.toFixed(1)} MB</td>
        <td class="num">${s.build_ms < 10 ? s.build_ms.toFixed(1) : fmt(Math.round(s.build_ms))} ms</td>
      </tr>`).join("");
    const h = info.hash;
    $("hashinfo").textContent =
      `Hash table: ${fmt(h.slots)} slots, load factor ${h.load.toFixed(2)}, ` +
      `${h.rehashes} rehashes while building, longest run of full slots ${h.longest_cluster}. ` +
      `Process peak memory ${info.peak_mb.toFixed(0)} MB.`;
  } catch (e) {
    showError("Cannot reach the C++ engine. Is ./build/chesstrie --web still running?");
  }
}

async function query() {
  const id = ++state.request;
  const moves = state.line.slice(0, state.ply);
  try {
    const res = await fetch("/api/query?moves=" + moves.join(","));
    const answer = await res.json();
    if (id !== state.request) return;            // a newer click already won
    if (!answer.ok) {
      showError(answer.error);
      return;
    }
    hideError();
    state.answer = answer;
    state.selected = null;
    location.hash = moves.join(",");
    render();
  } catch (e) {
    if (id === state.request)
      showError("Cannot reach the C++ engine. Is ./build/chesstrie --web still running?");
  }
}

function showError(text) { $("error").textContent = text; $("error").hidden = false; }
function hideError() { $("error").hidden = true; }

// ---- moving ---------------------------------------------------------------
function play(move) {
  if (state.ply < state.line.length && state.line[state.ply] === move) {
    state.ply++;                                   // same as the line ahead: just step forward
  } else {
    state.line = state.line.slice(0, state.ply);   // a new branch replaces the old future
    state.line.push(move);
    state.ply = state.line.length;
  }
  query();
}

function goTo(ply) {
  state.ply = Math.max(0, Math.min(ply, state.line.length));
  query();
}

function clickSquare(sq) {
  const moves = playableMoves();
  if (state.selected !== null) {
    const from = squareName(state.selected), to = squareName(sq);
    // Several moves can share from/to (promotions): hash_next is sorted by
    // games, so the first match is the most played one.
    const move = moves.find((m) => m.slice(0, 2) === from && m.slice(2, 4) === to);
    if (move) { play(move); return; }
  }
  const name = squareName(sq);
  const canMove = moves.some((m) => m.slice(0, 2) === name);
  state.selected = canMove && state.selected !== sq ? sq : null;
  renderBoard();
}

// ---- drawing --------------------------------------------------------------
function render() {
  renderBoard();
  renderMoveList();
  renderResults();
  renderNext("trie-next", state.answer.trie_next, state.answer.results[1].games);
  renderNext("hash-next", state.answer.hash_next, state.answer.results[2].games);
}

function renderBoard(preview) {
  const board = currentBoard();
  const moves = playableMoves();
  const last = state.ply > 0 ? state.line[state.ply - 1] : null;
  const fromSquares = new Set(moves.map((m) => m.slice(0, 2)));
  const targets = new Set(state.selected === null ? [] :
    moves.filter((m) => m.slice(0, 2) === squareName(state.selected)).map((m) => m.slice(2, 4)));

  const el = $("board");
  el.innerHTML = "";
  for (let row = 0; row < 8; row++) {
    for (let col = 0; col < 8; col++) {
      const rank = state.flipped ? row : 7 - row;
      const file = state.flipped ? 7 - col : col;
      const sq = rank * 8 + file;
      const name = squareName(sq);
      const piece = board[sq];

      const cell = document.createElement("button");
      cell.className = "sq " + ((rank + file) % 2 ? "light" : "dark");
      cell.type = "button";
      if (last && (name === last.slice(0, 2) || name === last.slice(2, 4))) cell.classList.add("last");
      if (preview && (name === preview.slice(0, 2) || name === preview.slice(2, 4))) cell.classList.add("preview");
      if (state.selected === sq) cell.classList.add("selected");
      if (fromSquares.has(name)) cell.classList.add("movable");
      if (targets.has(name)) cell.classList.add("target");
      if (piece) cell.classList.add("occupied");

      let label = name;
      if (piece) {
        const white = piece === piece.toUpperCase();
        const span = document.createElement("span");
        span.className = "piece " + (white ? "w" : "b");
        span.textContent = GLYPH[piece.toLowerCase()];
        cell.appendChild(span);
        label += `, ${white ? "white" : "black"} ${NAME[piece.toLowerCase()]}`;
      }
      if (targets.has(name)) label += ", move here";
      cell.setAttribute("aria-label", label);

      if (col === 0) cell.insertAdjacentHTML("beforeend", `<span class="coord rank">${rank + 1}</span>`);
      if (row === 7) cell.insertAdjacentHTML("beforeend", `<span class="coord file">${FILES[file]}</span>`);

      cell.addEventListener("click", () => clickSquare(sq));
      el.appendChild(cell);
    }
  }

  const a = state.answer;
  let turn = a && a.white_to_move ? "White to move" : "Black to move";
  if (a && a.ok && a.hash_next.length === 0)
    turn += " · no game in the dataset continued from here";
  $("turn").textContent = turn;
  $("btn-back").disabled = $("btn-start").disabled = state.ply === 0;
  $("btn-forward").disabled = state.ply >= state.line.length;
}

function renderMoveList() {
  const ol = $("movelist");
  if (state.line.length === 0) {
    ol.innerHTML = `<li class="empty">Starting position. Click a piece to begin.</li>`;
    return;
  }
  ol.innerHTML = "";
  state.line.forEach((move, i) => {
    if (i % 2 === 0) ol.insertAdjacentHTML("beforeend", `<li class="num">${i / 2 + 1}.</li>`);
    const li = document.createElement("li");
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = move;
    if (i + 1 === state.ply) b.classList.add("current");
    if (i >= state.ply) b.classList.add("future");
    b.addEventListener("click", () => goTo(i + 1));
    li.appendChild(b);
    ol.appendChild(li);
  });
}

function wdl(s) {
  const n = s.games || 1;
  const w = pct(s.white, n), d = pct(s.draws, n), b = pct(s.black, n);
  return `
    <div class="wdl-bar" role="img"
         aria-label="White ${w.toFixed(1)}%, draw ${d.toFixed(1)}%, Black ${b.toFixed(1)}%">
      <span class="w" style="flex:${s.white}"></span>
      <span class="d" style="flex:${s.draws}"></span>
      <span class="b" style="flex:${s.black}"></span>
    </div>
    <div class="wdl-text">${w.toFixed(1)}% · ${d.toFixed(1)}% · ${b.toFixed(1)}%</div>`;
}

function renderResults() {
  const results = state.answer.results;
  $("results").innerHTML = results.map((r) => `
    <tr>
      <td><span class="sname"><span class="dot ${r.name}"></span>
          <span>${STRUCT[r.name].label}<small>${STRUCT[r.name].desc}</small></span></span></td>
      <td class="num">${fmt(r.games)}</td>
      <td class="wdl">${r.games ? wdl(r) : '<span class="share">no games</span>'}</td>
      <td class="num ${r.micros >= 100 ? "time-slow" : ""}">${timeText(r.micros)}</td>
    </tr>`).join("");

  const trie = results[1].games, hash = results[2].games;
  const array = results[0];
  let note = "";
  if (hash > trie) {
    note = `<b>Transposition found:</b> the hash table counts ${fmt(hash - trie)} more ` +
           `game${hash - trie === 1 ? "" : "s"} that reached this same position through a ` +
           `different move order. The array and the trie cannot see them.`;
  }
  if (array.micros > 0 && results[2].micros > 0 && hash > 0) {
    const speedup = array.micros / results[2].micros;
    if (speedup >= 10)
      note += (note ? "<br>" : "") +
        `On this query the hash table answered about <b>${fmt(Math.round(speedup))}×</b> ` +
        `faster than scanning the array of all games.`;
  }
  $("transposition").innerHTML = note;
}

function renderNext(id, list, total) {
  const tbody = $(id);
  const shown = list.slice(0, 8);
  if (shown.length === 0) {
    tbody.innerHTML = `<tr><td class="none">No game continued from here.</td></tr>`;
    return;
  }
  const board = currentBoard();
  tbody.innerHTML = "";
  shown.forEach((c) => {
    const piece = board[squareIndex(c.move.slice(0, 2))];
    const glyph = piece ? GLYPH[piece.toLowerCase()] : "";
    const tr = document.createElement("tr");
    tr.tabIndex = 0;
    tr.setAttribute("aria-label", `Play ${c.move}, ${c.games} games`);
    tr.innerHTML = `
      <td class="mv"><span class="glyph">${glyph}</span>${c.move.slice(0, 2)}–${c.move.slice(2)}</td>
      <td class="num">${fmt(c.games)}<div class="share">${pct(c.games, total).toFixed(1)}%</div></td>
      <td class="wdl">${wdl(c)}</td>`;
    tr.addEventListener("click", () => play(c.move));
    tr.addEventListener("keydown", (e) => { if (e.key === "Enter") play(c.move); });
    tr.addEventListener("mouseenter", () => renderBoard(c.move));
    tr.addEventListener("mouseleave", () => renderBoard());
    tr.addEventListener("focus", () => renderBoard(c.move));
    tr.addEventListener("blur", () => renderBoard());
    tbody.appendChild(tr);
  });
}

// ---- controls ---------------------------------------------------------------
$("btn-start").addEventListener("click", () => goTo(0));
$("btn-back").addEventListener("click", () => goTo(state.ply - 1));
$("btn-forward").addEventListener("click", () => goTo(state.ply + 1));
$("btn-flip").addEventListener("click", () => { state.flipped = !state.flipped; renderBoard(); });

$("typein").addEventListener("submit", (e) => {
  e.preventDefault();
  const moves = $("typein-text").value.trim().toLowerCase().split(/[\s,]+/).filter(Boolean);
  state.line = moves;
  state.ply = moves.length;
  query();
});

document.addEventListener("keydown", (e) => {
  if (e.target.tagName === "INPUT") return;
  if (e.key === "ArrowLeft") goTo(state.ply - 1);
  else if (e.key === "ArrowRight") goTo(state.ply + 1);
  else if (e.key === "Home") goTo(0);
  else if (e.key === "f" || e.key === "F") { state.flipped = !state.flipped; renderBoard(); }
});

// ---- start ------------------------------------------------------------------
// A position in the address bar (#e2e4,e7e5) is restored on reload.
const saved = decodeURIComponent(location.hash.slice(1)).split(",").filter(Boolean);
state.line = saved;
state.ply = saved.length;
loadInfo();
query();
