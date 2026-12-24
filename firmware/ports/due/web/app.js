(() => {
  'use strict';

  const START_FEN = 'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1';
  const GLYPH = { k: '♚', q: '♛', r: '♜', b: '♝', n: '♞', p: '♟' };
  const PIECE_NAME = { p: 'peón', n: 'caballo', b: 'alfil', r: 'torre', q: 'dama', k: 'rey' };

  const S = {
    fen: START_FEN,
    board: {},
    turn: 'w',
    status: 0,
    check: 0,
    over: false,
    selected: null,
    targets: [],
    flipped: false,
    history: [],
    moves: [],
    mode: 'hvm',
    level: 3,
    humanSide: 'w',
    thinking: false,
    busy: false,
    connected: false,
    port: null,
    writer: null,
    reader: null,
    transport: null,
    message: '',
  };

  let pending = null;
  let readBuffer = '';
  let engineTimer = null;
  let squareEls = new Map();
  let builtFlipped = null;

  const $ = (id) => document.getElementById(id);
  const ui = {
    board: $('board'),
    conn: $('conn'),
    connect: $('connect'),
    mode: $('mode'),
    level: $('level'),
    sideField: $('sideField'),
    side: $('side'),
    newBtn: $('new'),
    flip: $('flip'),
    undo: $('undo'),
    status: $('status'),
    hint: $('hint'),
    moves: $('moves'),
  };

  function parseFen(fen) {
    const parts = fen.trim().split(/\s+/);
    const board = {};
    const rows = parts[0].split('/');
    for (let r = 0; r < 8; r++) {
      let f = 0;
      for (const ch of rows[r]) {
        if (ch >= '1' && ch <= '8') {
          f += Number(ch);
        } else {
          board[String.fromCharCode(97 + f) + (8 - r)] = ch;
          f++;
        }
      }
    }
    return { board, turn: parts[1] };
  }

  function parseReply(line) {
    const parts = line.trim().split(/\s+/);
    const kind = parts[0];
    if (kind === 'pong') return { kind };
    if (kind === 'pos') {
      return { kind, status: Number(parts[1]), check: Number(parts[2]), fen: parts.slice(3).join(' ') };
    }
    if (kind === 'ok' || kind === 'best') {
      return { kind, move: parts[1], status: Number(parts[2]), check: Number(parts[3]), fen: parts.slice(4).join(' ') };
    }
    if (kind === 'moves') return { kind, targets: parts.slice(2) };
    if (kind === 'err') return { kind, code: parts[1] || 'error' };
    return { kind: 'unknown' };
  }

  function findKing(color) {
    const k = color === 'w' ? 'K' : 'k';
    for (const sq in S.board) if (S.board[sq] === k) return sq;
    return null;
  }

  function pieceLabel(piece) {
    const white = piece === piece.toUpperCase();
    return (white ? 'blanco ' : 'negro ') + PIECE_NAME[piece.toLowerCase()];
  }

  function buildBoard() {
    ui.board.innerHTML = '';
    squareEls = new Map();
    const ranks = S.flipped ? [1, 2, 3, 4, 5, 6, 7, 8] : [8, 7, 6, 5, 4, 3, 2, 1];
    const files = S.flipped ? ['h', 'g', 'f', 'e', 'd', 'c', 'b', 'a'] : ['a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'];
    for (const r of ranks) {
      for (const f of files) {
        const sq = f + r;
        const btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'sq ' + (((f.charCodeAt(0) - 97) + r) % 2 ? 'dark' : 'light');
        btn.addEventListener('click', () => onSquareClick(sq));
        const pieceEl = document.createElement('span');
        pieceEl.className = 'piece';
        btn.appendChild(pieceEl);
        if (r === ranks[ranks.length - 1]) {
          const cf = document.createElement('span');
          cf.className = 'coord file';
          cf.textContent = f;
          btn.appendChild(cf);
        }
        if (f === files[0]) {
          const cr = document.createElement('span');
          cr.className = 'coord rank';
          cr.textContent = r;
          btn.appendChild(cr);
        }
        ui.board.appendChild(btn);
        squareEls.set(sq, btn);
      }
    }
    builtFlipped = S.flipped;
  }

  function render() {
    if (builtFlipped !== S.flipped || squareEls.size !== 64) buildBoard();
    const lastMove = S.moves.length ? S.moves[S.moves.length - 1] : null;
    const lastFrom = lastMove ? lastMove.slice(0, 2) : null;
    const lastTo = lastMove ? lastMove.slice(2, 4) : null;
    const checkSq = S.check ? findKing(S.turn) : null;
    for (const [sq, btn] of squareEls) {
      const piece = S.board[sq];
      btn.classList.toggle('sel', S.selected === sq);
      btn.classList.toggle('target', S.targets.includes(sq));
      btn.classList.toggle('capture', S.targets.includes(sq) && Boolean(piece));
      btn.classList.toggle('last', sq === lastFrom || sq === lastTo);
      btn.classList.toggle('check', sq === checkSq);
      btn.setAttribute('aria-label', sq + ', ' + (piece ? pieceLabel(piece) : 'vacía'));
      btn.setAttribute('aria-pressed', S.selected === sq ? 'true' : 'false');
      const pieceEl = btn.firstElementChild;
      if (piece) {
        pieceEl.textContent = GLYPH[piece.toLowerCase()];
        pieceEl.className = 'piece ' + (piece === piece.toUpperCase() ? 'w' : 'b');
      } else {
        pieceEl.textContent = '';
        pieceEl.className = 'piece';
      }
    }
  }

  function renderMoves() {
    if (!S.moves.length) {
      ui.moves.innerHTML = '<span class="muted">Aún no hay jugadas.</span>';
      return;
    }
    let html = '';
    for (let i = 0; i < S.moves.length; i += 2) {
      html += '<span class="mv"><span class="num">' + (i / 2 + 1) + '.</span> ' +
        S.moves[i] + ' ' + (S.moves[i + 1] || '') + '</span>';
    }
    ui.moves.innerHTML = html;
    ui.moves.scrollTop = ui.moves.scrollHeight;
  }

  function markGroup(box, attr, value) {
    box.querySelectorAll('button[' + attr + ']').forEach((b) => {
      const on = b.getAttribute(attr) === String(value);
      b.classList.toggle('on', on);
      b.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
  }

  function updateUI() {
    ui.conn.textContent = S.connected ? 'Due conectada' : 'Desconectada';
    ui.conn.classList.toggle('on', S.connected);
    ui.connect.disabled = S.connected || S.busy;
    ui.connect.textContent = S.connected ? 'Due conectada' : (S.busy ? 'Conectando…' : 'Conectar Due (USB)');
    ui.sideField.hidden = S.mode !== 'hvm';
    markGroup(ui.mode, 'data-mode', S.mode);
    markGroup(ui.level, 'data-level', S.level);
    markGroup(ui.side, 'data-side', S.humanSide);

    const blocked = !S.connected || S.thinking || S.busy;
    ui.newBtn.disabled = blocked;
    ui.undo.disabled = blocked || !S.history.length || S.mode === 'mvm';
    for (const box of [ui.mode, ui.level, ui.side]) {
      box.querySelectorAll('button').forEach((b) => { b.disabled = S.busy; });
    }

    let text;
    if (!S.connected) {
      text = S.busy ? 'Conectando con la Due…' : 'Conecta la Due por el USB nativo y pulsa «Conectar».';
    } else if (S.over) {
      const names = { 1: 'Jaque mate.', 2: 'Ahogado: tablas.', 3: 'Tablas por la regla de 50 jugadas.', 4: 'Tablas por repetición.' };
      text = names[S.status] || 'Tablas.';
    } else if (S.thinking) {
      text = 'La Due piensa (nivel ' + S.level + ')…';
    } else {
      const side = S.turn === 'w' ? 'blancas' : 'negras';
      if (S.mode === 'hvm') {
        const mine = S.turn === S.humanSide;
        text = (S.check ? 'Jaque · ' : '') + (mine ? 'Tu turno (' + side + ')' : 'Turno de la máquina (' + side + ')');
      } else if (S.mode === 'mvm') {
        text = (S.check ? 'Jaque · ' : '') + 'Máquina vs máquina · ' + side;
      } else {
        text = (S.check ? 'Jaque · ' : '') + 'Turno: ' + side;
      }
    }
    ui.status.textContent = text;
    ui.hint.textContent = S.message;
    ui.hint.hidden = !S.message;
    renderMoves();
  }

  function refresh() {
    render();
    updateUI();
  }

  async function requestHttp(cmd, timeoutMs) {
    const ctrl = new AbortController();
    const timer = setTimeout(() => ctrl.abort(), timeoutMs);
    try {
      const res = await fetch('api/cmd?line=' + encodeURIComponent(cmd), {
        cache: 'no-store',
        signal: ctrl.signal,
      });
      if (!res.ok) throw new Error('servidor ' + res.status);
      const line = (await res.text()).trim();
      if (!line) throw new Error('sin respuesta de la Due');
      return line;
    } catch (err) {
      if (err && err.name === 'AbortError') throw new Error('sin respuesta de la Due');
      throw err;
    } finally {
      clearTimeout(timer);
    }
  }

  function request(cmd, timeoutMs = 6000) {
    if (S.transport === 'http') return requestHttp(cmd, timeoutMs);
    return new Promise((resolve, reject) => {
      if (!S.connected || !S.writer) {
        reject(new Error('sin conexión'));
        return;
      }
      if (pending) {
        reject(new Error('ocupado'));
        return;
      }
      const timer = setTimeout(() => {
        pending = null;
        reject(new Error('sin respuesta de la Due'));
      }, timeoutMs);
      pending = { resolve, reject, timer };
      S.writer.write(new TextEncoder().encode(cmd + '\n')).catch((err) => {
        if (pending) {
          clearTimeout(pending.timer);
          pending = null;
        }
        reject(err);
      });
    });
  }

  async function readLoop(reader) {
    const decoder = new TextDecoder();
    try {
      while (true) {
        const { value, done } = await reader.read();
        if (done) break;
        readBuffer += decoder.decode(value, { stream: true });
        let idx;
        while ((idx = readBuffer.indexOf('\n')) >= 0) {
          const line = readBuffer.slice(0, idx).replace(/\r$/, '').trim();
          readBuffer = readBuffer.slice(idx + 1);
          if (!line) continue;
          if (pending) {
            const p = pending;
            pending = null;
            clearTimeout(p.timer);
            p.resolve(line);
          }
        }
      }
    } catch (_) {
      // Puerto cerrado o desconectado.
    } finally {
      if (S.reader === reader) handleDisconnect();
    }
  }

  function handleDisconnect() {
    bridgeTries = 0;
    if (pending) {
      const p = pending;
      pending = null;
      clearTimeout(p.timer);
      p.reject(new Error('desconectada'));
    }
    clearTimeout(engineTimer);
    S.connected = false;
    S.thinking = false;
    S.busy = false;
    S.port = null;
    S.writer = null;
    S.reader = null;
    S.transport = null;
    S.message = 'Due desconectada.';
    clearTimeout(httpTimer);
    updateUI();
  }

  function isDuePort(port) {
    const info = port && port.getInfo ? port.getInfo() : {};
    return info.usbVendorId === 0x2341 && info.usbProductId === 0x003e;
  }

  async function openPort(port) {
    S.busy = true;
    S.message = '';
    updateUI();
    try {
      await port.open({ baudRate: 115200 });
      S.port = port;
      S.writer = port.writable.getWriter();
      S.reader = port.readable.getReader();
      readBuffer = '';
      S.transport = 'serial';
      S.connected = true;
      readLoop(S.reader);

      let pos = null;
      let lastError = null;
      for (let attempt = 0; attempt < 4 && !pos; attempt++) {
        try {
          const reply = parseReply(await request('new', 1200));
          if (reply.kind === 'pos') pos = reply;
          else lastError = new Error('respuesta inesperada');
        } catch (err) {
          lastError = err;
        }
      }
      if (!pos) throw lastError || new Error('sin respuesta');
      S.history = [];
      S.moves = [];
      S.busy = false;
      applyPosition(pos);
    } catch (err) {
      const reader = S.reader;
      const writer = S.writer;
      S.reader = null;
      S.writer = null;
      S.port = null;
      S.transport = null;
      S.connected = false;
      S.busy = false;
      try { if (reader) await reader.cancel(); } catch (_) {}
      try { if (reader) reader.releaseLock(); } catch (_) {}
      try { if (writer) writer.releaseLock(); } catch (_) {}
      try { await port.close(); } catch (_) {}
      S.message = 'No se pudo conectar: ' + (err && err.message ? err.message : err);
      updateUI();
    }
  }

  let httpTimer = null;
  let bridgeTimer = null;

  function httpWatchdog() {
    clearTimeout(httpTimer);
    if (S.transport !== 'http' || !S.connected) return;
    httpTimer = setTimeout(async () => {
      try {
        const res = await fetch('api/connect', { cache: 'no-store' });
        if (!res.ok || (await res.text()).trim() !== 'ok') throw new Error('no');
      } catch (_) {
        clearTimeout(engineTimer);
        S.connected = false;
        S.transport = null;
        S.message = 'Due desconectada.';
        refresh();
        return;
      }
      httpWatchdog();
    }, 30000);
  }

  async function connectHttp(quiet) {
    if (S.connected || S.busy) return false;
    if (!window.fetch || location.protocol === 'file:') return false;
    S.busy = true;
    S.message = '';
    updateUI();
    let ready = false;
    try {
      const res = await fetch('api/connect', { cache: 'no-store' });
      if (res.ok && (await res.text()).trim() === 'ok') ready = true;
    } catch (_) {}
    if (!ready) {
      S.busy = false;
      if (!quiet) updateUI();
      return false;
    }
    S.transport = 'http';
    let pos = null;
    let lastError = null;
    for (let attempt = 0; attempt < 4 && !pos; attempt++) {
      try {
        const reply = parseReply(await request('new', 1500));
        if (reply.kind === 'pos') pos = reply;
        else lastError = new Error('respuesta inesperada');
      } catch (err) {
        lastError = err;
      }
    }
    if (!pos) {
      S.transport = null;
      S.busy = false;
      S.message = 'No se pudo conectar: ' + (lastError && lastError.message ? lastError.message : lastError);
      updateUI();
      return false;
    }
    S.connected = true;
    S.history = [];
    S.moves = [];
    S.busy = false;
    applyPosition(pos);
    httpWatchdog();
    return true;
  }

  async function connect() {
    if (S.connected || S.busy) return;
    if (await connectHttp()) return;
    if (!('serial' in navigator)) {
      S.message = 'Sin puente con la Due: ejecuta ABRIR.CMD (Windows) o ABRIR.SH (Linux) '
        + 'dentro de la unidad AJEDREZ, o abre esta página en Chrome o Edge.';
      updateUI();
      bridgeWatcher();
      return;
    }
    if (!window.isSecureContext) {
      S.message = 'Abre la página en http://localhost o https para permitir Web Serial.';
      updateUI();
      return;
    }
    let port;
    try {
      const granted = navigator.serial.getPorts ? await navigator.serial.getPorts() : [];
      port = granted.find(isDuePort) || (granted.length === 1 ? granted[0] : await navigator.serial.requestPort());
    } catch (err) {
      if (err && err.name === 'NotFoundError') S.message = 'No se eligió ningún puerto.';
      else S.message = 'No se pudo abrir el puerto: ' + (err && err.message ? err.message : err);
      updateUI();
      return;
    }
    await openPort(port);
  }

  let bridgeTries = 0;

  function bridgeWatcher() {
    clearTimeout(bridgeTimer);
    if (S.connected || bridgeTries >= 15) return;
    bridgeTimer = setTimeout(async () => {
      bridgeTries++;
      if (S.connected) return;
      if (await connectHttp(true)) return;
      bridgeWatcher();
    }, bridgeTries < 4 ? 1200 : 4000);
  }

  async function autoConnect() {
    if (S.connected || S.busy || !('serial' in navigator) || !navigator.serial.getPorts || !window.isSecureContext) return;
    try {
      const due = (await navigator.serial.getPorts()).find(isDuePort);
      if (due) await openPort(due);
    } catch (err) {
      S.message = 'No se pudo conectar automáticamente: ' + (err && err.message ? err.message : err);
      updateUI();
    }
  }

  function applyPosition(r) {
    S.fen = r.fen;
    const pos = parseFen(r.fen);
    S.board = pos.board;
    S.turn = pos.turn;
    S.status = r.status;
    S.check = r.check;
    S.over = r.status !== 0;
    S.selected = null;
    S.targets = [];
    S.thinking = false;
    refresh();
    scheduleEngine();
  }

  function applyMoveReply(r) {
    S.history.push(S.fen);
    S.moves.push(r.move);
    S.fen = r.fen;
    const pos = parseFen(r.fen);
    S.board = pos.board;
    S.turn = pos.turn;
    S.status = r.status;
    S.check = r.check;
    S.over = r.status !== 0;
    S.selected = null;
    S.targets = [];
    S.message = '';
    refresh();
    scheduleEngine();
  }

  function engineShouldMove() {
    if (!S.connected || S.over || S.thinking) return false;
    if (S.mode === 'hvh') return false;
    if (S.mode === 'mvm') return true;
    return S.turn !== S.humanSide;
  }

  function scheduleEngine() {
    clearTimeout(engineTimer);
    if (!engineShouldMove()) return;
    engineTimer = setTimeout(engineMove, S.mode === 'mvm' ? 350 : 60);
  }

  async function engineMove() {
    if (S.thinking || !engineShouldMove()) return;
    S.thinking = true;
    S.message = '';
    updateUI();
    let failed = false;
    try {
      const r = parseReply(await request('go ' + S.level, 18000));
      if (r.kind !== 'best') throw new Error(r.kind === 'err' ? r.code : 'respuesta inesperada');
      applyMoveReply(r);
    } catch (err) {
      failed = true;
      S.message = 'Motor: ' + (err && err.message ? err.message : err);
    }
    S.thinking = false;
    updateUI();
    if (!failed && engineShouldMove()) scheduleEngine();
  }

  async function onSquareClick(sq) {
    if (!S.connected || S.over || S.thinking || S.busy) return;
    if (S.mode === 'mvm') return;
    const humanTurn = S.mode === 'hvh' || S.turn === S.humanSide;
    if (!humanTurn) return;
    const piece = S.board[sq];
    const pieceColor = piece ? (piece === piece.toUpperCase() ? 'w' : 'b') : null;

    if (piece && pieceColor === S.turn) {
      if (S.selected === sq) {
        S.selected = null;
        S.targets = [];
        render();
        return;
      }
      S.selected = sq;
      S.targets = [];
      render();
      S.busy = true;
      updateUI();
      try {
        const r = parseReply(await request('legal ' + sq));
        if (r.kind === 'moves' && S.selected === sq) {
          S.targets = r.targets;
        } else if (r.kind !== 'moves') {
          S.message = 'No se pudieron pedir las jugadas.';
        }
        render();
      } catch (err) {
        S.message = err.message;
      } finally {
        S.busy = false;
        updateUI();
      }
      return;
    }

    if (S.selected && S.targets.includes(sq)) {
      const from = S.selected;
      let move = from + sq;
      const moving = S.board[from];
      if (moving && moving.toLowerCase() === 'p' && (sq[1] === '8' || sq[1] === '1')) move += 'q';
      S.busy = true;
      S.message = '';
      updateUI();
      try {
        const r = parseReply(await request('move ' + move));
        if (r.kind === 'ok') {
          applyMoveReply(r);
        } else {
          S.message = 'Jugada ilegal.';
          S.selected = null;
          S.targets = [];
          render();
        }
      } catch (err) {
        S.message = err.message || 'Error al mover.';
      } finally {
        S.busy = false;
        updateUI();
      }
      return;
    }

    S.selected = null;
    S.targets = [];
    render();
  }

  async function newGame() {
    if (!S.connected || S.thinking || S.busy) return;
    clearTimeout(engineTimer);
    S.busy = true;
    S.message = '';
    updateUI();
    try {
      const r = parseReply(await request('new'));
      if (r.kind !== 'pos') throw new Error('respuesta inesperada');
      S.history = [];
      S.moves = [];
      S.selected = null;
      S.targets = [];
      applyPosition(r);
    } catch (err) {
      S.message = 'Error: ' + err.message;
    } finally {
      S.busy = false;
      updateUI();
    }
  }

  async function undo() {
    if (!S.connected || S.thinking || S.busy || !S.history.length || S.mode === 'mvm') return;
    clearTimeout(engineTimer);
    let cut;
    if (S.mode === 'hvm') {
      cut = -1;
      for (let i = S.history.length - 1; i >= 0; i--) {
        if (S.history[i].split(/\s+/)[1] === S.humanSide) {
          cut = i;
          break;
        }
      }
      if (cut < 0) cut = 0;
    } else {
      cut = S.history.length - 1;
    }
    const target = S.history[cut];
    S.busy = true;
    S.message = '';
    updateUI();
    try {
      const r = parseReply(await request('fen ' + target));
      if (r.kind !== 'pos') throw new Error('posición rechazada');
      S.history.length = cut;
      S.moves.length = cut;
      S.selected = null;
      S.targets = [];
      applyPosition(r);
    } catch (err) {
      S.message = 'Error: ' + err.message;
    } finally {
      S.busy = false;
      updateUI();
    }
  }

  function flip() {
    S.flipped = !S.flipped;
    render();
  }

  function onModeChange(mode) {
    clearTimeout(engineTimer);
    S.mode = mode;
    S.message = '';
    if (S.mode === 'hvm') S.flipped = S.humanSide === 'b';
    S.selected = null;
    S.targets = [];
    refresh();
    scheduleEngine();
  }

  function onSideChange(side) {
    clearTimeout(engineTimer);
    S.humanSide = side;
    S.flipped = S.humanSide === 'b';
    S.message = '';
    S.selected = null;
    S.targets = [];
    refresh();
    scheduleEngine();
  }

  ui.connect.addEventListener('click', connect);
  ui.newBtn.addEventListener('click', newGame);
  ui.flip.addEventListener('click', flip);
  ui.undo.addEventListener('click', undo);
  ui.mode.addEventListener('click', (e) => {
    const b = e.target.closest('button[data-mode]');
    if (b && !b.disabled) onModeChange(b.dataset.mode);
  });
  ui.level.addEventListener('click', (e) => {
    const b = e.target.closest('button[data-level]');
    if (!b || b.disabled) return;
    S.level = Number(b.dataset.level);
    updateUI();
  });
  ui.side.addEventListener('click', (e) => {
    const b = e.target.closest('button[data-side]');
    if (b && !b.disabled) onSideChange(b.dataset.side);
  });

  const initial = parseFen(S.fen);
  S.board = initial.board;
  S.turn = initial.turn;
  refresh();
  (async () => {
    if (await connectHttp()) return;
    autoConnect();
    bridgeWatcher();
  })();
})();
