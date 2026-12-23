// Feldnamen der Telemetrie in der Reihenfolge von struct Telemetry in src/sim.h.
// Jedes Feld ist ein double; tests/test_wasm.js prüft, dass die Länge passt.
// Körper: 0 Merkur, 1 Venus, 2 Erde, 3 Mars, 4 Mond (nur im Spielmaßstab).
const TELEMETRY_BODIES = 5;
const TELEMETRY_FIELDS = (() => {
  const each = (f) => Array.from({ length: TELEMETRY_BODIES }, (_, i) => f(i)).flat();
  return [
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
    'pred_count', 'pred_outcome', 'pred_min_r_sun', 'pred_t_min', 'pred_t_end', 'pred_impact_speed',
    'world', 'n_bodies', 'scale_k',
    'ref_body', 'near_body', 'soi_ratio', 'alt',
    'v_ref', 'v_surf', 'v_vert', 'land_limit', 'tilt_cos',
    'land_body', 'landings', 'last_land_speed',
    'energy', 'v_escape', 'orbit_angle',
    'swing_count', 'swing_gain', 'swing_body',
    'pull_body', 'r_out', 'infinite_fuel',
    ...each((i) => 'pred_min_d' + i),
    ...each((i) => ['p' + i + 'x', 'p' + i + 'y', 'p' + i + 'vx', 'p' + i + 'vy']),
    ...each((i) => 'rot' + i),
    ...each((i) => 'radius' + i),
    ...each((i) => 'soi' + i),
    ...each((i) => 'vesc' + i),
    'au', 'r_sun_body',
  ];
})();

if (typeof module !== 'undefined') module.exports = { TELEMETRY_FIELDS };
