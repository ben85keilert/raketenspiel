// Raketenspiel – Physikkern.
//
// Der Kern kommt ohne Standardbibliothek aus (kein <cmath>), damit er sich mit
// clang direkt nach WebAssembly übersetzen lässt (kein Emscripten nötig).
// Alle Größen in SI-Einheiten (m, s, kg), Koordinaten heliozentrisch in der
// Ebene der Ekliptik (2D), x-Achse zum Frühlingspunkt J2000.
//
// Es gibt zwei Welten:
//   WORLD_REAL  echter Maßstab (Stufe „Profi“), ohne Mond
//   WORLD_KIDS  Spielmaßstab: dieselben Bahnen um die Sonne, aber Planeten und
//               Mond 300-fach vergrößert (Masse ebenso, die Fluchtgeschwindigkeit
//               an der Oberfläche bleibt also echt), die Sonne auf 0,05 AE.
#pragma once

namespace sim {

// --- Konstanten (Quellen siehe README, Abschnitt „Zahlenwerte“) -------------
constexpr double AU = 149597870700.0;             // m
constexpr double GM_SUN = 1.32712440041279419e20; // m^3/s^2
constexpr double R_SUN = 695700.0e3;              // m, echter Sonnenradius
constexpr double DAY = 86400.0;                   // s

constexpr int N_BODIES = 5;
enum BodyIndex : int { MERCURY = 0, VENUS = 1, EARTH = 2, MARS = 3, MOON = 4 };
enum World : int { WORLD_REAL = 0, WORLD_KIDS = 1 };

enum Status : int {
  LANDED = 0,      // steht auf einem Körper (Telemetrie: land_body)
  FLYING = 1,
  HIT_SUN = 2,
  HIT_MERCURY = 3, // HIT_MERCURY + Körperindex: Aufschlag
  HIT_VENUS = 4,
  HIT_EARTH = 5,
  HIT_MARS = 6,
  HIT_MOON = 7,
  ESCAPED = 8,     // mit Fluchtgeschwindigkeit über den Rand der Spielwelt hinaus
};

enum Mode : int {
  MODE_MANUAL = 0, // fester Winkel im Raum (Pfeiltasten drehen)
  MODE_TO_SUN = 1, // Schub zeigt immer genau zur Sonne
  MODE_RETRO = 2,  // Schub gegen die Flugrichtung
  MODE_PRO = 3,    // Schub in Flugrichtung
  MODE_LAND = 4,   // Landehilfe: bremst und setzt selbst auf
};
// Flugrichtung heißt: Geschwindigkeit um die Sonne. Im Spielmaßstab gilt nahe
// einem Planeten oder dem Mond die Geschwindigkeit relativ zu diesem Körper.

struct Body {
  double x, y, vx, vy;
};

// Alles, was die Oberfläche anzeigt. Nur double-Felder; die Reihenfolge muss
// zu docs/telemetry.js passen (sim_telemetry_count() prüft die Länge).
struct Telemetry {
  double t;            // s seit Simulationsbeginn
  double date_days;    // Tage seit J2000
  double status;       // Status
  double mission_time; // s seit dem ersten Abheben (bleibt am Ende stehen)
  double x, y, vx, vy; // Rakete, heliozentrisch
  double ax, ay;       // Beschleunigung gesamt
  double agx, agy;     // Anteil Schwerkraft
  double atx, aty;     // Anteil Schub
  double r_sun;        // Abstand zum Sonnenmittelpunkt
  double v_rad, v_tan; // Geschwindigkeit radial (weg von der Sonne > 0) / tangential
  double h_spec;       // spezifischer Bahndrehimpuls um die Sonne, m^2/s
  double h_spec0;      // derselbe beim Abheben
  double d_earth;      // Abstand zum Erdmittelpunkt
  double v_rel_earth;  // Geschwindigkeit relativ zur Erde
  double mass, fuel, fuel0, dry_mass;
  double thrust, thrust_max, throttle, engine, mode;
  double dir_x, dir_y; // Schubrichtung = Nase (Einheitsvektor)
  double v_exhaust;
  double dv_remaining, dv_used;
  double min_r_sun;    // kleinster Sonnenabstand seit dem Abheben
  double peri_count;   // Zahl der Periheldurchgänge seit dem Abheben
  double peri_r;       // Sonnenabstand beim letzten Periheldurchgang
  double impact_speed; // Geschwindigkeit relativ zum getroffenen Körper
  double auto_cutoff;  // 1, wenn „retrograd“ bei v ≈ 0 den Schub weggenommen hat
  double t_char;       // min. Abstand/Relativgeschwindigkeit über alle Körper, s
  double steps;        // Integrationsschritte im letzten sim_step
  double log_count;    // Punkte im Bahnprotokoll des letzten sim_step
  double pred_count;   // Punkte der Vorhersage
  double pred_outcome; // 0 = kein Einschlag im Vorhersagezeitraum, sonst Status
  double pred_min_r_sun;
  double pred_t_min;   // s ab jetzt bis zum kleinsten Sonnenabstand
  double pred_t_end;   // s ab jetzt bis zum Ende der Vorhersage
  double pred_impact_speed; // Tempo relativ zur Oberfläche beim vorhergesagten Aufsetzen

  double world, n_bodies;
  double scale_k;      // Vergrößerung der Planeten (1 oder 300)
  double ref_body;     // Körper, in dessen Einflussbereich die Rakete ist (-1: Sonne)
  double near_body;    // nächster Körper, gemessen in Anteilen seines Einflussbereichs
  double soi_ratio;    // 0 an der Oberfläche von near_body, 1 am Rand seines Einflussbereichs
  double alt;          // Höhe über near_body
  double v_ref;        // Tempo relativ zu ref_body (bzw. zur Sonne)
  double v_surf;       // Tempo relativ zur Oberfläche von near_body (mit dessen Drehung)
  double v_vert;       // davon senkrecht, steigen > 0
  double land_limit;   // höchstes Aufsetztempo für eine Landung auf near_body (0: Landen aus)
  double tilt_cos;     // cos des Winkels zwischen Nase und Senkrechter über near_body
  double land_body;    // Körper, auf dem die Rakete steht (-1: fliegt)
  double landings;     // gelungene Landungen
  double last_land_speed;
  double energy;       // spezifische Bahnenergie um die Sonne, J/kg (> 0: ungebunden)
  double v_escape;     // Fluchtgeschwindigkeit aus dem Sonnensystem am jetzigen Ort
  double orbit_angle;  // überstrichener Winkel um ref_body seit Eintritt/Start, rad
  double swing_count;  // Vorbeiflüge mit Schwunggewinn ohne Schub
  double swing_gain;   // Tempogewinn um die Sonne beim letzten, m/s
  double swing_body;
  double pull_body;    // wer am stärksten zieht (-1: Sonne)
  double r_out;        // Rand der Spielwelt
  double infinite_fuel;
  double pred_min_d[N_BODIES]; // kleinster Abstand zu den Körpermittelpunkten
  Body body[N_BODIES];
  double rot[N_BODIES];        // Drehwinkel der Körper, rad
  double radius[N_BODIES];
  double soi[N_BODIES];        // Radius des Einflussbereichs
  double v_esc[N_BODIES];      // Fluchtgeschwindigkeit an der Oberfläche
  double au, r_sun_body;
};

// Hilfsfunktionen (auch für die Tests sichtbar)
void sincos(double x, double& s, double& c);
double ln(double x);
double exp(double x);
void body_state(int i, double t, Body& out); // t in s seit Simulationsbeginn
double body_period(int i);                   // Umlaufzeit, s
double body_semi_major_axis(int i);          // m
double body_eccentricity(int i);
double body_gm(int i);
double body_rot_rate(int i);                 // rad/s

// Nur für Tests: Rakete frei in den Raum setzen bzw. Planetenmassen skalieren.
void debug_set_rocket(double x, double y, double vx, double vy);
void debug_scale_planet_gm(double factor);

} // namespace sim

extern "C" {
void sim_init(int world, double t0_days_since_j2000, double dry_mass, double fuel_mass,
              double thrust_max, double v_exhaust);
// Spielregeln: land_factor > 0 erlaubt Landungen bis land_factor * Fluchtgeschwindigkeit
// des Körpers, wenn die Nase höchstens um arccos(tilt_cos) von der Senkrechten abweicht.
void sim_set_rules(int infinite_fuel, double land_factor, double tilt_cos, int refuel);
void sim_set_engine(int on);
void sim_set_throttle(double throttle01);
void sim_set_mode(int mode);
void sim_set_angle(double radians);
void sim_turn(double delta_radians); // dreht die Nase (schaltet auf MODE_MANUAL)
void sim_respawn();                  // zurück auf den letzten Landeplatz, Tank voll
double sim_step(double dt, int max_steps);
int sim_predict(double horizon_seconds, int frame_body);
int sim_orbit(int body, int n_points);
const sim::Telemetry* sim_telemetry();
int sim_telemetry_count();
const double* sim_predict_buffer(); // je Punkt: x, y, x - x_K, y - y_K (K = frame_body)
const double* sim_log_buffer();     // je Punkt: x, y, x - x_K, y - y_K, K (K = ref_body; im freien Raum K = -1, relativ zur Erde)
const double* sim_orbit_buffer();   // je Punkt: x, y (relativ zum Zentralkörper)
int sim_buffer_capacity();          // max. Punkte in Vorhersage und Protokoll
}
