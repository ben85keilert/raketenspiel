// Feldnamen der Telemetrie in der Reihenfolge von struct Telemetry in src/sim.h.
// Jedes Feld ist ein double; tests/test_wasm.js prüft, dass die Länge passt.
const TELEMETRY_FIELDS = [
  't', 'date_days', 'status', 'mission_time',
  'x', 'y', 'vx', 'vy',
  'ax', 'ay', 'agx', 'agy', 'atx', 'aty',
  'r_sun', 'v_rad', 'v_tan',
  'h_spec', 'h_spec0',
  'd_earth', 'v_rel_earth',
  'mass', 'fuel', 'fuel0', 'dry_mass',
  'thrust', 'thrust_max', 'throttle', 'engine', 'mode',
  'dir_x', 'dir_y',
  'v_exhaust',
  'dv_remaining', 'dv_used',
  'min_r_sun', 'peri_count', 'peri_r',
  'impact_speed', 'auto_cutoff', 't_char',
  'steps', 'log_count',
  'pred_count', 'pred_outcome', 'pred_min_r_sun', 'pred_t_min', 'pred_t_end',
  'pred_min_d0', 'pred_min_d1', 'pred_min_d2', 'pred_min_d3',
  'p0x', 'p0y', 'p0vx', 'p0vy',
  'p1x', 'p1y', 'p1vx', 'p1vy',
  'p2x', 'p2y', 'p2vx', 'p2vy',
  'p3x', 'p3y', 'p3vx', 'p3vy',
  'au', 'r_sun_body',
  'radius0', 'radius1', 'radius2', 'radius3',
];

if (typeof module !== 'undefined') module.exports = { TELEMETRY_FIELDS };
