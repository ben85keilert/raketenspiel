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
  for (const name of ['sim_init', 'sim_set_engine', 'sim_set_throttle', 'sim_set_mode', 'sim_set_angle',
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
  X.sim_init(9000, 1000, 9000, 300e3, 40e3 / Math.log(10));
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

  const n = X.sim_predict(3 * 365.25 * DAY);
  t = T();
  check(n > 50 && n === t.pred_count, 'Vorhersagepunkte: ' + n);
  const pred = new Float64Array(X.memory.buffer, X.sim_predict_buffer(), 4 * n);
  check(Math.abs(pred[0] - t.x) < 1 && Math.abs(pred[1] - t.y) < 1, 'Vorhersage beginnt nicht bei der Rakete');
  check(X.sim_orbit(2, 200) === 200, 'sim_orbit');

  if (failures) {
    console.log(failures + ' failed');
    process.exit(1);
  }
  console.log('all passed');
});
