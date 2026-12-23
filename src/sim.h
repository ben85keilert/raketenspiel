// Raketenspiel – Physikkern.
//
// Der Kern kommt ohne Standardbibliothek aus (kein <cmath>), damit er sich mit
// clang direkt nach WebAssembly übersetzen lässt (kein Emscripten nötig).
// Alle Größen in SI-Einheiten (m, s, kg), Koordinaten heliozentrisch in der
// Ebene der Ekliptik (2D), x-Achse zum Frühlingspunkt J2000.
#pragma once

namespace sim {

// --- Konstanten (Quellen siehe README, Abschnitt „Zahlenwerte“) -------------
constexpr double AU = 149597870700.0;             // m
constexpr double GM_SUN = 1.32712440041279419e20; // m^3/s^2
constexpr double R_SUN = 695700.0e3;              // m
constexpr double DAY = 86400.0;                   // s

constexpr int N_PLANETS = 4;
enum PlanetIndex : int { MERCURY = 0, VENUS = 1, EARTH = 2, MARS = 3 };

enum Status : int {
  LANDED = 0,      // steht auf der Erde
  FLYING = 1,
  HIT_SUN = 2,
  HIT_MERCURY = 3, // HIT_MERCURY + Planetenindex
  HIT_VENUS = 4,
  HIT_EARTH = 5,
  HIT_MARS = 6,
};

enum Mode : int {
  MODE_MANUAL = 0, // fester Winkel im Raum
  MODE_TO_SUN = 1, // Schub zeigt immer genau zur Sonne
  MODE_RETRO = 2,  // Schub gegen die Geschwindigkeit um die Sonne
  MODE_PRO = 3,    // Schub in Richtung der Geschwindigkeit um die Sonne
};

struct Body {
  double x, y, vx, vy;
};

// Alles, was die Oberfläche anzeigt. Nur double-Felder; die Reihenfolge muss
// zu docs/telemetry.js passen (sim_telemetry_count() prüft die Länge).
struct Telemetry {
  double t;            // s seit Simulationsbeginn
  double date_days;    // Tage seit J2000
  double status;       // Status
  double mission_time; // s seit dem Abheben (bleibt beim Einschlag stehen)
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
  double dir_x, dir_y; // Schubrichtung (Einheitsvektor)
  double v_exhaust;
  double dv_remaining, dv_used;
  double min_r_sun;    // kleinster Sonnenabstand seit dem Abheben
  double peri_count;   // Zahl der Periheldurchgänge seit dem Abheben
  double peri_r;       // Sonnenabstand beim letzten Periheldurchgang
  double impact_speed; // Geschwindigkeit relativ zum getroffenen Körper
  double auto_cutoff;  // 1, wenn „retrograd“ das Triebwerk bei v ≈ 0 abgeschaltet hat
  double t_char;       // min. Abstand/Relativgeschwindigkeit über alle Körper, s
  double steps;        // Integrationsschritte im letzten sim_step
  double log_count;    // Punkte im Bahnprotokoll des letzten sim_step
  double pred_count;   // Punkte der Vorhersage
  double pred_outcome; // 0 = kein Einschlag im Vorhersagezeitraum, sonst Status
  double pred_min_r_sun;
  double pred_t_min;   // s ab jetzt bis zum kleinsten Sonnenabstand
  double pred_t_end;   // s ab jetzt bis zum Ende der Vorhersage
  double pred_min_d[N_PLANETS]; // kleinster Abstand zu den Planetenmittelpunkten
  Body planet[N_PLANETS];
  double au, r_sun_body;
  double radius[N_PLANETS];
};

// Hilfsfunktionen (auch für die Tests sichtbar)
void sincos(double x, double& s, double& c);
double ln(double x);
void planet_state(int i, double t, Body& out); // t in s seit Simulationsbeginn
double planet_period(int i);                   // s
double planet_semi_major_axis(int i);          // m
double planet_eccentricity(int i);

// Nur für Tests: Rakete frei in den Raum setzen bzw. Planetenmassen skalieren.
void debug_set_rocket(double x, double y, double vx, double vy);
void debug_scale_planet_gm(double factor);

} // namespace sim

extern "C" {
void sim_init(double t0_days_since_j2000, double dry_mass, double fuel_mass,
              double thrust_max, double v_exhaust);
void sim_set_engine(int on);
void sim_set_throttle(double throttle01);
void sim_set_mode(int mode);
void sim_set_angle(double radians);
double sim_step(double dt, int max_steps);
int sim_predict(double horizon_seconds);
int sim_orbit(int planet, int n_points);
const sim::Telemetry* sim_telemetry();
int sim_telemetry_count();
const double* sim_predict_buffer(); // je Punkt: x, y, x - x_Erde, y - y_Erde
const double* sim_log_buffer();     // gleiches Format
const double* sim_orbit_buffer();   // je Punkt: x, y
int sim_buffer_capacity();          // max. Punkte in Vorhersage und Protokoll
}
