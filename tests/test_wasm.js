// Prüft das gebaute WebAssembly-Modul (docs/sim.wasm.js) so, wie der Browser
// es lädt: Schnittstelle, Telemetrie-Layout und einen Flug zur Sonne.
'use strict';
const fs = require('fs');
const path = require('path');
const { TELEMETRY_FIELDS } = require('../docs/telemetry.js');

const src = fs.readFileSync(path.join(__dirname, '../docs/sim.wasm.js'), 'utf8');
const base64 = /SIM_WASM_BASE64 = "([^"]+)"/.exec(src)[1];
const bytes = Buffer.from(base64, 'base64');

let failures = 0;
function check(cond, msg) {
  if (!cond) {
    failures++;
    console.log('FEHLER: ' + msg);
  }
}

WebAssembly.instantiate(bytes, {}).then(({ instance, module }) => {
  const X = instance.exports;
  check(WebAssembly.Module.imports(module).length === 0, 'Modul hat Importe');
  for (const name of ['sim_init', 'sim_set_rules', 'sim_turn', 'sim_respawn', 'sim_set_engine', 'sim_set_throttle', 'sim_set_mode', 'sim_set_angle',
    'sim_step', 'sim_predict', 'sim_orbit', 'sim_telemetry', 'sim_telemetry_count',
    'sim_predict_buffer', 'sim_log_buffer', 'sim_orbit_buffer', 'sim_buffer_capacity', 'memory']) {
    check(name in X, 'Export fehlt: ' + name);
  }
  check(X.sim_telemetry_count() === TELEMETRY_FIELDS.length,
    `Telemetrie: C++ hat ${X.sim_telemetry_count()} Felder, telemetry.js ${TELEMETRY_FIELDS.length}`);

  const tel = new Float64Array(X.memory.buffer, X.sim_telemetry(), TELEMETRY_FIELDS.length);
  const T = () => Object.fromEntries(TELEMETRY_FIELDS.map((k, i) => [k, tel[i]]));
  const AU = 149597870700, DAY = 86400;

  // Standardrakete, 40 km/s, zur Sonne zielen
  X.sim_init(0, 9000, 1000, 9000, 300e3, 40e3 / Math.log(10));
  let t = T();
  check(t.au === AU, 'au = ' + t.au);
  check(t.radius2 === 6371008.4, 'Erdradius = ' + t.radius2);
  check(Math.abs(Math.hypot(t.p2x, t.p2y) / AU - 1) < 0.02, 'Erde nicht bei 1 AE');
  check(Math.abs(Math.hypot(t.p2vx, t.p2vy) - 29780) < 600, 'Erdgeschwindigkeit');
  check(Math.abs(t.d_earth - t.radius2) < 1e-3, 'Rakete steht nicht auf der Erdoberfläche');
  check(Math.abs(t.dv_remaining - 40e3) < 1e-6, 'dv = ' + t.dv_remaining);

  X.sim_set_mode(1);
  X.sim_set_engine(1);
  for (let i = 0; i < 1800; i++) X.sim_step(2, 4096);
  for (let d = 0; d < 300; d++) {
    for (let i = 0; i < 24; i++) X.sim_step(3600, 4096);
    if (tel[TELEMETRY_FIELDS.indexOf('peri_count')] >= 1) break;
  }
  t = T();
  check(t.status === 1, 'Status ' + t.status);
  check(t.peri_count === 1, 'kein Periheldurchgang');
  check(t.peri_r / AU > 0.4 && t.peri_r / AU < 0.5, 'Perihel ' + t.peri_r / AU);
  console.log(`  Zur Sonne (40 km/s): Perihel ${(t.peri_r / AU).toFixed(4)} AE nach ${(t.mission_time / DAY).toFixed(1)} Tagen`);

  const n = X.sim_predict(3 * 365.25 * DAY, -1);
  t = T();
  check(n > 50 && n === t.pred_count, 'Vorhersagepunkte: ' + n);
  const pred = new Float64Array(X.memory.buffer, X.sim_predict_buffer(), 4 * n);
  check(Math.abs(pred[0] - t.x) < 1 && Math.abs(pred[1] - t.y) < 1, 'Vorhersage beginnt nicht bei der Rakete');
  check(X.sim_orbit(2, 200) === 200, 'sim_orbit');

  // Spielmaßstab: Entdecker macht einen Hüpfer und landet mit der Landehilfe wieder auf der Erde
  X.sim_init(1, 9000, 3333, 6667, 1, 30e3 / Math.log(3));
  t = T();
  check(t.world === 1 && t.n_bodies === 5 && t.scale_k === 300, 'Spielwelt: ' + [t.world, t.n_bodies, t.scale_k]);
  check(Math.abs(t.vesc2 - 11186) < 5 && Math.abs(t.vesc4 - 2375) < 5, 'Fluchtgeschwindigkeit Erde/Mond: ' + [t.vesc2, t.vesc4]);
  const g = t.vesc2 * t.vesc2 / (2 * t.radius2);
  X.sim_init(1, 9000, 3333, 6667, 2.5 * 10000 * g, 30e3 / Math.log(3));
  X.sim_set_rules(1, 0.35, -1, 1);
  t = T();
  check(t.status === 0 && t.land_body === 2 && t.infinite_fuel === 1, 'Start auf der Erde');
  check(Math.abs(t.tilt_cos - 1) < 1e-12 && Math.abs(t.alt) < 1e-3, 'Rakete steht nicht aufrecht am Boden');
  // senkrecht starten, dann drehen: sim_turn dreht die Nase um den angegebenen Winkel
  X.sim_set_engine(1);
  for (let i = 0; i < 60; i++) X.sim_step(667, 4096);
  t = T();
  check(t.status === 1 && t.alt > 0 && t.fuel === 6667, 'hebt nicht ab oder verbraucht Treibstoff: ' + [t.status, t.alt, t.fuel]);
  const a0 = Math.atan2(t.dir_y, t.dir_x);
  X.sim_turn(0.5);
  t = T();
  let da = Math.atan2(t.dir_y, t.dir_x) - a0;
  da = Math.atan2(Math.sin(da), Math.cos(da));
  check(Math.abs(da - 0.5) < 1e-9 && t.mode === 0, 'sim_turn: ' + da);
  X.sim_set_engine(0);
  X.sim_set_mode(4);
  for (let i = 0; i < 20000 && tel[TELEMETRY_FIELDS.indexOf('status')] === 1; i++) X.sim_step(667, 4096);
  t = T();
  check(t.status === 0 && t.land_body === 2 && t.landings === 1, 'Landehilfe: ' + [t.status, t.land_body, t.landings]);
  check(t.last_land_speed <= 0.35 * t.vesc2, 'Aufsetzen mit ' + t.last_land_speed);
  console.log(`  Spielmaßstab: Hüpfer mit Landehilfe, aufgesetzt mit ${(t.last_land_speed / 1000).toFixed(2)} km/s`);

  if (failures) {
    console.log(failures + ' failed');
    process.exit(1);
  }
  console.log('all passed');
});
