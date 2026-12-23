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
  const logBuf = new Float64Array(mem(), X.sim_log_buffer(), 4 * CAP);

  const T = {};
  function read() {
    for (let i = 0; i < NF; i++) T[TELEMETRY_FIELDS[i]] = tel[i];
  }

  // --- Feste Werte -----------------------------------------------------------
  const DAY = 86400;
  const J2000_UNIX_DAYS = 10957.5; // 1.1.2000 12:00
  const LANDED = 0, FLYING = 1, HIT_SUN = 2, HIT_EARTH = 5;
  const PLANETS = [
    { name: 'Merkur', color: '#b9aa9a', minPx: 2.5 },
    { name: 'Venus', color: '#ecc97a', minPx: 3 },
    { name: 'Erde', color: '#5aa2ff', minPx: 3.5 },
    { name: 'Mars', color: '#e2694a', minPx: 3 },
  ];
  // Alle Raketen: 1 t leer, 9 t Treibstoff, 300 kN Schub. Sie unterscheiden sich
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
    0: 'Fester Winkel im Raum, 0° zeigt nach rechts, 90° nach oben.',
  };
  const WARPS = [1, 5, 20, 100, 1000, 1e4, 1e5, 1e6, 1e7];
  const BURN_WARP_MAX = 1000;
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
  function dist(m) { // Entfernung in AE, Mio. km und Sonnenradien
    return `${fix(m / T.au, 4)} AE · ${sig(m / 1e9, 4)} Mio. km`;
  }
  const dist2 = (m) => `${fix(m / T.au, 4)} AE\n${sig(m / 1e9, 4)} Mio. km`; // zweizeilig für die Tabelle
  const sunRadii = (m) => sig(m / T.r_sun_body, 3) + ' Sonnenradien';

  // --- Zustand der Oberfläche ------------------------------------------------
  const $ = (id) => document.getElementById(id);
  const canvas = $('view');
  const ctx = canvas.getContext('2d');
  let rocketIdx = 0, mode = 1, angleDeg = 0, throttle = 1;
  let warpIdx = 2, paused = false, autoSlow = true;
  let focus = 'sun', scale = 1e-9; // Pixel je Meter
  let effWarp = 0, limitReason = '';
  let trail = [], trailE = []; // geflogene Bahn: heliozentrisch und relativ zur Erde
  let orbits = [];
  let prev = { status: LANDED, peri: 0, fuel: FUEL, cutoff: 0 };
  let missShown = false, leftShown = false;
  let hLast = 0; // Drehimpuls im letzten Flugbild (nach einem Einschlag steht die Rakete)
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

  function applyControls() {
    X.sim_set_mode(mode);
    X.sim_set_angle(angleDeg * Math.PI / 180);
    X.sim_set_throttle(throttle);
    read();
  }

  function restart() {
    const r = ROCKETS[rocketIdx];
    const t0 = Date.now() / 86400000 - J2000_UNIX_DAYS; // Planetenstellung von heute
    X.sim_init(t0, DRY, FUEL, THRUST, r.dv / Math.log((DRY + FUEL) / DRY));
    applyControls();
    trail = [];
    trailE = [];
    prev = { status: LANDED, peri: 0, fuel: FUEL, cutoff: 0 };
    missShown = false;
    leftShown = false;
    warpIdx = 2;
    paused = false;
    $('toast').hidden = true;
    orbits = PLANETS.map((_, i) => {
      const n = X.sim_orbit(i, 1024);
      return new Float64Array(mem(), X.sim_orbit_buffer(), 2 * n).slice();
    });
    $('rocket-info').textContent =
      `Start ${fix((DRY + FUEL) / 1000, 0)} t, davon ${fix(FUEL / 1000, 0)} t Treibstoff · Schub ${fix(THRUST / 1000, 0)} kN · ` +
      `Ausströmgeschwindigkeit ${sig(T.v_exhaust / 1000, 3)} km/s`;
    showMessage('', 'Mission: Triff die Sonne', `
      <p>Die Rakete steht auf der Erde. Wähle eine <b>Schubrichtung</b> und drücke
      <b>Zünden</b> (Leertaste). Probier zuerst das Naheliegende: <b>Zur Sonne</b> zielen, voller Schub.</p>
      <p>Mit <kbd>.</kbd> läuft die Zeit schneller, mit <kbd>,</kbd> langsamer. Die gestrichelte Linie zeigt,
      wohin die Rakete ohne weiteren Schub fliegt. Mausrad oder <kbd>+</kbd>/<kbd>−</kbd> zoomt.</p>`);
    setFocus('sun');
    syncUi();
  }

  // --- Kamera ----------------------------------------------------------------
  function setFocus(f) {
    focus = f;
    const w = canvas.clientWidth || 800, h = canvas.clientHeight || 600;
    const half = Math.min(w, h) / 2;
    if (f === 'sun') scale = half / (1.75 * T.au);
    if (f === 'earth') scale = half / (12 * T.radius2);
    for (const b of $('focus').children) b.classList.toggle('active', b.dataset.focus === f);
  }
  function zoom(factor) {
    scale = Math.min(1e-3, Math.max(40 / (20 * T.au), scale * factor));
  }
  function camera() {
    if (focus === 'earth') return [T.p2x, T.p2y];
    if (focus === 'rocket') return [T.x, T.y];
    return [0, 0];
  }

  // --- Bedienung -------------------------------------------------------------
  function syncUi() {
    for (const b of $('modes').children) b.classList.toggle('active', +b.dataset.mode === mode);
    $('mode-info').textContent = MODE_INFO[mode];
    $('angle-row').classList.toggle('disabled', mode !== 0);
    $('angle').disabled = mode !== 0;
    $('angle').value = angleDeg;
    $('angle-out').textContent = angleDeg + '°';
    $('throttle').value = Math.round(throttle * 100);
    $('throttle-out').textContent = Math.round(throttle * 100) + ' %';
    $('pause').textContent = paused ? 'Weiter' : 'Pause';
    $('pause').classList.toggle('active', paused);
    $('autoslow').checked = autoSlow;
    $('rocket').value = rocketIdx;
  }
  function setMode(m) { mode = m; applyControls(); syncUi(); }
  function setAngle(d) { angleDeg = ((Math.round(d) % 360) + 360) % 360; applyControls(); syncUi(); }
  function setThrottle(v) { throttle = Math.min(1, Math.max(0, v)); applyControls(); syncUi(); }
  function toggleEngine() {
    if (T.status > FLYING) return;
    if (!T.engine && T.fuel <= 0) { toast('Kein Treibstoff mehr.'); return; }
    X.sim_set_engine(T.engine ? 0 : 1);
    read();
    if (T.status === LANDED && T.engine) hideMessage();
  }
  function setWarp(i) { warpIdx = Math.min(WARPS.length - 1, Math.max(0, i)); }

  ROCKETS.forEach((r, i) => $('rocket').add(new Option(r.name, i)));
  $('rocket').onchange = (e) => { rocketIdx = +e.target.value; e.target.blur(); restart(); };
  $('modes').onclick = (e) => { if (e.target.dataset.mode) setMode(+e.target.dataset.mode); };
  $('angle').oninput = (e) => setAngle(+e.target.value);
  $('throttle').oninput = (e) => setThrottle(e.target.value / 100);
  $('engine').onclick = toggleEngine;
  $('slower').onclick = () => setWarp(warpIdx - 1);
  $('faster').onclick = () => setWarp(warpIdx + 1);
  $('pause').onclick = () => { paused = !paused; syncUi(); };
  $('autoslow').onchange = (e) => { autoSlow = e.target.checked; };
  $('focus').onclick = (e) => { if (e.target.dataset.focus) setFocus(e.target.dataset.focus); };
  $('zoom-in').onclick = () => zoom(1.5);
  $('zoom-out').onclick = () => zoom(1 / 1.5);
  $('restart').onclick = restart;
  $('message-close').onclick = hideMessage;
  // Knöpfe geben den Fokus gleich wieder ab, sonst löst die Leertaste sie ein zweites Mal aus.
  document.addEventListener('click', (e) => { if (e.target.tagName === 'BUTTON') e.target.blur(); });

  window.addEventListener('keydown', (e) => {
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const tag = e.target.tagName;
    if (tag === 'SELECT' || (tag === 'INPUT' && e.key.startsWith('Arrow'))) return;
    const step = e.shiftKey ? 10 : 1;
    switch (e.key) {
      case ' ': toggleEngine(); break;
      case '1': setMode(1); break;
      case '2': setMode(2); break;
      case '3': setMode(3); break;
      case '4': setMode(0); break;
      case 'ArrowLeft': if (mode === 0) setAngle(angleDeg + step); break;
      case 'ArrowRight': if (mode === 0) setAngle(angleDeg - step); break;
      case 'ArrowUp': setThrottle(throttle + 0.1); break;
      case 'ArrowDown': setThrottle(throttle - 0.1); break;
      case ',': setWarp(warpIdx - 1); break;
      case '.': setWarp(warpIdx + 1); break;
      case 'p': case 'P': paused = !paused; syncUi(); break;
      case 'r': case 'R': restart(); break;
      case '+': case '=': zoom(1.5); break;
      case '-': case '_': zoom(1 / 1.5); break;
      case 'f': case 'F': setFocus({ sun: 'earth', earth: 'rocket', rocket: 'sun' }[focus]); break;
      default: return;
    }
    e.preventDefault();
  });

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

  // --- Ereignisse ------------------------------------------------------------
  function checkEvents() {
    if (prev.status === LANDED && T.status === FLYING) hideMessage();

    if (T.status === FLYING && T.fuel <= 0 && prev.fuel > 0) toast('Treibstoff verbraucht – ab jetzt bestimmt nur noch die Schwerkraft die Bahn.');
    if (T.auto_cutoff && !prev.cutoff) {
      toast('Bahngeschwindigkeit weggebremst, Triebwerk aus. Die Rakete fällt jetzt zur Sonne.');
    }

    if (T.status === FLYING && !leftShown && T.r_sun > 2.5 * T.au && T.v_rad > 0) {
      leftShown = true;
      toast('Die Rakete verlässt das innere Sonnensystem.');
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
      } else if (T.status === HIT_EARTH) {
        showMessage('bad', 'Zurück auf die Erde gestürzt', `
          <p>Aufprall mit ${speed} km/s nach ${duration(T.mission_time)}. Um die Erde zu verlassen,
          braucht die Rakete rund 11,2 km/s. Neustart mit <kbd>R</kbd>.</p>`);
      } else {
        const name = PLANETS[T.status - 3].name;
        showMessage('good', `${name} erreicht`, `
          <p>Einschlag mit ${speed} km/s nach ${days} Tagen – nicht die Sonne, aber auch ein Ziel.</p>`);
      }
    }
    if (T.status === FLYING) hLast = T.h_spec;
    prev = { status: T.status, peri: T.peri_count, fuel: T.fuel, cutoff: T.auto_cutoff };
  }
  // --- Geflogene Bahn --------------------------------------------------------
  function consumeLog() {
    const n = T.log_count;
    for (let i = 0; i < n; i++) {
      const x = logBuf[4 * i], y = logBuf[4 * i + 1], xe = logBuf[4 * i + 2], ye = logBuf[4 * i + 3];
      const m = trail.length;
      if (m >= 2) {
        const dE = Math.hypot(xe, ye), r = Math.hypot(x, y);
        const thr = Math.max(1e4, Math.min(0.002 * T.au, 0.02 * dE, 0.02 * r));
        const moved = Math.max(Math.hypot(x - trail[m - 2], y - trail[m - 1]),
          Math.hypot(xe - trailE[m - 2], ye - trailE[m - 1]));
        if (moved < thr && i < n - 1) continue;
      }
      trail.push(x, y);
      trailE.push(xe, ye);
    }
    if (trail.length > 60000) { // ältere Hälfte ausdünnen
      const thin = (a) => {
        const out = [];
        const half = a.length / 2 - ((a.length / 2) % 4);
        for (let i = 0; i < half; i += 4) out.push(a[i], a[i + 1]);
        for (let i = half; i < a.length; i++) out.push(a[i]);
        return out;
      };
      trail = thin(trail);
      trailE = thin(trailE);
    }
  }

  // --- Zeichnen --------------------------------------------------------------
  const stars = [];
  let seed = 12345;
  const rnd = () => (seed = (seed * 1664525 + 1013904223) >>> 0) / 4294967296;
  for (let i = 0; i < 220; i++) stars.push([rnd(), rnd(), 0.2 + 0.6 * rnd(), rnd() < 0.12 ? 1.6 : 1]);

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
    if (label) ctx.fillText(label, x2 + ux * 10 - 3, y2 + uy * 10 + 4);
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

    const [cx, cy] = camera();
    const sx = (x) => w / 2 + (x - cx) * scale;
    const sy = (y) => h / 2 - (y - cy) * scale;
    const auPx = T.au * scale;
    ctx.font = '12px system-ui, sans-serif';
    ctx.lineJoin = 'round';

    // Planetenbahnen (bei starkem Zoom wären die Linienzüge zu grob)
    if (auPx < 20000) {
      ctx.lineWidth = 1;
      for (let i = 0; i < PLANETS.length; i++) {
        const o = orbits[i];
        ctx.strokeStyle = PLANETS[i].color + '55';
        ctx.beginPath();
        for (let j = 0; j < o.length; j += 2) {
          if (j === 0) ctx.moveTo(sx(o[j]), sy(o[j + 1]));
          else ctx.lineTo(sx(o[j]), sy(o[j + 1]));
        }
        ctx.stroke();
      }
    }

    // Sonne
    const sunPx = Math.max(T.r_sun_body * scale, 4);
    const sunX = sx(0), sunY = sy(0);
    if (sunX > -3 * sunPx - 50 && sunX < w + 3 * sunPx + 50 && sunY > -3 * sunPx - 50 && sunY < h + 3 * sunPx + 50) {
      const glow = ctx.createRadialGradient(sunX, sunY, sunPx * 0.9, sunX, sunY, sunPx * 2.2 + 6);
      glow.addColorStop(0, 'rgba(255,200,80,0.55)');
      glow.addColorStop(1, 'rgba(255,200,80,0)');
      ctx.fillStyle = glow;
      ctx.beginPath();
      ctx.arc(sunX, sunY, sunPx * 2.2 + 6, 0, 2 * Math.PI);
      ctx.fill();
    }
    ctx.fillStyle = '#ffd866';
    ctx.beginPath();
    ctx.arc(sunX, sunY, sunPx, 0, 2 * Math.PI);
    ctx.fill();

    // Planeten
    let enlarged = T.r_sun_body * scale < 4;
    for (let i = 0; i < PLANETS.length; i++) {
      const p = PLANETS[i];
      const px = sx(T['p' + i + 'x']), py = sy(T['p' + i + 'y']);
      const rTrue = T['radius' + i] * scale;
      const rPx = Math.max(rTrue, p.minPx);
      if (rTrue < p.minPx) enlarged = true;
      if (px < -rPx - 60 || px > w + rPx + 60 || py < -rPx - 60 || py > h + rPx + 60) continue;
      ctx.fillStyle = p.color;
      ctx.beginPath();
      ctx.arc(px, py, rPx, 0, 2 * Math.PI);
      ctx.fill();
      ctx.fillStyle = '#aab6cc';
      ctx.fillText(p.name, px + Math.min(rPx, 40) * 0.72 + 5, py - Math.min(rPx, 40) * 0.72 - 3);
    }

    // Bahnen der Rakete: relativ zur Erde, wenn die Erde in der Bildmitte steht
    const rel = focus === 'earth';
    const ox = rel ? T.p2x : 0, oy = rel ? T.p2y : 0;
    const path = (arr, stride, off, count) => {
      ctx.beginPath();
      for (let i = 0; i < count; i++) {
        const X0 = sx(arr[i * stride + off] + ox), Y0 = sy(arr[i * stride + off + 1] + oy);
        if (i === 0) ctx.moveTo(X0, Y0); else ctx.lineTo(X0, Y0);
      }
    };

    const flying = T.status === FLYING;
    const rx = sx(T.x), ry = sy(T.y);

    if (trail.length >= 4) {
      ctx.strokeStyle = 'rgba(255,255,255,0.75)';
      ctx.lineWidth = 1.5;
      path(rel ? trailE : trail, 2, 0, trail.length / 2);
      if (flying) ctx.lineTo(rx, ry);
      ctx.stroke();
    }

    if (flying && T.pred_count > 1) {
      const n = T.pred_count;
      ctx.strokeStyle = '#6fd3ff';
      ctx.lineWidth = 1.5;
      ctx.setLineDash([6, 5]);
      path(predBuf, 4, rel ? 2 : 0, n);
      ctx.stroke();
      ctx.setLineDash([]);
      // sonnennächster Punkt der Vorhersage
      let best = 0, bestR = Infinity;
      for (let i = 0; i < n; i++) {
        const r = Math.hypot(predBuf[4 * i], predBuf[4 * i + 1]);
        if (r < bestR) bestR = r, best = i;
      }
      const hit = T.pred_outcome !== 0;
      const mi = hit ? n - 1 : best;
      const mx = sx(predBuf[4 * mi + (rel ? 2 : 0)] + ox), my = sy(predBuf[4 * mi + (rel ? 3 : 1)] + oy);
      if (hit) {
        ctx.strokeStyle = T.pred_outcome === HIT_SUN ? '#6fdc8c' : '#ff6b6b';
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(mx - 5, my - 5); ctx.lineTo(mx + 5, my + 5);
        ctx.moveTo(mx - 5, my + 5); ctx.lineTo(mx + 5, my - 5);
        ctx.stroke();
      } else if (best > 0 && best < n - 1) {
        ctx.strokeStyle = '#6fd3ff';
        ctx.lineWidth = 1.5;
        ctx.beginPath();
        ctx.arc(mx, my, 4, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.fillStyle = '#6fd3ff';
        ctx.fillText(`sonnennächster Punkt: ${fix(T.pred_min_r_sun / T.au, 3)} AE`, mx + 8, my - 6);
      }
    }

    // Rakete
    if (T.status > FLYING) {
      ctx.strokeStyle = '#ff8a5c';
      ctx.lineWidth = 2;
      ctx.beginPath();
      for (let k = 0; k < 8; k++) {
        const a = k * Math.PI / 4;
        ctx.moveTo(rx + 3 * Math.cos(a), ry + 3 * Math.sin(a));
        ctx.lineTo(rx + 9 * Math.cos(a), ry + 9 * Math.sin(a));
      }
      ctx.stroke();
    } else {
      // Geschwindigkeit (relativ zur Bildmitte: in der Erdansicht relativ zur Erde)
      const vx = T.vx - (rel ? T.p2vx : 0), vy = T.vy - (rel ? T.p2vy : 0);
      const v = Math.hypot(vx, vy);
      if (v > 1) arrow(rx, ry, vx, vy, 18 + 14 * Math.log10(1 + v / 300), '#6fdc8c', 'v');
      if (T.thrust > 0 && flying) arrow(rx, ry, T.dir_x, T.dir_y, 26 + 20 * T.throttle, '#ffb347', 'Schub');

      ctx.save();
      ctx.translate(rx, ry);
      ctx.rotate(Math.atan2(-T.dir_y, T.dir_x));
      if (T.thrust > 0) {
        ctx.fillStyle = '#ff9b3d';
        ctx.beginPath();
        ctx.moveTo(-7, -3);
        ctx.lineTo(-7 - 6 - 10 * T.throttle * (0.8 + 0.2 * Math.random()), 0);
        ctx.lineTo(-7, 3);
        ctx.fill();
      }
      ctx.fillStyle = '#f2f5fb';
      ctx.beginPath();
      ctx.moveTo(9, 0);
      ctx.lineTo(2, -3.5);
      ctx.lineTo(-7, -3.5);
      ctx.lineTo(-7, 3.5);
      ctx.lineTo(2, 3.5);
      ctx.closePath();
      ctx.fill();
      ctx.restore();
    }

    // Maßstab
    const len = niceLength(140 / scale);
    const lenPx = len * scale;
    const bx = 14, by = h - 16;
    ctx.strokeStyle = ctx.fillStyle = '#aab6cc';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(bx, by - 5); ctx.lineTo(bx, by); ctx.lineTo(bx + lenPx, by); ctx.lineTo(bx + lenPx, by - 5);
    ctx.stroke();
    const lenText = len >= 0.01 * T.au ? sig(len / 1e9, 3) + ' Mio. km (' + sig(len / T.au, 2) + ' AE)' : sig(len / 1000, 3) + ' km';
    ctx.fillText(lenText, bx + 4, by - 7);
    if (enlarged) {
      const note = 'Sonne und Planeten vergrößert gezeichnet';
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

  function updateHud() {
    const km = 1000;
    const date = new Date((T.date_days + J2000_UNIX_DAYS) * 86400000);
    const dateText = date.toLocaleDateString('de-DE', { day: '2-digit', month: '2-digit', year: 'numeric' }) +
      ' ' + date.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });
    $('clock').innerHTML = `<b>${dateText}</b>` + (T.status === LANDED ? ' · bereit zum Start'
      : ` · Flugzeit ${duration(T.mission_time)}`);

    setText('t-x', dist2(T.x));
    setText('t-y', dist2(T.y));
    setText('t-r', dist2(T.r_sun) + '\n' + sunRadii(T.r_sun));
    const alt = T.d_earth - T.radius2;
    if (T.d_earth < 0.01 * T.au) {
      setText('t-de-label', 'Höhe über der Erde');
      setText('t-de', sig(Math.max(0, alt) / km, 4) + ' km');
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
    setText('t-a', sig(a, 4) + ' m/s²\n' + sig(a / 9.80665, 3) + ' g');
    setText('t-ag', sig(Math.hypot(T.agx, T.agy), 4) + ' m/s²');
    setText('t-at', sig(Math.hypot(T.atx, T.aty), 4) + ' m/s²');

    const deg = ((Math.atan2(T.dir_y, T.dir_x) * 180 / Math.PI) + 360) % 360;
    setText('t-thrust', fix(T.thrust / 1000, 1) + ' kN von ' + fix(T.thrust_max / 1000, 0) + ' kN');
    setText('t-dir', fix(deg, 1) + '°');
    setText('t-mass', fix(T.mass, 0) + ' kg');
    setText('t-fuel', fix(T.fuel, 0) + ' kg · ' + fix(100 * T.fuel / T.fuel0, 1) + ' %');
    setText('t-dv', fix(T.dv_remaining / km, 2) + ' km/s');
    setText('t-dvu', fix(T.dv_used / km, 2) + ' km/s');

    $('thrust-bar').style.width = (100 * T.thrust / T.thrust_max) + '%';
    setText('thrust-val', fix(T.thrust / 1000, 0) + ' kN');
    $('fuel-bar').style.width = (100 * T.fuel / T.fuel0) + '%';
    $('fuel-bar').classList.toggle('low', T.fuel / T.fuel0 < 0.15);
    setText('fuel-val', fix(T.fuel, 0) + ' kg');

    setText('t-h', fix(100 * T.h_spec / T.h_spec0, 1) + ' % des Startwerts');

    let pred = '–', cls = '';
    if (T.status === FLYING) {
      if (T.pred_outcome === HIT_SUN) {
        pred = `trifft die Sonne in ${duration(T.pred_t_end)}`;
        cls = 'good';
      } else if (T.pred_outcome === HIT_EARTH) {
        pred = `fällt in ${duration(T.pred_t_end)} auf die Erde zurück`;
        cls = 'bad';
      } else if (T.pred_outcome) {
        pred = `trifft ${PLANETS[T.pred_outcome - 3].name} in ${duration(T.pred_t_end)}`;
        cls = 'good';
      } else if (T.pred_t_min <= 0) {
        pred = 'entfernt sich von der Sonne';
        cls = 'bad';
      } else {
        pred = `verfehlt die Sonne\nkleinster Abstand ${fix(T.pred_min_r_sun / T.au, 4)} AE\n= ${sunRadii(T.pred_min_r_sun)}`;
        cls = 'bad';
      }
    } else if (T.status === HIT_SUN) {
      pred = 'in der Sonne';
      cls = 'good';
    }
    setText('t-pred', pred, cls);

    // Triebwerksknopf
    const eng = $('engine');
    eng.disabled = T.status > FLYING || (!T.engine && T.fuel <= 0);
    const burning = T.engine && T.fuel > 0;
    eng.textContent = T.fuel <= 0 ? 'Tank leer' : burning ? 'Triebwerk aus' : 'Zünden';
    eng.classList.toggle('on', !!burning);
    let hint = '';
    if (T.status === LANDED && burning) hint = 'Schub zu gering zum Abheben – die Rakete verbrennt Treibstoff am Boden.';

    // Zeitraffer
    const w = WARPS[warpIdx];
    let text = `Zeitraffer ${fix(w, 0)}× · 1 s ≙ ${duration(w)}`;
    if (paused) text += ' · angehalten';
    else if (limitReason && effWarp < 0.8 * w) text += `\ngerade ${sig(effWarp, 2)}× (${limitReason})`;
    setText('warp-info', text + (hint ? '\n' + hint : ''));
  }
  $('warp-info').style.whiteSpace = 'pre-line';

  // --- Hauptschleife ---------------------------------------------------------
  let last = performance.now(), lastHud = 0, frameNo = 0;
  function frame(now) {
    const dtReal = Math.min(0.05, Math.max(0.001, (now - last) / 1000));
    last = now;
    frameNo++;

    if (!paused) {
      const want = dtReal * WARPS[warpIdx];
      let dt = want;
      limitReason = '';
      if (T.status <= FLYING && T.thrust > 0 && dt > dtReal * BURN_WARP_MAX) {
        dt = dtReal * BURN_WARP_MAX;
        limitReason = 'Triebwerk läuft';
      }
      if (autoSlow && T.status === FLYING && dt > 0.03 * T.t_char) {
        dt = Math.max(0.03 * T.t_char, Math.min(want, dtReal));
        limitReason = 'Zeitlupe nahe einem Himmelskörper';
      }
      const done = X.sim_step(dt, 3000);
      if (done < 0.98 * dt) limitReason = 'Rechenlast';
      effWarp = done / dtReal;
      read();
      consumeLog();
      checkEvents();
    }
    if (T.status === FLYING && (frameNo % 2 === 0 || paused)) {
      X.sim_predict(PRED_HORIZON);
      read();
    }
    draw();
    if (now - lastHud > 120) {
      lastHud = now;
      updateHud();
    }
    requestAnimationFrame(frame);
  }

  restart();
  updateHud();
  requestAnimationFrame(frame);
})().catch((err) => {
  document.body.insertAdjacentHTML('afterbegin',
    `<p style="padding:1em;color:#ff6b6b">Das Spiel konnte nicht starten: ${String(err)}</p>`);
  throw err;
});
