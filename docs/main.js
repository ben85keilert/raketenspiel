// Raketenspiel – Oberfläche. Gerechnet wird im WebAssembly-Modul (src/sim.cpp);
// hier stehen nur Bedienung, Anzeige und Zeichnen.
'use strict';

(async function () {
  // --- Modul laden -----------------------------------------------------------
  const bytes = Uint8Array.from(atob(SIM_WASM_BASE64), (c) => c.charCodeAt(0));
  const { instance } = await WebAssembly.instantiate(bytes, {});
  const X = instance.exports;
  const NF = TELEMETRY_FIELDS.length;
  if (X.sim_telemetry_count() !== NF) throw new Error('Telemetrie-Layout passt nicht zum Modul');
  const mem = () => X.memory.buffer;
  const tel = new Float64Array(mem(), X.sim_telemetry(), NF);
  const CAP = X.sim_buffer_capacity();
  const predBuf = new Float64Array(mem(), X.sim_predict_buffer(), 4 * CAP);
  const logBuf = new Float64Array(mem(), X.sim_log_buffer(), 5 * CAP);

  const T = {};
  function read() {
    for (let i = 0; i < NF; i++) T[TELEMETRY_FIELDS[i]] = tel[i];
  }
  // Feldnamen je Körper, damit im Zeichentakt keine Zeichenketten gebaut werden
  const BF = Array.from({ length: TELEMETRY_BODIES }, (_, i) => ({
    x: 'p' + i + 'x', y: 'p' + i + 'y', vx: 'p' + i + 'vx', vy: 'p' + i + 'vy',
    rot: 'rot' + i, radius: 'radius' + i, soi: 'soi' + i, vesc: 'vesc' + i,
  }));

  // --- Feste Werte -----------------------------------------------------------
  const DAY = 86400;
  const J2000_UNIX_DAYS = 10957.5; // 1.1.2000 12:00
  const LANDED = 0, FLYING = 1, HIT_SUN = 2, HIT_BODY = 3, ESCAPED = 8;
  const EARTH = 2, MOON = 4;
  const M_FREE = 0, M_SUN = 1, M_RETRO = 2, M_PRO = 3, M_LAND = 4;

  const LEVELS = {
    entdecker: {
      kids: true, infinite: 1, land: 0.35, tilt: -1, assist: true,
      info: 'Der Tank wird nie leer, Landungen dürfen ruppig sein, und die Landehilfe (L) setzt für dich auf.',
    },
    pilot: {
      kids: true, infinite: 0, land: 0.15, tilt: 0.7, assist: false,
      info: 'Der Tank ist begrenzt und wird bei jeder Landung aufgefüllt. Landen musst du selbst: langsam und mit dem Heck voran.',
    },
    profi: {
      kids: false,
      info: 'Echter Maßstab mit echten Entfernungen und Zeiten. Kein Mond, kein Landen – hier geht es um die Bahn zur Sonne.',
    },
  };

  // Profi: 1 t leer, 9 t Treibstoff, 300 kN Schub. Die Raketen unterscheiden sich
  // nur in der Ausströmgeschwindigkeit und damit im Geschwindigkeitsvorrat (Δv).
  const DRY = 1000, FUEL = 9000, THRUST = 300e3;
  const ROCKETS = [
    { name: 'Sonde – Δv 40 km/s', dv: 40e3 },
    { name: 'Schwerlastrakete – Δv 150 km/s', dv: 150e3 },
    { name: 'Fantasieantrieb – Δv 1000 km/s', dv: 1000e3 },
  ];
  const MODE_INFO = {
    1: 'Die Nase zeigt ständig genau auf die Sonne.',
    2: 'Schub gegen die Flugrichtung um die Sonne: bremst die Bahngeschwindigkeit ab und schaltet bei null ab.',
    3: 'Schub in Flugrichtung um die Sonne: hebt die Bahn nach außen.',
    0: 'Fester Winkel im Raum, 0° zeigt nach rechts, 90° nach oben. Die Pfeiltasten drehen.',
  };
  const WARPS = [1, 5, 20, 100, 1000, 1e4, 1e5, 1e6, 1e7];
  const BURN_WARP_MAX = 1000;

  // Kindermodus: 10 t, davon zwei Drittel Treibstoff, Δv 30 km/s; der Schub ist
  // 2,5-mal so groß wie das Gewicht der vollen Rakete auf der Erde.
  const K_M0 = 10000, K_FUEL = 6667, K_DRY = K_M0 - K_FUEL, K_DV = 30e3, K_TWR = 2.5;
  const W_NEAR = 2.5e4, W_FAR = 3e5;      // simulierte Sekunden je Spielsekunde: nahe einem Körper / unterwegs
  const SPEEDS = [0.5, 1, 2, 4, 8];
  const FINE_THRUST = 0.35;
  const TURN_RATE = 2.6;                // rad/s
  const KID_MODE_INFO = {
    0: 'Du lenkst selbst mit ← und →.',
    1: 'Die Nase zeigt immer genau zur Sonne. Schub gibst du selbst.',
    2: 'Die Nase zeigt gegen die Flugrichtung: Mit Schub wirst du langsamer.',
    3: 'Die Nase zeigt in Flugrichtung: Mit Schub wirst du schneller.',
    4: 'Die Landehilfe bremst und setzt auf. Jede Steuertaste bricht sie ab.',
  };
  const PRED_HORIZON = 3 * 365.25 * DAY;

  // --- Zahlen ----------------------------------------------------------------
  const fmtCache = {};
  function fix(x, d) {
    const f = fmtCache[d] || (fmtCache[d] = new Intl.NumberFormat('de-DE', {
      minimumFractionDigits: d, maximumFractionDigits: d,
    }));
    return f.format(Math.abs(x) < 0.5 * Math.pow(10, -d) ? 0 : x);
  }
  const SUP = { '-': '⁻', 0: '⁰', 1: '¹', 2: '²', 3: '³', 4: '⁴', 5: '⁵', 6: '⁶', 7: '⁷', 8: '⁸', 9: '⁹' };
  // n gültige Stellen, sehr kleine und sehr große Werte mit Zehnerpotenz
  function sig(x, n = 3) {
    if (!isFinite(x)) return '–';
    if (x === 0) return '0';
    const mag = Math.floor(Math.log10(Math.abs(x)));
    if (mag < -3 || mag > 6) {
      const e = String(mag).split('').map((c) => SUP[c]).join('');
      return fix(x / Math.pow(10, mag), n - 1) + ' · 10' + e;
    }
    return fix(x, Math.max(0, Math.min(8, n - 1 - mag)));
  }
  function duration(s) {
    if (s < 60) return fix(s, 0) + ' s';
    if (s < 3600) return Math.floor(s / 60) + ' min ' + Math.floor(s % 60) + ' s';
    if (s < 2 * DAY) return Math.floor(s / 3600) + ' h ' + Math.floor((s % 3600) / 60) + ' min';
    return fix(s / DAY, 1) + ' Tage';
  }
  const dist = (m) => `${fix(m / T.au, 4)} AE · ${sig(m / 1e9, 4)} Mio. km`;
  const dist2 = (m) => `${fix(m / T.au, 4)} AE\n${sig(m / 1e9, 4)} Mio. km`; // zweizeilig für die Tabelle
  const sunRadii = (m) => sig(m / T.r_sun_body, 3) + ' Sonnenradien';
  const kms = (v, d = 1) => fix(v / 1000, d) + ' km/s';
  const smooth = (u) => { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); };

  // --- Speicher im Browser ---------------------------------------------------
  const store = {
    get(key, fallback) {
      try { const v = localStorage.getItem('raketenspiel.' + key); return v === null ? fallback : JSON.parse(v); }
      catch (e) { return fallback; }
    },
    set(key, value) {
      try { localStorage.setItem('raketenspiel.' + key, JSON.stringify(value)); } catch (e) { /* ohne Speicher spielbar */ }
    },
  };

  // --- Zustand der Oberfläche ------------------------------------------------
  const $ = (id) => document.getElementById(id);
  const canvas = $('view');
  const ctx = canvas.getContext('2d');
  let level = store.get('stufe', 'entdecker');
  if (!LEVELS[level]) level = 'entdecker';
  let kids = true;
  let rocketIdx = 0, profiMode = 1, angleDeg = 0, throttle = 1;
  let warpIdx = 2, speedIdx = 1, paused = false, autoSlow = true;
  let warpLog = Math.log(W_FAR);
  let focus = 'sun', scale = 1e-9;      // Profi: Bildmitte und Pixel je Meter
  let view = 'auto', zoomMul = 1;       // Kindermodus
  const cam = { cx: 0, cy: 0, scale: 1e-9, ox: 0, oy: 0, logHalf: 0 };
  let frameBody = -1;                   // Körper, relativ zu dem Bahnen gezeichnet werden
  let predFrame = -1;                   // Körper, für den die letzte Vorhersage gerechnet wurde
  let effWarp = 0, limitReason = '';
  let trail = [];                       // geflogene Bahn, je Punkt: x, y, xr, yr, Bezugskörper
  let orbits = [];
  const keys = { left: false, right: false, up: false, down: false, shift: false };
  let prev = {};
  let missShown = false, leftShown = false, boundShown = false, visitedOther = false;
  let hLast = 0, lastLandBody = EARTH;
  let seen = {};                        // Hinweise des Bordcomputers, die schon kamen
  const stamps = new Set(store.get('stempel', []));
  let toastTimer = 0;

  function showMessage(kind, title, html) {
    $('message').className = kind;
    $('message-title').textContent = title;
    $('message-body').innerHTML = html;
    $('message').hidden = false;
  }
  function hideMessage() { $('message').hidden = true; }
  function toast(text) {
    $('toast').textContent = text;
    $('toast').hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => { $('toast').hidden = true; }, 6000);
  }
  function coach(text, once) {
    if (!kids) return;
    if (once) {
      if (seen[once]) return;
      seen[once] = true;
    }
    $('coach-text').innerHTML = text;
    $('coach').hidden = false;
    Sound.hint();
  }

  // --- Reisepass -------------------------------------------------------------
  function renderPass() {
    $('pass').innerHTML = MISSIONS.map((m) =>
      `<div class="stamp${stamps.has(m.id) ? ' done' : ''}" title="${m.title}: ${m.goal}"><i>${m.icon}</i><span>${m.short}</span></div>`).join('');
    $('pass-count').textContent = `${stamps.size} von ${MISSIONS.length}`;
    const next = MISSIONS.find((m) => !stamps.has(m.id));
    $('pass-next').textContent = next ? `Nächstes Ziel: ${next.title} – ${next.goal}` : 'Alle Stempel gesammelt. Glückwunsch, Kommandant!';
  }
  function award(id) {
    if (stamps.has(id)) return false;
    stamps.add(id);
    store.set('stempel', [...stamps]);
    renderPass();
    const m = MISSIONS.find((x) => x.id === id);
    toast(`Neuer Stempel im Reisepass: ${m.icon} ${m.title}`);
    Sound.stamp();
    return true;
  }

  // --- Neustart --------------------------------------------------------------
  function snapshot() {
    return {
      status: T.status, peri: T.peri_count, fuel: T.fuel, cutoff: T.auto_cutoff, ref: T.ref_body,
      landings: T.landings, swing: T.swing_count, mode: T.mode,
    };
  }
  function resetFlightState() {
    trail = [];
    read();
    prev = snapshot();
    if (T.status === LANDED) lastLandBody = T.land_body;
    missShown = leftShown = boundShown = false;
    hLast = 0;
    $('toast').hidden = true;
    hideMessage();
  }

  function restart() {
    const L = LEVELS[level];
    kids = L.kids;
    document.body.className = kids ? 'kids' : 'profi';
    const t0 = Date.now() / 86400000 - J2000_UNIX_DAYS; // Planetenstellung von heute
    if (kids) {
      const ve = K_DV / Math.log(K_M0 / K_DRY);
      X.sim_init(1, t0, K_DRY, K_FUEL, 1, ve);
      read();
      const g = T.vesc2 * T.vesc2 / (2 * T.radius2); // Schwerebeschleunigung an der Erdoberfläche
      X.sim_init(1, t0, K_DRY, K_FUEL, K_TWR * K_M0 * g, ve);
      X.sim_set_rules(L.infinite, L.land, L.tilt, 1);
    } else {
      const r = ROCKETS[rocketIdx];
      X.sim_init(0, t0, DRY, FUEL, THRUST, r.dv / Math.log((DRY + FUEL) / DRY));
      X.sim_set_mode(profiMode);
      X.sim_set_angle(angleDeg * Math.PI / 180);
      X.sim_set_throttle(throttle);
    }
    read();
    orbits = [];
    for (let i = 0; i < T.n_bodies; i++) {
      const n = X.sim_orbit(i, 1024);
      orbits.push(new Float64Array(mem(), X.sim_orbit_buffer(), 2 * n).slice());
    }
    resetFlightState();
    visitedOther = false;
    seen = {};
    warpIdx = 2;
    speedIdx = 1;
    paused = false;
    warpLog = Math.log(W_FAR);
    view = 'auto';
    zoomMul = 1;
    $('level-info').textContent = L.info;
    $('assist').hidden = !L.assist;
    $('coach').hidden = true;
    $('detail').open = !kids || store.get('messwerte', false);

    if (kids) {
      const next = MISSIONS.find((m) => !stamps.has(m.id));
      coach(`Bereit zum Start! Halte <kbd>↑</kbd> für Schub und lenke mit <kbd>←</kbd> <kbd>→</kbd>.
        Die Erde dreht sich – du startest dort, wo die Rakete gerade steht.` +
        (next ? ` Dein nächstes Ziel: <b>${next.title}</b>.` : ''));
    } else {
      $('rocket-info').textContent =
        `Start ${fix((DRY + FUEL) / 1000, 0)} t, davon ${fix(FUEL / 1000, 0)} t Treibstoff · Schub ${fix(THRUST / 1000, 0)} kN · ` +
        `Ausströmgeschwindigkeit ${sig(T.v_exhaust / 1000, 3)} km/s`;
      showMessage('', 'Mission: Triff die Sonne', `
        <p>Die Rakete steht auf der Erde. Wähle eine <b>Schubrichtung</b> und drücke
        <b>Zünden</b> (Leertaste). Probier zuerst das Naheliegende: <b>Zur Sonne</b> zielen, voller Schub.</p>
        <p>Mit <kbd>.</kbd> läuft die Zeit schneller, mit <kbd>,</kbd> langsamer. Die gestrichelte Linie zeigt,
        wohin die Rakete ohne weiteren Schub fliegt. Mausrad oder <kbd>+</kbd>/<kbd>−</kbd> zoomt.</p>`);
      setFocus('sun');
    }
    updateCamera(0, true);
    syncUi();
  }

  function respawn() {
    if (!kids) { restart(); return; }
    if (T.status === LANDED) return;
    X.sim_respawn();
    resetFlightState();
    coach(`Zurück ${BODY_INFO[T.land_body].auf}, der Tank ist voll. Auf ein Neues!`);
    syncUi();
  }

  function setLevel(l) {
    level = l;
    store.set('stufe', l);
    restart();
  }

  // --- Kamera ----------------------------------------------------------------
  function setFocus(f) {
    focus = f;
    const half = Math.min(canvas.clientWidth || 800, canvas.clientHeight || 600) / 2;
    if (f === 'sun') scale = half / (1.75 * T.au);
    if (f === 'earth') scale = half / (12 * T.radius2);
    syncUi();
  }
  function zoom(factor) {
    if (kids) zoomMul = Math.min(25, Math.max(0.2, zoomMul * factor));
    else scale = Math.min(1e-3, Math.max(40 / (20 * T.au), scale * factor));
  }

  function updateCamera(dtReal, snap) {
    const halfPx = Math.min(canvas.clientWidth || 800, canvas.clientHeight || 600) / 2;
    if (!kids) {
      cam.cx = focus === 'earth' ? T.p2x : focus === 'rocket' ? T.x : 0;
      cam.cy = focus === 'earth' ? T.p2y : focus === 'rocket' ? T.y : 0;
      cam.scale = scale;
      frameBody = focus === 'earth' ? EARTH : -1;
      return;
    }
    // Nahe einem Körper: Körper in der Bildmitte, so weit herangezoomt, dass die
    // Rakete noch gut im Bild ist. Unterwegs: das ganze innere Sonnensystem.
    const farHalf = Math.max(1.75 * T.au, 1.25 * T.r_sun);
    let tx = 0, ty = 0, half = farHalf;
    frameBody = -1;
    if (view === 'auto') {
      const nb = T.near_body, f = BF[nb];
      const s = smooth((T.soi_ratio - 1) / 1.5);
      const nearHalf = Math.max(3 * T[f.radius], 1.7 * (T.alt + T[f.radius]));
      tx = T[f.x] * (1 - s);
      ty = T[f.y] * (1 - s);
      half = Math.exp(Math.log(nearHalf) * (1 - s) + Math.log(farHalf) * s);
      if (T.status === LANDED) frameBody = T.land_body;
      else if (T.status === FLYING) frameBody = T.ref_body;
      else if (T.status >= HIT_BODY && T.status !== ESCAPED) frameBody = T.status - HIT_BODY;
    }
    half /= zoomMul;
    const k = snap ? 1 : 1 - Math.exp(-dtReal / 0.45);
    cam.ox += (tx - T.x - cam.ox) * k; // Versatz zur Rakete glätten, nicht den Ort im Raum
    cam.oy += (ty - T.y - cam.oy) * k;
    cam.logHalf += (Math.log(half) - cam.logHalf) * k;
    cam.cx = T.x + cam.ox;
    cam.cy = T.y + cam.oy;
    cam.scale = halfPx / Math.exp(cam.logHalf);
  }

  // --- Bedienung -------------------------------------------------------------
  function syncUi() {
    const m = T.mode;
    for (const b of $('levels').children) b.classList.toggle('active', b.dataset.level === level);
    for (const b of $('modes').children) b.classList.toggle('active', +b.dataset.mode === m);
    for (const b of $('kid-modes').children) b.classList.toggle('active', +b.dataset.mode === m);
    $('assist').classList.toggle('active', m === M_LAND);
    $('mode-info').textContent = MODE_INFO[m] || '';
    $('kid-mode-info').textContent = KID_MODE_INFO[m] || '';
    $('angle-row').classList.toggle('disabled', m !== M_FREE);
    $('angle').disabled = m !== M_FREE;
    $('throttle').value = Math.round(throttle * 100);
    $('throttle-out').textContent = Math.round(throttle * 100) + ' %';
    $('pause').textContent = paused ? 'Weiter' : 'Pause';
    $('pause').classList.toggle('active', paused);
    $('autoslow').checked = autoSlow;
    $('rocket').value = rocketIdx;
    for (const b of $('focus').children) b.classList.toggle('active', b.dataset.focus === focus);
    for (const b of $('kid-view').children) b.classList.toggle('active', b.dataset.view === view);
    $('mute').textContent = Sound.muted ? 'Ton an' : 'Ton aus';
  }
  function setMode(m) {
    if (m === M_LAND) {
      if (!(kids && LEVELS[level].assist)) return;
      if (T.status !== FLYING) return;
      if (T.soi_ratio > 3) {
        coach('Die Landehilfe arbeitet erst in der Nähe eines Planeten oder des Mondes.');
        return;
      }
    }
    X.sim_set_mode(m);
    read();
    if (!kids) profiMode = T.mode;
    syncUi();
  }
  function setAngle(d) {
    angleDeg = ((Math.round(d) % 360) + 360) % 360;
    X.sim_set_angle(angleDeg * Math.PI / 180);
    read();
  }
  function setThrottle(v) {
    throttle = Math.min(1, Math.max(0, v));
    X.sim_set_throttle(throttle);
    read();
    syncUi();
  }
  function toggleEngine() { // Profi
    if (T.status > FLYING) return;
    if (!T.engine && T.fuel <= 0) { toast('Kein Treibstoff mehr.'); return; }
    X.sim_set_engine(T.engine ? 0 : 1);
    read();
    if (T.status === LANDED && T.engine) hideMessage();
  }
  function changeTime(step) {
    if (kids) speedIdx = Math.min(SPEEDS.length - 1, Math.max(0, speedIdx + step));
    else warpIdx = Math.min(WARPS.length - 1, Math.max(0, warpIdx + step));
  }
  function toggleMute() {
    Sound.setMuted(!Sound.muted);
    store.set('stumm', Sound.muted);
    if (!Sound.muted) Sound.unlock();
    syncUi();
  }
  function setView(v) {
    view = v;
    zoomMul = 1;
    syncUi();
  }
  function cycleView() {
    if (kids) setView(view === 'auto' ? 'system' : 'auto');
    else setFocus({ sun: 'earth', earth: 'rocket', rocket: 'sun' }[focus]);
  }

  ROCKETS.forEach((r, i) => $('rocket').add(new Option(r.name, i)));
  $('levels').onclick = (e) => { if (e.target.dataset.level) setLevel(e.target.dataset.level); };
  $('rocket').onchange = (e) => { rocketIdx = +e.target.value; e.target.blur(); restart(); };
  $('modes').onclick = (e) => { if (e.target.dataset.mode) setMode(+e.target.dataset.mode); };
  $('kid-modes').onclick = (e) => { if (e.target.dataset.mode) setMode(+e.target.dataset.mode); };
  $('assist').onclick = () => setMode(T.mode === M_LAND ? M_FREE : M_LAND);
  $('angle').oninput = (e) => setAngle(+e.target.value);
  $('throttle').oninput = (e) => setThrottle(e.target.value / 100);
  $('engine').onclick = toggleEngine;
  $('slower').onclick = () => changeTime(-1);
  $('faster').onclick = () => changeTime(1);
  $('pause').onclick = () => { paused = !paused; syncUi(); };
  $('autoslow').onchange = (e) => { autoSlow = e.target.checked; };
  $('focus').onclick = (e) => { if (e.target.dataset.focus) setFocus(e.target.dataset.focus); };
  $('kid-view').onclick = (e) => { if (e.target.dataset.view) setView(e.target.dataset.view); };
  $('zoom-in').onclick = () => zoom(1.5);
  $('zoom-out').onclick = () => zoom(1 / 1.5);
  $('respawn').onclick = respawn;
  $('restart').onclick = restart;
  $('mute').onclick = toggleMute;
  $('message-close').onclick = hideMessage;
  $('coach-close').onclick = () => { $('coach').hidden = true; };
  $('detail').addEventListener('toggle', () => { if (kids) store.set('messwerte', $('detail').open); });
  $('message-body').addEventListener('click', (e) => {
    const a = e.target.dataset.action;
    if (a === 'respawn') respawn();
    if (a === 'restart') restart();
  });
  // Knöpfe geben den Fokus gleich wieder ab, sonst löst die Leertaste sie ein zweites Mal aus.
  document.addEventListener('click', (e) => { if (e.target.tagName === 'BUTTON') e.target.blur(); });

  const HOLD_KEYS = { ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'up', ArrowDown: 'down', ' ': 'up', a: 'left', d: 'right', w: 'up', s: 'down' };
  const normKey = (e) => (e.key.length === 1 ? e.key.toLowerCase() : e.key);
  window.addEventListener('keydown', (e) => {
    Sound.unlock();
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const tag = e.target.tagName;
    if (tag === 'SELECT' || (tag === 'INPUT' && e.key.startsWith('Arrow'))) return;
    keys.shift = e.shiftKey;
    const key = normKey(e);
    const hold = HOLD_KEYS[key];
    // Kindermodus: alle vier Richtungen wirken, solange sie gedrückt sind; Profi: nur das Drehen
    if (hold && (kids || ((hold === 'left' || hold === 'right') && key !== ' '))) {
      keys[hold] = true;
      e.preventDefault();
      return;
    }
    if (e.repeat && !'+-=_,.'.includes(key) && !key.startsWith('Arrow')) { e.preventDefault(); return; }
    switch (key) {
      case ' ': toggleEngine(); break;
      case 'ArrowUp': setThrottle(throttle + 0.1); break;
      case 'ArrowDown': setThrottle(throttle - 0.1); break;
      case '1': setMode(M_SUN); break;
      case '2': setMode(M_RETRO); break;
      case '3': setMode(M_PRO); break;
      case '4': setMode(M_FREE); break;
      case 'l': setMode(T.mode === M_LAND ? M_FREE : M_LAND); break;
      case ',': changeTime(-1); break;
      case '.': changeTime(1); break;
      case 'p': paused = !paused; syncUi(); break;
      case 'r': respawn(); break;
      case 'n': restart(); break;
      case 'm': toggleMute(); break;
      case '+': case '=': zoom(1.5); break;
      case '-': case '_': zoom(1 / 1.5); break;
      case 'f': cycleView(); break;
      default: return;
    }
    e.preventDefault();
  });
  window.addEventListener('keyup', (e) => {
    keys.shift = e.shiftKey;
    const hold = HOLD_KEYS[normKey(e)];
    if (hold) keys[hold] = false;
  });
  window.addEventListener('blur', () => { keys.left = keys.right = keys.up = keys.down = false; });

  canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    zoom(Math.pow(1.0015, -e.deltaY));
  }, { passive: false });

  // Zwei-Finger-Zoom
  const pointers = new Map();
  let pinchDist = 0;
  const pinch = () => {
    const [a, b] = [...pointers.values()];
    return Math.hypot(a.x - b.x, a.y - b.y);
  };
  canvas.addEventListener('pointerdown', (e) => {
    Sound.unlock();
    pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (pointers.size === 2) pinchDist = pinch();
  });
  canvas.addEventListener('pointermove', (e) => {
    if (!pointers.has(e.pointerId)) return;
    pointers.set(e.pointerId, { x: e.clientX, y: e.clientY });
    if (pointers.size === 2) {
      const d = pinch();
      if (pinchDist > 0 && d > 0) zoom(d / pinchDist);
      pinchDist = d;
    }
  });
  for (const ev of ['pointerup', 'pointercancel', 'pointerleave']) {
    canvas.addEventListener(ev, (e) => pointers.delete(e.pointerId));
  }

  // Knöpfe für Geräte ohne Tastatur
  if (window.matchMedia && window.matchMedia('(pointer: coarse)').matches) $('touch').hidden = false;
  for (const b of $('touch').querySelectorAll('button')) {
    const set = (on) => (e) => { e.preventDefault(); Sound.unlock(); keys[b.dataset.key] = on; };
    b.addEventListener('pointerdown', set(true));
    for (const ev of ['pointerup', 'pointercancel', 'pointerleave']) b.addEventListener(ev, set(false));
    b.addEventListener('contextmenu', (e) => e.preventDefault());
  }

  // Steuerung im Zeichentakt: gehaltene Tasten wirken, solange sie gedrückt sind
  function applyInput(dtReal) {
    const turn = (keys.left ? 1 : 0) - (keys.right ? 1 : 0);
    if (!kids) {
      if (turn && T.mode === M_FREE && T.status <= FLYING) X.sim_turn(turn * (keys.shift ? 3 : 1) * dtReal);
      return;
    }
    if (T.status > FLYING) return;
    const thrust = keys.up || keys.down;
    // Selbst steuern beendet die Landehilfe; vom Boden geht es immer senkrecht los
    if ((turn || thrust) && (T.mode === M_LAND || (T.status === LANDED && T.mode !== M_FREE))) X.sim_set_mode(M_FREE);
    if (turn && T.status === FLYING) X.sim_turn(turn * TURN_RATE * dtReal);
    X.sim_set_throttle(keys.up ? 1 : FINE_THRUST);
    X.sim_set_engine(thrust ? 1 : 0);
  }

  // --- Ereignisse ------------------------------------------------------------
  const buttons = () => `<p class="actions"><button data-action="respawn">Zurück zum letzten Landeplatz (R)</button>
    <button data-action="restart">Ganz von vorn (N)</button></p>`;
  const factHtml = (body) => `<ul class="facts">${FACTS[body].lines.map((l) => `<li>${l}</li>`).join('')}</ul>`;

  function checkEventsProfi() {
    if (prev.status === LANDED && T.status === FLYING) hideMessage();
    if (T.status === FLYING && T.fuel <= 0 && prev.fuel > 0) toast('Treibstoff verbraucht – ab jetzt bestimmt nur noch die Schwerkraft die Bahn.');
    if (T.auto_cutoff && !prev.cutoff) toast('Bahngeschwindigkeit weggebremst, Triebwerk aus. Die Rakete fällt jetzt zur Sonne.');
    if (T.status === FLYING && !leftShown && T.r_sun > 2.5 * T.au && T.v_rad > 0) {
      leftShown = true;
      toast(T.energy > 0 ? 'Die Rakete ist schneller als die Fluchtgeschwindigkeit und verlässt das Sonnensystem.'
        : 'Die Rakete verlässt das innere Sonnensystem, kehrt aber zurück: Sie ist langsamer als die Fluchtgeschwindigkeit.');
    }
    if (T.status === FLYING && T.peri_count > prev.peri && !missShown && T.peri_r < 0.95 * T.au) {
      missShown = true;
      const vt = T.h_spec / T.peri_r;
      showMessage('bad', 'Vorbeigeflogen!', `
        <p>Geringster Abstand zur Sonne: <b>${dist(T.peri_r)}</b> – das sind <b>${sunRadii(T.peri_r)}</b>.</p>
        <p>Die Rakete hat beim Start die Bahngeschwindigkeit der Erde von rund 30 km/s geerbt, quer zur
        Richtung Sonne. Schub zur Sonne hin nimmt ihr davon nichts: Ihr Drehimpuls um die Sonne liegt noch bei
        ${fix(100 * T.h_spec / T.h_spec0, 0)} % des Startwerts. Je näher sie der Sonne kam, desto schneller
        wurde sie seitlich – am sonnennächsten Punkt ${sig(Math.abs(vt) / 1000, 3)} km/s – und schwang vorbei.</p>
        <p>Mehr Schub bringt die Rakete näher heran, aber nicht hinein – probier die stärkeren Raketen.
        Oder: Neustart (<kbd>R</kbd>) und mit <b>Retrograd</b> die Bahngeschwindigkeit abbremsen.</p>`);
    }
    if (prev.status === FLYING && T.status > FLYING) {
      const days = fix(T.mission_time / DAY, 1);
      const speed = sig(T.impact_speed / 1000, 3);
      if (T.status === HIT_SUN) {
        showMessage('good', 'Treffer – die Rakete stürzt in die Sonne!', `
          <p>Flugzeit ${days} Tage, Aufprall mit ${speed} km/s.
          Verbraucht: Δv ${sig(T.dv_used / 1000, 3)} km/s, Rest im Tank: ${fix(100 * T.fuel / T.fuel0, 0)} %.</p>
          <p>Entscheidend war nicht, auf die Sonne zu zielen, sondern den Drehimpuls loszuwerden:
          Er lag zuletzt bei ${fix(100 * Math.abs(hLast / T.h_spec0), 0)} % des Startwerts.</p>`);
      } else if (T.status === ESCAPED) {
        showMessage('good', 'Die Rakete verlässt das Sonnensystem', `
          <p>In ${fix(T.r_sun / T.au, 1)} AE Abstand ist sie nach ${days} Tagen noch schneller als die
          Fluchtgeschwindigkeit dort (${kms(T.v_escape)}). Die Sonne holt sie nicht mehr zurück.
          Verbraucht: Δv ${sig(T.dv_used / 1000, 3)} km/s. Die Sonne zu treffen kostet mehr.</p>`);
      } else if (T.status === HIT_BODY + EARTH) {
        showMessage('bad', 'Zurück auf die Erde gestürzt', `
          <p>Aufprall mit ${speed} km/s nach ${duration(T.mission_time)}. Um die Erde zu verlassen,
          braucht die Rakete rund 11,2 km/s. Neustart mit <kbd>R</kbd>.</p>`);
      } else {
        showMessage('good', `${bodyName(T.status - HIT_BODY)} erreicht`, `
          <p>Einschlag mit ${speed} km/s nach ${days} Tagen – nicht die Sonne, aber auch ein Ziel.</p>`);
      }
    }
  }

  function checkEventsKids() {
    const L = LEVELS[level];
    const flying = T.status === FLYING;

    if (prev.status === LANDED && flying) {
      hideMessage();
      $('coach').hidden = true;
      if (lastLandBody === EARTH) {
        coach(`Abgehoben! Die Erde zieht dich zurück. Gib Schub, bis du schneller bist als ihr Fluchttempo
          von ${kms(T.vesc2)} – dann kommst du los. Mit <kbd>←</kbd> <kbd>→</kbd> lenkst du.`, 'liftoff');
      }
    }

    // Wechsel des Schwerefelds
    if (flying && prev.status === FLYING && T.ref_body !== prev.ref) {
      if (T.ref_body < 0 && prev.ref === EARTH) {
        award('start');
        coach(`Du hast die Erde verlassen. Jetzt lenkt die Sonne deine Bahn: Du fliegst mit ${kms(T.v_ref, 0)}
          um sie herum, die Erde mit ${kms(Math.hypot(T.p2vx, T.p2vy), 0)}. Die gestrichelte Linie zeigt, wohin du ohne Schub
          fliegst. Unterwegs läuft die Zeit schneller.`, 'left-earth');
      } else if (T.ref_body >= 0 && !(T.ref_body === EARTH && prev.ref === MOON)) {
        const b = BODY_INFO[T.ref_body];
        const limit = kms(L.land * T[BF[T.ref_body].vesc], 2);
        coach(`Du bist im Schwerefeld ${b.gen}. Zum Landen: <kbd>2</kbd> dreht die Nase gegen die Flugrichtung,
          dann mit Schub bremsen und langsam sinken. Aufsetzen darfst du mit höchstens ${limit}` +
          (L.assist ? ' – oder du drückst <kbd>L</kbd> für die Landehilfe.' : ', Heck voran.'),
          'soi' + T.ref_body);
      }
    }

    if (flying && !L.infinite && T.fuel <= 0 && prev.fuel > 0) {
      coach('Der Tank ist leer. Ab jetzt bestimmt nur noch die Schwerkraft deine Bahn. Mit <kbd>R</kbd> geht es zurück zum letzten Landeplatz.');
    } else if (flying && !L.infinite && T.fuel < 0.15 * T.fuel0 && prev.fuel >= 0.15 * T.fuel0) {
      coach('Achtung, der Tank ist fast leer. Nach einer Landung wird er wieder aufgefüllt.');
    }

    if (flying && T.ref_body >= 0 && Math.abs(T.orbit_angle) >= 2 * Math.PI && !stamps.has('umlauf')) {
      award('umlauf');
      coach(`Eine volle Runde um ${BODY_INFO[T.ref_body].akk}! Auf einer Umlaufbahn fällst du ständig um den Körper
        herum, ohne ihn zu treffen – ganz ohne Schub.`);
    }

    if (T.swing_count > prev.swing) {
      award('schwung');
      coach(`Schwung geholt! Du bist jetzt ${kms(T.swing_gain)} schneller um die Sonne als vor dem Vorbeiflug
        an ${BODY_INFO[T.swing_body].dat} – ohne einen Tropfen Treibstoff. So sparen echte Raumsonden Treibstoff.`);
    }

    if (flying && !boundShown && T.r_sun > 2.4 * T.au && T.v_rad > 0) {
      boundShown = true;
      coach(T.energy > 0
        ? `Du bist ${kms(Math.hypot(T.vx, T.vy))} schnell, das Fluchttempo hier draußen ist ${kms(T.v_escape)}.
           Die Sonne hält dich nicht mehr: weiter bis zum Rand der Karte!`
        : `Hier draußen bräuchtest du ${kms(T.v_escape)}, um der Sonne zu entkommen. Du bist langsamer –
           die Sonne holt dich auf einer langen Ellipse zurück, wenn du nicht noch Schub gibst.`);
    }

    // An der Sonne vorbei
    if (flying && T.peri_count > prev.peri && !missShown && T.peri_r < 0.95 * T.au) {
      missShown = true;
      const vt = Math.abs(T.h_spec / T.peri_r);
      showMessage('bad', 'Knapp daneben ist auch vorbei!', `
        <p>Du bist in <b>${fix(T.peri_r / T.au, 2)} AE</b> Abstand an der Sonne vorbeigeflogen
        (1 AE ist die Strecke Erde–Sonne).</p>
        <p><b>Warum?</b> Deine Rakete war schon vor dem Start schnell: Mit der Erde rast sie 30 km/s
        <i>seitwärts</i> an der Sonne vorbei. Schub in Richtung Sonne nimmt dieses Seitwärtstempo nicht weg.
        Je näher du der Sonne kommst, desto schneller wirst du sogar seitwärts – am nächsten Punkt waren es
        ${kms(vt, 0)}. Wie eine Eiskunstläuferin, die die Arme anzieht und sich schneller dreht.</p>
        <p><b>Tipp:</b> Nicht zielen, sondern bremsen! Verlasse die Erde, drück <kbd>2</kbd> und gib Schub,
        bis die gestrichelte Linie grün wird und in die Sonne führt.</p>`);
    }

    // Landung
    if (T.landings > prev.landings) {
      const body = T.land_body, b = BODY_INFO[body];
      Sound.landed();
      let extra = '';
      if (body !== EARTH) {
        visitedOther = true;
        award(LANDING_MISSION[body]);
      } else if (visitedOther) {
        award('heimkehr');
        extra = '<p>Einmal weg und wieder heil zurück – das ist die Königsdisziplin der Raumfahrt.</p>';
      }
      showMessage('good', `Gelandet ${b.auf}!`, `
        <p>Aufgesetzt mit ${kms(T.last_land_speed, 2)}.${L.infinite ? '' : ' Der Tank ist wieder voll.'}
        Zum Weiterfliegen einfach wieder Schub geben.</p>${extra}${factHtml(body)}`);
      $('coach').hidden = true;
    }

    // Ende eines Flugs
    if (prev.status === FLYING && T.status > FLYING) {
      const days = fix(T.mission_time / DAY, 0);
      if (T.status === HIT_SUN) {
        award('sonne');
        Sound.landed();
        showMessage('good', 'Geschafft – mitten in die Sonne!', `
          <p>${days} Tage nach dem ersten Start bist du mit ${kms(T.impact_speed, 0)} in die Sonne gestürzt.
          Das klappt nur, wenn man das Seitwärtstempo der Erde loswird. Genau deshalb ist es schwerer,
          die Sonne zu treffen, als das Sonnensystem zu verlassen.</p>${factHtml(-1)}${buttons()}`);
      } else if (T.status === ESCAPED) {
        award('sterne');
        Sound.landed();
        showMessage('good', 'Auf zu den Sternen!', `
          <p>Du hast den Rand der Karte mit ${kms(T.v_ref)} überquert – schneller als das Fluchttempo dort
          (${kms(T.v_escape)}). Die Sonne bremst dich zwar weiter, aber nie mehr bis zum Stillstand:
          Du kommst nicht zurück.</p>${buttons()}`);
      } else {
        const body = T.status - HIT_BODY, b = BODY_INFO[body];
        const limit = L.land * T[BF[body].vesc];
        Sound.crash();
        const why = T.impact_speed > limit
          ? `Du bist mit <b>${kms(T.impact_speed, 2)}</b> aufgeschlagen. Zum Landen dürfen es höchstens ${kms(limit, 2)} sein.
             Bremse früher: Nase gegen die Flugrichtung (<kbd>2</kbd>) und Schub geben.`
          : 'Du warst langsam genug, aber die Rakete muss mit dem Heck voran aufsetzen – die Nase zeigt dabei vom Boden weg.';
        showMessage('bad', `Bruchlandung ${b.auf}`, `<p>${why}</p>${buttons()}`);
      }
      $('coach').hidden = true;
    }
  }

  function checkEvents() {
    if (kids) checkEventsKids(); else checkEventsProfi();
    if (T.status === FLYING) hLast = T.h_spec;
    if (T.status === LANDED) lastLandBody = T.land_body;
    if (T.mode !== prev.mode) syncUi();
    prev = snapshot();
  }

  // --- Geflogene Bahn --------------------------------------------------------
  function consumeLog() {
    const n = T.log_count;
    for (let i = 0; i < n; i++) {
      const x = logBuf[5 * i], y = logBuf[5 * i + 1], xr = logBuf[5 * i + 2], yr = logBuf[5 * i + 3], ref = logBuf[5 * i + 4];
      const m = trail.length;
      if (m >= 5 && trail[m - 1] === ref && i < n - 1) {
        // im freien Raum genügen Punkte alle 0,002 AE, nahe einem Körper zählt die Bewegung relativ zu ihm
        const moved = ref >= 0 ? Math.hypot(xr - trail[m - 3], yr - trail[m - 2]) : Math.hypot(x - trail[m - 5], y - trail[m - 4]);
        const thr = ref >= 0 ? Math.max(1e4, 0.02 * Math.hypot(xr, yr)) : 0.002 * T.au;
        if (moved < thr) continue;
      }
      trail.push(x, y, xr, yr, ref);
    }
    if (trail.length > 150000) { // ältere Hälfte ausdünnen
      const out = [];
      const half = Math.floor(trail.length / 10) * 5;
      for (let i = 0; i < half; i += 10) out.push(trail[i], trail[i + 1], trail[i + 2], trail[i + 3], trail[i + 4]);
      for (let i = half; i < trail.length; i++) out.push(trail[i]);
      trail = out;
    }
  }

  // --- Zeichnen --------------------------------------------------------------
  let seed = 12345;
  const rnd = () => (seed = (seed * 1664525 + 1013904223) >>> 0) / 4294967296;
  const stars = [];
  for (let i = 0; i < 220; i++) stars.push([rnd(), rnd(), 0.2 + 0.6 * rnd(), rnd() < 0.12 ? 1.6 : 1]);
  // Asteroidengürtel: nur Kulisse, ohne Schwerkraft und ohne Zusammenstöße
  const rocks = [];
  for (let i = 0; i < 320; i++) rocks.push([2.15 + 0.7 * rnd(), 2 * Math.PI * rnd(), 0.6 + rnd()]);

  // Oberflächen, von oben auf den Nordpol gesehen: Flecken [x, y, rx, ry, Drehung] im Einheitskreis
  const SURFACE = [
    { base: '#9a8f85', spots: [[0.3, 0.4, 0.2, 0.2, 0], [-0.45, 0.1, 0.25, 0.25, 0], [0.1, -0.5, 0.16, 0.16, 0], [-0.2, 0.6, 0.12, 0.12, 0], [0.6, -0.15, 0.13, 0.13, 0]], spot: '#7f756c', rim: true },
    { base: '#e3bd6b', spots: [[0.1, 0.35, 0.75, 0.16, 0.3], [-0.2, -0.3, 0.7, 0.14, -0.4], [0.35, -0.6, 0.4, 0.1, 0.2]], spot: 'rgba(255,240,200,0.55)' },
    { base: '#2f6fc9', spots: [[0.38, 0.28, 0.4, 0.24, 0.5], [-0.42, 0.3, 0.24, 0.42, -0.3], [-0.15, -0.52, 0.36, 0.2, 0.2], [0.52, -0.38, 0.2, 0.3, 0.9]], spot: '#3f9b4b', cap: 0.17 },
    { base: '#cf5c3a', spots: [[0.3, 0.35, 0.42, 0.2, 0.4], [-0.45, -0.1, 0.22, 0.4, 0.2], [0.2, -0.55, 0.3, 0.16, -0.3]], spot: '#a8452b', cap: 0.14 },
    { base: '#c4c4bf', spots: [[0.3, 0.3, 0.22, 0.22, 0], [-0.4, 0.2, 0.18, 0.18, 0], [0, -0.5, 0.25, 0.25, 0], [-0.3, -0.25, 0.1, 0.1, 0], [0.55, -0.2, 0.12, 0.12, 0]], spot: '#a3a39e', rim: true },
  ];

  function drawBody(i, px, py, rPx, rot, sunX, sunY) {
    const info = BODY_INFO[i], surf = SURFACE[i];
    if (rPx < 5) {
      ctx.fillStyle = info.color;
      ctx.beginPath();
      ctx.arc(px, py, rPx, 0, 2 * Math.PI);
      ctx.fill();
      return;
    }
    ctx.save();
    ctx.beginPath();
    ctx.arc(px, py, rPx, 0, 2 * Math.PI);
    ctx.clip();
    ctx.fillStyle = surf.base;
    ctx.fillRect(px - rPx, py - rPx, 2 * rPx, 2 * rPx);
    ctx.translate(px, py);
    ctx.rotate(-rot); // Bildschirm-y zeigt nach unten
    ctx.scale(rPx, rPx);
    ctx.fillStyle = surf.spot;
    for (const [x, y, rx, ry, a] of surf.spots) {
      ctx.beginPath();
      ctx.ellipse(x, -y, rx, ry, -a, 0, 2 * Math.PI);
      ctx.fill();
      if (surf.rim) {
        ctx.strokeStyle = 'rgba(255,255,255,0.25)';
        ctx.lineWidth = 0.03;
        ctx.stroke();
      }
    }
    if (surf.cap) {
      ctx.fillStyle = 'rgba(255,255,255,0.92)';
      ctx.beginPath();
      ctx.ellipse(0.02, 0.01, surf.cap, surf.cap * 0.85, 0.4, 0, 2 * Math.PI);
      ctx.fill();
    }
    ctx.restore();
    // Nachtseite: die von der Sonne abgewandte Hälfte liegt im Schatten
    const dx = sunX - px, dy = sunY - py, dn = Math.hypot(dx, dy) || 1;
    const ux = dx / dn, uy = dy / dn;
    const shade = ctx.createLinearGradient(px + ux * rPx * 0.25, py + uy * rPx * 0.25, px - ux * rPx, py - uy * rPx);
    shade.addColorStop(0, 'rgba(0,0,10,0)');
    shade.addColorStop(0.35, 'rgba(0,0,10,0.5)');
    shade.addColorStop(1, 'rgba(0,0,10,0.72)');
    ctx.fillStyle = shade;
    ctx.beginPath();
    ctx.arc(px, py, rPx + 0.5, 0, 2 * Math.PI);
    ctx.fill();
  }

  function drawSun(sx, sy, rPx) {
    const glow = ctx.createRadialGradient(sx, sy, rPx * 0.9, sx, sy, rPx * 2.2 + 6);
    glow.addColorStop(0, 'rgba(255,200,80,0.55)');
    glow.addColorStop(1, 'rgba(255,200,80,0)');
    ctx.fillStyle = glow;
    ctx.beginPath();
    ctx.arc(sx, sy, rPx * 2.2 + 6, 0, 2 * Math.PI);
    ctx.fill();
    const disc = ctx.createRadialGradient(sx, sy, 0, sx, sy, rPx);
    disc.addColorStop(0, '#fff3b0');
    disc.addColorStop(0.7, '#ffd866');
    disc.addColorStop(1, '#ffb347');
    ctx.fillStyle = disc;
    ctx.beginPath();
    ctx.arc(sx, sy, rPx, 0, 2 * Math.PI);
    ctx.fill();
  }

  function resize() {
    const dpr = window.devicePixelRatio || 1;
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    return [w, h];
  }

  function arrow(x, y, dx, dy, len, color, label) {
    const n = Math.hypot(dx, dy);
    if (!(n > 0)) return;
    const ux = dx / n, uy = -dy / n; // Bildschirm-y zeigt nach unten
    const x2 = x + ux * len, y2 = y + uy * len;
    ctx.strokeStyle = ctx.fillStyle = color;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(x, y);
    ctx.lineTo(x2, y2);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(x2 + ux * 4, y2 + uy * 4);
    ctx.lineTo(x2 - ux * 5 - uy * 4, y2 - uy * 5 + ux * 4);
    ctx.lineTo(x2 - ux * 5 + uy * 4, y2 - uy * 5 - ux * 4);
    ctx.fill();
    if (label) ctx.fillText(label, x2 + ux * 12 - (ux < -0.3 ? ctx.measureText(label).width : 3), y2 + uy * 12 + 4);
  }

  function niceLength(maxMeters) { // runde Länge für den Maßstab
    const mag = Math.pow(10, Math.floor(Math.log10(maxMeters)));
    for (const f of [5, 2, 1]) if (f * mag <= maxMeters) return f * mag;
    return mag;
  }

  function draw() {
    const [w, h] = resize();
    ctx.fillStyle = '#05070d';
    ctx.fillRect(0, 0, w, h);
    for (const [u, v, a, s] of stars) {
      ctx.fillStyle = `rgba(255,255,255,${a})`;
      ctx.fillRect(u * w, v * h, s, s);
    }

    const sc = cam.scale;
    const sx = (x) => w / 2 + (x - cam.cx) * sc;
    const sy = (y) => h / 2 - (y - cam.cy) * sc;
    const auPx = T.au * sc;
    const nb = T.n_bodies;
    ctx.font = '12px system-ui, sans-serif';
    ctx.lineJoin = 'round';
    const sunX = sx(0), sunY = sy(0);

    // Kulisse und Bahnen (bei sehr starkem Zoom wären die Linienzüge zu grob)
    if (auPx < 1e5) {
      if (auPx > 25 && auPx < 3000) {
        ctx.fillStyle = 'rgba(190,180,165,0.5)';
        for (const [a, th0, size] of rocks) {
          const th = th0 + 2 * Math.PI * T.t / (365.25 * DAY * Math.pow(a, 1.5)); // 3. Keplersches Gesetz
          ctx.fillRect(sunX + a * auPx * Math.cos(th), sunY - a * auPx * Math.sin(th), size, size);
        }
        ctx.fillStyle = '#6c7890';
        ctx.fillText('Asteroidengürtel', sunX + 2.5 * auPx * 0.7071 + 8, sunY - 2.5 * auPx * 0.7071);
        ctx.strokeStyle = 'rgba(140,160,200,0.35)';
        ctx.lineWidth = 1;
        ctx.setLineDash([3, 7]);
        ctx.beginPath();
        ctx.arc(sunX, sunY, T.r_out * sc, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.setLineDash([]);
        ctx.fillText('Rand der Karte', sunX - 40, sunY - T.r_out * sc - 6);
      }
      ctx.lineWidth = 1;
      for (let i = 0; i < nb; i++) {
        const o = orbits[i];
        const ox0 = i === MOON ? T.p2x : 0, oy0 = i === MOON ? T.p2y : 0; // der Mond läuft um die Erde
        ctx.strokeStyle = BODY_INFO[i].color + '55';
        ctx.beginPath();
        for (let j = 0; j < o.length; j += 2) {
          if (j === 0) ctx.moveTo(sx(o[j] + ox0), sy(o[j + 1] + oy0));
          else ctx.lineTo(sx(o[j] + ox0), sy(o[j + 1] + oy0));
        }
        ctx.stroke();
      }
    }

    // Sonne
    const sunPx = Math.max(T.r_sun_body * sc, 4);
    if (sunX > -3 * sunPx - 50 && sunX < w + 3 * sunPx + 50 && sunY > -3 * sunPx - 50 && sunY < h + 3 * sunPx + 50) {
      drawSun(sunX, sunY, sunPx);
    }

    // Schwerefeld des Körpers, in dessen Nähe die Rakete ist
    const fb = frameBody;
    if (kids && fb >= 0) {
      const f = BF[fb];
      ctx.strokeStyle = 'rgba(122,162,255,0.3)';
      ctx.lineWidth = 1;
      ctx.setLineDash([4, 8]);
      ctx.beginPath();
      ctx.arc(sx(T[f.x]), sy(T[f.y]), T[f.soi] * sc, 0, 2 * Math.PI);
      ctx.stroke();
      ctx.setLineDash([]);
      const label = 'Schwerefeld ' + BODY_INFO[fb].gen;
      ctx.fillStyle = 'rgba(122,162,255,0.6)';
      ctx.fillText(label, sx(T[f.x]) - ctx.measureText(label).width / 2, sy(T[f.y]) + T[f.soi] * sc - 6);
    }

    // Planeten und Mond
    let enlarged = T.scale_k > 1 || T.r_sun_body * sc < 4;
    for (let i = 0; i < nb; i++) {
      const f = BF[i], info = BODY_INFO[i];
      const px = sx(T[f.x]), py = sy(T[f.y]);
      const rTrue = T[f.radius] * sc;
      const rPx = Math.max(rTrue, info.minPx);
      if (rTrue < info.minPx) enlarged = true;
      if (px < -rPx - 60 || px > w + rPx + 60 || py < -rPx - 60 || py > h + rPx + 60) continue;
      drawBody(i, px, py, rPx, T[f.rot], sunX, sunY);
      if (i === MOON && T[BF[EARTH].radius] * sc < 4) continue; // Mondname würde den der Erde überdecken
      ctx.fillStyle = '#aab6cc';
      ctx.fillText(info.name, px + Math.min(rPx, 400) * 0.72 + 5, py - Math.min(rPx, 400) * 0.72 - 3);
    }

    // Bahnen der Rakete: nahe einem Körper relativ zu ihm, sonst im Raum
    const fbx = fb >= 0 ? T[BF[fb].x] : 0, fby = fb >= 0 ? T[BF[fb].y] : 0;
    const flying = T.status === FLYING;
    const rx = sx(T.x), ry = sy(T.y);

    if (trail.length >= 10) {
      ctx.strokeStyle = 'rgba(255,255,255,0.75)';
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      let pen = false;
      for (let i = 0; i < trail.length; i += 5) {
        const ref = trail[i + 4];
        let X0, Y0;
        if (fb < 0) {
          X0 = sx(trail[i]); Y0 = sy(trail[i + 1]);
        } else if (ref === fb || (ref < 0 && fb === EARTH)) { // im freien Raum ist die Spur relativ zur Erde gemerkt
          X0 = sx(trail[i + 2] + fbx); Y0 = sy(trail[i + 3] + fby);
        } else {
          pen = false;
          continue;
        }
        if (pen) ctx.lineTo(X0, Y0); else ctx.moveTo(X0, Y0);
        pen = true;
      }
      if (flying && pen) ctx.lineTo(rx, ry);
      ctx.stroke();
    }

    if (flying && T.pred_count > 1) {
      const n = T.pred_count, pf = predFrame, off = pf >= 0 ? 2 : 0;
      const pfx = pf >= 0 ? T[BF[pf].x] : 0, pfy = pf >= 0 ? T[BF[pf].y] : 0;
      const o = T.pred_outcome;
      const good = o === HIT_SUN || (o >= HIT_BODY && (kids
        ? T.pred_impact_speed <= LEVELS[level].land * T[BF[o - HIT_BODY].vesc]
        : o !== HIT_BODY + EARTH));
      const color = !o ? '#6fd3ff' : good ? '#6fdc8c' : '#ff6b6b';
      ctx.strokeStyle = color;
      ctx.lineWidth = o ? 2 : 1.5;
      ctx.setLineDash([6, 5]);
      ctx.beginPath();
      for (let i = 0; i < n; i++) {
        const X0 = sx(predBuf[4 * i + off] + pfx), Y0 = sy(predBuf[4 * i + off + 1] + pfy);
        if (i === 0) ctx.moveTo(X0, Y0); else ctx.lineTo(X0, Y0);
      }
      ctx.stroke();
      ctx.setLineDash([]);
      // sonnennächster Punkt der Vorhersage bzw. Ort des Aufsetzens
      let best = 0, bestR = Infinity;
      for (let i = 0; i < n; i++) {
        const r = Math.hypot(predBuf[4 * i], predBuf[4 * i + 1]);
        if (r < bestR) bestR = r, best = i;
      }
      const mi = o ? n - 1 : best;
      const mx = sx(predBuf[4 * mi + off] + pfx), my = sy(predBuf[4 * mi + off + 1] + pfy);
      if (o) {
        ctx.strokeStyle = color;
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(mx - 5, my - 5); ctx.lineTo(mx + 5, my + 5);
        ctx.moveTo(mx - 5, my + 5); ctx.lineTo(mx + 5, my - 5);
        ctx.stroke();
      } else if (pf < 0 && best > 0 && best < n - 1) {
        ctx.strokeStyle = color;
        ctx.lineWidth = 1.5;
        ctx.beginPath();
        ctx.arc(mx, my, 4, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.fillStyle = color;
        ctx.fillText(`sonnennächster Punkt: ${fix(T.pred_min_r_sun / T.au, 3)} AE`, mx + 8, my - 6);
      }
    }

    // Rakete
    if (T.status > FLYING) {
      if (T.status !== ESCAPED) {
        ctx.strokeStyle = '#ff8a5c';
        ctx.lineWidth = 2;
        ctx.beginPath();
        for (let k = 0; k < 8; k++) {
          const a = k * Math.PI / 4;
          ctx.moveTo(rx + 3 * Math.cos(a), ry + 3 * Math.sin(a));
          ctx.lineTo(rx + 9 * Math.cos(a), ry + 9 * Math.sin(a));
        }
        ctx.stroke();
      }
    } else {
      // Geschwindigkeit: nahe einem Körper relativ zu ihm
      const vx = T.vx - (fb >= 0 ? T[BF[fb].vx] : 0), vy = T.vy - (fb >= 0 ? T[BF[fb].vy] : 0);
      const v = Math.hypot(vx, vy);
      let pullX = 0, pullY = 0;
      if (kids && flying) {
        // Zu dem Körper, der die Bahn gerade lenkt. Die Sonne zieht zwar oft stärker, aber
        // an Rakete und Planet gleich – für die Bahn um den Planeten zählt das nicht.
        const pb = pullBody();
        pullX = (pb >= 0 ? T[BF[pb].x] : 0) - T.x;
        pullY = (pb >= 0 ? T[BF[pb].y] : 0) - T.y;
        arrow(rx, ry, pullX, pullY, 34, '#7aa2ff', bodyName(pb) + ' zieht');
      }
      // Liegen beide Pfeile fast übereinander, bleibt die zweite Beschriftung weg
      const apart = !kids || (vx * pullX + vy * pullY) < 0.8 * v * Math.hypot(pullX, pullY);
      if (flying && v > 1) arrow(rx, ry, vx, vy, 18 + 14 * Math.log10(1 + v / 300), '#6fdc8c', !kids ? 'v' : apart ? 'Flugrichtung' : '');
      if (T.thrust > 0 && flying && !kids) arrow(rx, ry, T.dir_x, T.dir_y, 26 + 20 * T.throttle, '#ffb347', 'Schub');

      const size = kids ? 1.35 : 1;
      const power = T.thrust / T.thrust_max;
      ctx.save();
      ctx.translate(rx, ry);
      ctx.rotate(Math.atan2(-T.dir_y, T.dir_x));
      ctx.scale(size, size);
      if (T.status === LANDED) ctx.translate(7, 0); // steht mit dem Heck auf dem Boden
      if (T.thrust > 0) {
        ctx.fillStyle = '#ff9b3d';
        ctx.beginPath();
        ctx.moveTo(-7, -3);
        ctx.lineTo(-7 - 5 - 12 * power * (0.8 + 0.2 * Math.random()), 0);
        ctx.lineTo(-7, 3);
        ctx.fill();
      }
      ctx.fillStyle = '#9fb4d8';
      ctx.beginPath(); // Leitwerk
      ctx.moveTo(-7, -3.5); ctx.lineTo(-10, -6.5); ctx.lineTo(-3, -3.5);
      ctx.moveTo(-7, 3.5); ctx.lineTo(-10, 6.5); ctx.lineTo(-3, 3.5);
      ctx.fill();
      ctx.fillStyle = '#f2f5fb';
      ctx.beginPath();
      ctx.moveTo(9, 0);
      ctx.lineTo(2, -3.5);
      ctx.lineTo(-7, -3.5);
      ctx.lineTo(-7, 3.5);
      ctx.lineTo(2, 3.5);
      ctx.closePath();
      ctx.fill();
      ctx.fillStyle = '#e2694a';
      ctx.beginPath();
      ctx.moveTo(9, 0); ctx.lineTo(4, -2.5); ctx.lineTo(4, 2.5);
      ctx.fill();
      ctx.restore();
    }

    // Maßstab
    const len = niceLength(140 / sc);
    const lenPx = len * sc;
    const bx = 14, by = h - 16;
    ctx.strokeStyle = ctx.fillStyle = '#aab6cc';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(bx, by - 5); ctx.lineTo(bx, by); ctx.lineTo(bx + lenPx, by); ctx.lineTo(bx + lenPx, by - 5);
    ctx.stroke();
    const lenText = len >= 0.01 * T.au ? sig(len / 1e9, 3) + ' Mio. km (' + sig(len / T.au, 2) + ' AE)' : sig(len / 1000, 3) + ' km';
    ctx.fillText(lenText, bx + 4, by - 7);
    if (enlarged) {
      const note = T.scale_k > 1 ? 'Spielmaßstab: Planeten, Mond und Sonne vergrößert' : 'Sonne und Planeten vergrößert gezeichnet';
      ctx.fillStyle = '#6c7890';
      ctx.fillText(note, w - ctx.measureText(note).width - 12, h - 12);
    }
  }

  // --- Anzeige ---------------------------------------------------------------
  const setText = (id, text, cls) => {
    const el = $(id);
    if (el.textContent !== text) el.textContent = text;
    if (cls !== undefined && el.className !== cls) el.className = cls;
  };

  // Körper, der die Bahn gerade lenkt: im Einflussbereich der Körper selbst, sonst der stärkste Zug
  const pullBody = () => (T.ref_body >= 0 ? T.ref_body : T.pull_body);

  // Was die Vorhersage bedeutet: [Text, Klasse]
  function predictionText() {
    if (T.status === HIT_SUN) return ['in der Sonne', 'good'];
    if (T.status !== FLYING) return ['–', ''];
    const o = T.pred_outcome;
    if (o === HIT_SUN) return [`trifft die Sonne in ${duration(T.pred_t_end)}`, 'good'];
    if (o >= HIT_BODY) {
      const i = o - HIT_BODY, info = BODY_INFO[i];
      if (!kids) {
        return i === EARTH ? [`fällt in ${duration(T.pred_t_end)} auf die Erde zurück`, 'bad']
          : [`trifft ${info.name} in ${duration(T.pred_t_end)}`, 'good'];
      }
      const limit = LEVELS[level].land * T[BF[i].vesc];
      return T.pred_impact_speed <= limit
        ? [`setzt mit ${kms(T.pred_impact_speed, 2)} ${info.auf} auf – langsam genug zum Landen`, 'good']
        : [`schlägt mit ${kms(T.pred_impact_speed, 2)} ${info.auf} auf – zu schnell, höchstens ${kms(limit, 2)}`, 'bad'];
    }
    if (kids && predFrame >= 0 && T.pred_count > 1) {
      const n = T.pred_count - 1;
      if (Math.hypot(predBuf[4 * n + 2], predBuf[4 * n + 3]) < T[BF[predFrame].soi]) {
        return [`Umlaufbahn um ${BODY_INFO[predFrame].akk}`, 'good'];
      }
      return [`verlässt das Schwerefeld ${BODY_INFO[predFrame].gen}`, ''];
    }
    if (T.energy > 0 && T.v_rad > 0) return ['verlässt das Sonnensystem', kids ? 'good' : 'bad'];
    if (T.pred_t_min <= 0) return ['entfernt sich von der Sonne', kids ? '' : 'bad'];
    return [`verfehlt die Sonne\nkleinster Abstand ${fix(T.pred_min_r_sun / T.au, kids ? 2 : 4)} AE` +
      (kids ? '' : `\n= ${sunRadii(T.pred_min_r_sun)}`), 'bad'];
  }

  function updateKidHud() {
    const L = LEVELS[level];
    const flying = T.status === FLYING;
    $('k-fuel-bar').style.width = (L.infinite ? 100 : 100 * T.fuel / T.fuel0) + '%';
    $('k-fuel-bar').classList.toggle('low', !L.infinite && T.fuel / T.fuel0 < 0.15);
    setText('k-fuel', L.infinite ? '∞' : fix(100 * T.fuel / T.fuel0, 0) + ' %');

    const ref = T.status === LANDED ? T.land_body : T.ref_body;
    setText('k-speed-label', ref < 0 ? 'Tempo um die Sonne' : `Tempo gegenüber ${BODY_INFO[ref].dat}`);
    setText('k-speed', kms(T.status === LANDED ? 0 : T.v_ref));
    const near = T.soi_ratio < 1.5;
    if (near) {
      setText('k-height-label', `Höhe über ${BODY_INFO[T.near_body].dat}`);
      setText('k-height', fix(Math.max(0, T.alt) / T.scale_k / 1000, 0) + ' km');
    } else {
      setText('k-height-label', 'Abstand zur Sonne');
      setText('k-height', fix(T.r_sun / T.au, 2) + ' AE');
    }

    const v = Math.hypot(T.vx, T.vy);
    $('k-escape-bar').style.width = Math.min(100, 100 * v / T.v_escape) + '%';
    $('k-escape-bar').classList.toggle('reached', v >= T.v_escape);
    setText('k-escape', `${fix(v / 1000, 0)} von ${fix(T.v_escape / 1000, 0)} km/s`);

    let landing = '', cls = 'status';
    if (T.status === LANDED) {
      landing = `Gelandet ${BODY_INFO[T.land_body].auf}. Schub geben zum Start.`;
    } else if (flying && T.soi_ratio < 1 && T.land_limit > 0 && (T.v_vert < 0 || T.mode === M_LAND)) {
      const slow = T.v_surf <= T.land_limit, upright = T.tilt_cos >= L.tilt;
      landing = `Landen: Tempo über Grund ${kms(T.v_surf, 2)}, erlaubt ${kms(T.land_limit, 2)}` +
        (L.tilt > -1 ? ` · Nase ${upright ? 'zeigt vom Boden weg ✓' : 'muss vom Boden weg zeigen'}` : '');
      cls = 'status ' + (slow && upright ? 'good' : 'bad');
    }
    setText('k-landing', landing, cls);

    let gravity = '';
    if (flying) {
      const pb = pullBody();
      gravity = `Deine Bahn lenkt gerade ${pb < 0 ? 'die Sonne' : BODY_INFO[pb].nom}.`;
      if (T.ref_body >= 0 && T.ref_body === T.near_body) {
        const f = BF[T.ref_body];
        const local = T[f.vesc] * Math.sqrt(T[f.radius] / (T.alt + T[f.radius])); // Fluchtgeschwindigkeit in dieser Höhe
        gravity += ` Zum Entkommen brauchst du hier ${kms(local)}.`;
      }
    }
    setText('k-gravity', gravity);
    const [pred, pcls] = predictionText();
    setText('k-pred', flying ? 'Ohne Schub: ' + pred.replace(/\n/g, ', ') : '', 'status ' + pcls);
    $('respawn').disabled = T.status === LANDED;
  }

  function updateHud() {
    const km = 1000;
    const date = new Date((T.date_days + J2000_UNIX_DAYS) * 86400000);
    const dateText = date.toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }) +
      (kids ? '' : ' ' + date.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' }));
    $('clock').innerHTML = `<b>${dateText}</b>` + (T.mission_time <= 0 ? ' · bereit zum Start'
      : ` · ${kids ? 'unterwegs seit' : 'Flugzeit'} ${duration(T.mission_time)}`);

    if (kids) updateKidHud();

    if (!kids || $('detail').open) {
      setText('t-x', dist2(T.x));
      setText('t-y', dist2(T.y));
      setText('t-r', dist2(T.r_sun) + '\n' + sunRadii(T.r_sun));
      if (kids ? T.soi_ratio < 1.5 : T.d_earth < 0.01 * T.au) {
        const i = kids ? T.near_body : EARTH;
        const alt = kids ? T.alt : T.d_earth - T.radius2;
        setText('t-de-label', `Höhe über ${BODY_INFO[i].dat}`);
        setText('t-de', sig(Math.max(0, alt) / T.scale_k / km, 4) + ' km');
      } else {
        setText('t-de-label', 'Abstand Erde');
        setText('t-de', dist2(T.d_earth));
      }

      const v = Math.hypot(T.vx, T.vy);
      setText('t-vx', fix(T.vx / km, 3) + ' km/s');
      setText('t-vy', fix(T.vy / km, 3) + ' km/s');
      setText('t-v', fix(v / km, 3) + ' km/s');
      setText('t-vr', fix(-T.v_rad / km, 3) + ' km/s');
      setText('t-vt', fix(Math.abs(T.v_tan) / km, 3) + ' km/s');
      setText('t-ve', fix(T.v_rel_earth / km, 3) + ' km/s');

      const a = Math.hypot(T.ax, T.ay);
      setText('t-ax', sig(T.ax, 4) + ' m/s²');
      setText('t-ay', sig(T.ay, 4) + ' m/s²');
      setText('t-a', sig(a, 4) + ' m/s²' + (kids ? '' : '\n' + sig(a / 9.80665, 3) + ' g'));
      setText('t-ag', sig(Math.hypot(T.agx, T.agy), 4) + ' m/s²');
      setText('t-at', sig(Math.hypot(T.atx, T.aty), 4) + ' m/s²');

      const deg = ((Math.atan2(T.dir_y, T.dir_x) * 180 / Math.PI) + 360) % 360;
      setText('t-thrust', kids ? fix(100 * T.thrust / T.thrust_max, 0) + ' % von ' + sig(T.thrust_max, 3) + ' N'
        : fix(T.thrust / 1000, 1) + ' kN von ' + fix(T.thrust_max / 1000, 0) + ' kN');
      setText('t-dir', fix(deg, 1) + '°');
      setText('t-mass', fix(T.mass, 0) + ' kg');
      setText('t-fuel', T.infinite_fuel ? 'unbegrenzt' : fix(T.fuel, 0) + ' kg · ' + fix(100 * T.fuel / T.fuel0, 1) + ' %');
      setText('t-dv', T.infinite_fuel ? 'unbegrenzt' : fix(T.dv_remaining / km, 2) + ' km/s');
      setText('t-dvu', fix(T.dv_used / km, 2) + ' km/s');
      setText('t-h', fix(100 * T.h_spec / T.h_spec0, 1) + ' % des Startwerts');
      setText('t-esc', kms(T.v_escape) + (v >= T.v_escape ? '\nerreicht' : ''));
      const [pred, cls] = predictionText();
      setText('t-pred', pred, cls);
    }

    if (!kids) {
      // Winkelregler folgt der Nase
      if (T.mode === M_FREE && document.activeElement !== $('angle')) {
        angleDeg = Math.round(((Math.atan2(T.dir_y, T.dir_x) * 180 / Math.PI) + 360) % 360) % 360;
        $('angle').value = angleDeg;
      }
      $('angle-out').textContent = angleDeg + '°';
      $('thrust-bar').style.width = (100 * T.thrust / T.thrust_max) + '%';
      setText('thrust-val', fix(T.thrust / 1000, 0) + ' kN');
      $('fuel-bar').style.width = (100 * T.fuel / T.fuel0) + '%';
      $('fuel-bar').classList.toggle('low', T.fuel / T.fuel0 < 0.15);
      setText('fuel-val', fix(T.fuel, 0) + ' kg');
      const eng = $('engine');
      eng.disabled = T.status > FLYING || (!T.engine && T.fuel <= 0);
      const burning = T.engine && T.fuel > 0;
      eng.textContent = T.fuel <= 0 ? 'Tank leer' : burning ? 'Triebwerk aus' : 'Zünden';
      eng.classList.toggle('on', !!burning);
    }

    // Zeit
    let text;
    if (kids) {
      text = `Zeit ×${fix(SPEEDS[speedIdx], SPEEDS[speedIdx] < 1 ? 1 : 0)} · 1 s ≙ ${duration(effWarp)}`;
      if (paused) text += ' · angehalten';
      else if (T.status === FLYING && T.soi_ratio < 1) text += '\nZeitlupe nahe einem Körper';
      if (T.status === LANDED && T.thrust > 0) text += '\nSanfter Schub reicht hier nicht zum Abheben – nimm ↑.';
    } else {
      const wv = WARPS[warpIdx];
      text = `Zeitraffer ${fix(wv, 0)}× · 1 s ≙ ${duration(wv)}`;
      if (paused) text += ' · angehalten';
      else if (limitReason && effWarp < 0.8 * wv) text += `\ngerade ${sig(effWarp, 2)}× (${limitReason})`;
      if (T.status === LANDED && T.engine && T.fuel > 0) text += '\nSchub zu gering zum Abheben – die Rakete verbrennt Treibstoff am Boden.';
    }
    setText('warp-info', text);
  }

  // --- Hauptschleife ---------------------------------------------------------
  function simSeconds(dtReal) { // wie viel Zeit in diesem Bild simuliert wird
    limitReason = '';
    if (kids) {
      // Nahe einem Körper und beim Starten Zeitlupe, unterwegs und beim Warten am Boden schnell
      let target = W_FAR;
      if (T.status === LANDED && (keys.up || keys.down)) target = W_NEAR;
      else if (T.status === FLYING) target = W_NEAR * Math.pow(W_FAR / W_NEAR, smooth((T.soi_ratio - 0.6) / 1.4));
      const lt = Math.log(target);
      warpLog = lt < warpLog ? Math.max(lt, warpLog - dtReal / 0.08) : warpLog + (lt - warpLog) * (1 - Math.exp(-dtReal / 0.35));
      let dt = dtReal * Math.exp(warpLog) * SPEEDS[speedIdx];
      if (T.status === FLYING) dt = Math.min(dt, Math.max(0.03 * T.t_char, dtReal * 1e4));
      return dt;
    }
    const want = dtReal * WARPS[warpIdx];
    let dt = want;
    if (T.status <= FLYING && T.thrust > 0 && dt > dtReal * BURN_WARP_MAX) {
      dt = dtReal * BURN_WARP_MAX;
      limitReason = 'Triebwerk läuft';
    }
    if (autoSlow && T.status === FLYING && dt > 0.03 * T.t_char) {
      dt = Math.max(0.03 * T.t_char, Math.min(want, dtReal));
      limitReason = 'Zeitlupe nahe einem Himmelskörper';
    }
    return dt;
  }

  let last = performance.now(), lastHud = 0, frameNo = 0;
  function frame(now) {
    const dtReal = Math.min(0.05, Math.max(0.001, (now - last) / 1000));
    last = now;
    frameNo++;

    if (!paused) {
      applyInput(dtReal);
      read();
      const dt = simSeconds(dtReal);
      const done = X.sim_step(dt, 3000);
      if (done < 0.98 * dt) limitReason = 'Rechenlast';
      effWarp = done / dtReal;
      read();
      consumeLog();
      checkEvents();
    }
    updateCamera(dtReal, false);
    if (T.status === FLYING && frameNo % 2 === 0) {
      X.sim_predict(PRED_HORIZON, frameBody);
      predFrame = frameBody;
      read();
    }
    Sound.engine(paused || T.status > FLYING ? 0 : T.thrust / T.thrust_max);
    draw();
    if (now - lastHud > 120) {
      lastHud = now;
      updateHud();
    }
    requestAnimationFrame(frame);
  }

  // Für Tests und für Neugierige in der Konsole: Messwerte und Physikkern
  window.raketenspiel = { messwerte: T, kern: X };

  Sound.setMuted(store.get('stumm', false));
  renderPass();
  restart();
  updateHud();
  requestAnimationFrame(frame);
})().catch((err) => {
  document.body.insertAdjacentHTML('afterbegin',
    `<p style="padding:1em;color:#ff6b6b">Das Spiel konnte nicht starten: ${String(err)}</p>`);
  throw err;
});
