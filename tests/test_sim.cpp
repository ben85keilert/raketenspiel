// Physiktests für den Kern, nativ übersetzt (make test-native).
#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "sim.h"

using namespace sim;

static int failures = 0;

#define CHECK(cond, ...)                              \
  do {                                                \
    if (!(cond)) {                                    \
      ++failures;                                     \
      std::printf("FEHLER %s:%d: ", __FILE__, __LINE__); \
      std::printf(__VA_ARGS__);                       \
      std::printf("\n");                              \
    }                                                 \
  } while (0)

// Standardrakete des Spiels: 1 t leer, 9 t Treibstoff, 300 kN
static const double DRY = 1000, FUEL = 9000, THRUST = 300e3;
static double ve_for_dv(double dv) { return dv / std::log((DRY + FUEL) / DRY); }
static const double T0 = 9000.0; // Tage seit J2000

static void run(double seconds, double dt) {
  for (double t = 0; t < seconds;) {
    double adv = sim_step(dt, 4096);
    t += adv;
    if (adv <= 0) break;
  }
}

static void test_math() {
  double max_err = 0;
  for (int i = -200000; i <= 200000; ++i) {
    double x = i * 0.00731, s, c;
    sincos(x, s, c);
    max_err = std::fmax(max_err, std::fabs(s - std::sin(x)));
    max_err = std::fmax(max_err, std::fabs(c - std::cos(x)));
  }
  CHECK(max_err < 5e-16, "sincos: max. Abweichung %.3g", max_err);
  double max_rel = 0;
  for (double x = 1e-6; x < 1e7; x *= 1.0137) {
    double ref = std::log(x);
    max_rel = std::fmax(max_rel, std::fabs(ln(x) - ref) / std::fmax(1.0, std::fabs(ref)));
  }
  CHECK(max_rel < 5e-16, "ln: max. Abweichung %.3g", max_rel);
  double max_exp = 0;
  for (double x = -40; x < 40; x += 0.0371) max_exp = std::fmax(max_exp, std::fabs(sim::exp(x) / std::exp(x) - 1));
  CHECK(max_exp < 5e-15, "exp: max. Abweichung %.3g", max_exp);
  std::printf("  Mathematik: sincos %.2g, ln %.2g\n", max_err, max_rel);
}

static void test_kepler() {
  sim_init(WORLD_REAL, T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  const char* names[] = {"Merkur", "Venus", "Erde", "Mars"};
  const double periods_days[] = {87.969, 224.701, 365.256, 686.980}; // siderisch, NASA Fact Sheets
  for (int i = 0; i < 4; ++i) {
    double a = body_semi_major_axis(i), e = body_eccentricity(i), T = body_period(i);
    double mu = a * a * a * std::pow(2 * M_PI / T, 2); // n^2 a^3 = G (M + m)
    Body b0;
    body_state(i, 0, b0);
    double h0 = b0.x * b0.vy - b0.y * b0.vx;
    double rmin = 1e99, rmax = 0, max_dh = 0, max_dE = 0;
    for (int k = 0; k <= 2000; ++k) {
      Body b;
      body_state(i, T * k / 2000.0, b);
      double r = std::hypot(b.x, b.y), v2 = b.vx * b.vx + b.vy * b.vy;
      rmin = std::fmin(rmin, r), rmax = std::fmax(rmax, r);
      // 2. Gesetz: Flächengeschwindigkeit (Drehimpuls) konstant
      max_dh = std::fmax(max_dh, std::fabs((b.x * b.vy - b.y * b.vx) / h0 - 1));
      // Vis-viva: v^2 = mu (2/r - 1/a)
      max_dE = std::fmax(max_dE, std::fabs(v2 / (mu * (2 / r - 1 / a)) - 1));
    }
    Body b1;
    body_state(i, T, b1);
    // 1. Gesetz: Ellipse mit der Sonne im Brennpunkt
    CHECK(std::fabs(rmin / (a * (1 - e)) - 1) < 1e-5, "%s: Perihel %.6g", names[i], rmin);
    CHECK(std::fabs(rmax / (a * (1 + e)) - 1) < 1e-5, "%s: Aphel %.6g", names[i], rmax);
    CHECK(max_dh < 1e-12, "%s: Drehimpuls schwankt um %.3g", names[i], max_dh);
    CHECK(max_dE < 1e-12, "%s: Vis-viva verletzt um %.3g", names[i], max_dE);
    CHECK(std::hypot(b1.x - b0.x, b1.y - b0.y) < 1e-3 * 1e3, "%s: Bahn nicht geschlossen", names[i]);
    // 3. Gesetz: Umlaufzeit gegen den Literaturwert
    CHECK(std::fabs(T / DAY / periods_days[i] - 1) < 2e-5, "%s: Umlaufzeit %.4f d", names[i], T / DAY);
    std::printf("  %-6s T = %9.4f d  (Literatur %8.3f d)\n", names[i], T / DAY, periods_days[i]);
  }
}

// Rakete antriebslos auf einer Ellipse um die Sonne, Planeten ohne Masse:
// Sie muss nach einem Umlauf wieder am Ausgangspunkt sein.
static void test_integrator() {
  sim_init(WORLD_REAL, T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  debug_scale_planet_gm(0);
  double r0 = 0.6 * AU, v0 = 0.8 * std::sqrt(GM_SUN / r0);
  debug_set_rocket(r0, 0, 0, v0);
  double a = 1 / (2 / r0 - v0 * v0 / GM_SUN);
  double T = 2 * M_PI * std::sqrt(a * a * a / GM_SUN);
  double E0 = v0 * v0 / 2 - GM_SUN / r0;
  for (int k = 0; k < 500; ++k) sim_step(T / 500, 4096);
  const Telemetry& t = *sim_telemetry();
  double E1 = (t.vx * t.vx + t.vy * t.vy) / 2 - GM_SUN / t.r_sun;
  double miss = std::hypot(t.x - r0, t.y);
  CHECK(miss < 1e-6 * r0, "Bahn schließt nicht: %.3g m", miss);
  CHECK(std::fabs(E1 / E0 - 1) < 1e-8, "Energiefehler %.3g", E1 / E0 - 1);
  CHECK(t.peri_count == 1, "Periheldurchgänge: %g", t.peri_count);
  double rp = 2 * a - r0; // Start im Aphel
  CHECK(std::fabs(t.peri_r / rp - 1) < 1e-6, "Perihel %.6g statt %.6g", t.peri_r, rp);
  std::printf("  Integrator: Schließfehler %.3g m, Energiefehler %.2g\n", miss, E1 / E0 - 1);
}

static void test_landed() {
  sim_init(WORLD_REAL, T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  // 20 % Schub = 60 kN bei 10 t: 6 m/s^2 < 9,8 m/s^2 -> bleibt stehen, verbrennt aber.
  sim_set_throttle(0.2);
  sim_set_engine(1);
  sim_step(10, 100);
  const Telemetry& t = *sim_telemetry();
  CHECK(t.status == LANDED, "hebt mit 20 %% Schub ab");
  CHECK(t.fuel < FUEL, "verbrennt am Boden keinen Treibstoff");
  // ... bis sie leicht genug ist: m < F/g = 60 kN / 9,82 = 6,1 t
  run(3600, 10);
  CHECK(t.status != LANDED, "hebt nie ab");
  std::printf("  Boden: Abheben mit 20 %% Schub erst bei erleichterter Rakete, Status %g\n", t.status);
}

// Das Lehrstück: mit vollem Schub immer genau auf die Sonne zielen.
static double test_to_sun(double dv, double expect_lo_au, double expect_hi_au) {
  sim_init(WORLD_REAL, T0, DRY, FUEL, THRUST, ve_for_dv(dv));
  sim_set_mode(MODE_TO_SUN);
  sim_set_engine(1);
  const Telemetry& t = *sim_telemetry();
  run(2 * 3600, 2); // Brennphase fein
  double pred = 0;
  for (int day = 0; day < 400 && t.peri_count < 1 && t.status == FLYING; ++day) {
    if (t.fuel == 0 && pred == 0) {
      sim_predict(3 * 365.25 * DAY, -1);
      pred = t.pred_min_r_sun;
      CHECK(t.pred_outcome == 0, "Vorhersage meldet Einschlag %g", t.pred_outcome);
    }
    run(DAY, 3600);
  }
  CHECK(t.status == FLYING, "dv %.0f km/s: Status %g statt Vorbeiflug", dv / 1e3, t.status);
  CHECK(t.peri_count >= 1, "dv %.0f km/s: kein Periheldurchgang", dv / 1e3);
  double rp = t.peri_r / AU;
  CHECK(rp > expect_lo_au && rp < expect_hi_au, "dv %.0f km/s: Perihel %.4f AE", dv / 1e3, rp);
  CHECK(t.peri_r > R_SUN, "trifft die Sonne");
  CHECK(std::fabs(pred / t.peri_r - 1) < 0.01, "Vorhersage %.5f AE, geflogen %.5f AE", pred / AU, rp);
  // Schub zur Sonne hat kein Drehmoment: der Drehimpuls bleibt (bis auf die Erdanziehung).
  CHECK(std::fabs(t.h_spec / t.h_spec0 - 1) < 0.02, "Drehimpuls %.4f", t.h_spec / t.h_spec0);
  std::printf("  Zur Sonne, dv %4.0f km/s: Perihel %.4f AE = %5.1f Sonnenradien, Drehimpuls %.1f %%\n",
              dv / 1e3, rp, t.peri_r / R_SUN, 100 * t.h_spec / t.h_spec0);
  return rp;
}

// Die Lösung: die Bahngeschwindigkeit der Erde wegbremsen.
static void test_retro() {
  sim_init(WORLD_REAL, T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  sim_set_mode(MODE_RETRO);
  sim_set_engine(1);
  const Telemetry& t = *sim_telemetry();
  run(3600, 2);
  CHECK(t.auto_cutoff == 1, "keine Abschaltung bei v = 0");
  CHECK(t.fuel > 0, "Treibstoff reicht nicht");
  sim_predict(3 * 365.25 * DAY, -1);
  CHECK(t.pred_outcome == HIT_SUN, "Vorhersage: %g", t.pred_outcome);
  for (int day = 0; day < 120 && t.status == FLYING; ++day) run(DAY, 3600);
  CHECK(t.status == HIT_SUN, "Status %g statt Sonnentreffer", t.status);
  // Freier Fall aus 1 AE aus der Ruhe: T/(4 sqrt 2) = 64,6 Tage
  CHECK(std::fabs(t.mission_time / DAY - 64.6) < 2.0, "Fallzeit %.2f d", t.mission_time / DAY);
  // Fallgeschwindigkeit an der Sonnenoberfläche: sqrt(2 mu (1/R - 1/AE)) = 616 km/s
  CHECK(std::fabs(t.impact_speed / 616.2e3 - 1) < 0.01, "Einschlag mit %.1f km/s", t.impact_speed / 1e3);
  CHECK(std::fabs(t.r_sun / R_SUN - 1) < 1e-6, "Einschlagort %.6f Sonnenradien", t.r_sun / R_SUN);
  std::printf("  Retrograd, dv 40 km/s: Treffer nach %.1f Tagen, dv verbraucht %.1f km/s, Einschlag mit %.0f km/s\n",
              t.mission_time / DAY, t.dv_used / 1e3, t.impact_speed / 1e3);
}


// --- Spielmaßstab ------------------------------------------------------------
// Rakete der Stufe „Pilot“: 10 t, davon zwei Drittel Treibstoff, Δv 30 km/s,
// Schub 2,5-mal so groß wie ihr Gewicht auf der (vergrößerten) Erde.
static const double K_M0 = 10000, K_FUEL = 6667, K_DRY = K_M0 - K_FUEL;
static const double K_STEP = 40000.0 / 60; // ein Bild bei Zeitlupe nahe einem Körper

static void kids_init(bool infinite, double land_factor, double tilt_cos) {
  sim_init(WORLD_KIDS, T0, K_DRY, K_FUEL, 1.0, 30e3 / std::log(K_M0 / K_DRY));
  const Telemetry& t = *sim_telemetry();
  double g = t.v_esc[EARTH] * t.v_esc[EARTH] / (2 * t.radius[EARTH]);
  sim_init(WORLD_KIDS, T0, K_DRY, K_FUEL, 2.5 * K_M0 * g, 30e3 / std::log(K_M0 / K_DRY));
  sim_set_rules(infinite, land_factor, tilt_cos, 1);
}

// Rakete relativ zu einem Körper setzen: Ort (dx, dy), Geschwindigkeit (dvx, dvy)
static void place_at(int body, double dx, double dy, double dvx, double dvy) {
  const Telemetry& t = *sim_telemetry();
  const Body& b = t.body[body];
  debug_set_rocket(b.x + dx, b.y + dy, b.vx + dvx, b.vy + dvy);
}

static void test_kids_world() {
  kids_init(false, 0.15, 0.7);
  const Telemetry& t = *sim_telemetry();
  CHECK(t.n_bodies == 5 && t.scale_k == 300, "Welt: %g Körper, Maßstab %g", t.n_bodies, t.scale_k);
  CHECK(std::fabs(t.radius[EARTH] / (300 * 6371008.4) - 1) < 1e-12, "Erdradius %g", t.radius[EARTH]);
  // Fluchtgeschwindigkeiten bleiben echt (NASA Fact Sheet: 4,3 / 10,4 / 11,2 / 5,0 / 2,4 km/s)
  const double vesc[] = {4.3, 10.4, 11.2, 5.0, 2.4};
  for (int i = 0; i < 5; ++i)
    CHECK(std::fabs(t.v_esc[i] / 1e3 - vesc[i]) < 0.06, "Fluchtgeschwindigkeit %d: %.3f km/s", i, t.v_esc[i] / 1e3);
  CHECK(std::fabs(t.r_sun_body / AU - 0.05) < 1e-12, "Sonnenradius %g AE", t.r_sun_body / AU);
  // Die Planeten laufen wie im echten Maßstab um die Sonne.
  CHECK(std::fabs(body_period(EARTH) / DAY - 365.2578) < 1e-3, "Erdjahr %.4f d", body_period(EARTH) / DAY);
  // Der Mond bleibt auf seiner Kreisbahn um die Erde und in deren Einflussbereich.
  double a = body_semi_major_axis(MOON), T = body_period(MOON), dmin = 1e99, dmax = 0;
  for (int k = 0; k <= 200; ++k) {
    Body e, m;
    body_state(EARTH, T * k / 200, e);
    body_state(MOON, T * k / 200, m);
    double d = std::hypot(m.x - e.x, m.y - e.y);
    dmin = std::fmin(dmin, d), dmax = std::fmax(dmax, d);
  }
  CHECK(std::fabs(dmin / a - 1) < 1e-12 && std::fabs(dmax / a - 1) < 1e-12, "Mondbahn %g..%g", dmin, dmax);
  CHECK(std::fabs(T / (2 * M_PI * std::sqrt(a * a * a / (body_gm(EARTH) + body_gm(MOON)))) - 1) < 1e-12, "Mondumlauf");
  CHECK(a + t.soi[MOON] < t.soi[EARTH], "Mond ragt aus dem Einflussbereich der Erde");
  CHECK(std::fabs(body_rot_rate(MOON) * T / (2 * M_PI) - 1) < 1e-12, "Mond dreht sich nicht gebunden");
  CHECK(body_rot_rate(VENUS) < 0 && body_rot_rate(EARTH) > 0, "Drehsinn");
  std::printf("  Welt: Mondumlauf %.1f d, Einflussbereiche in Radien: Merkur %.1f, Venus %.1f, Erde %.1f, Mars %.1f, Mond %.1f\n",
              T / DAY, t.soi[0] / t.radius[0], t.soi[1] / t.radius[1], t.soi[2] / t.radius[2],
              t.soi[3] / t.radius[3], t.soi[4] / t.radius[4]);
}

static void test_kids_launch() {
  kids_init(false, 0.15, 0.7);
  const Telemetry& t = *sim_telemetry();
  // Der Startplatz dreht sich mit der Erde: nach einer Vierteldrehung steht er woanders.
  double x0 = t.x - t.body[EARTH].x, y0 = t.y - t.body[EARTH].y;
  run(70 * DAY / 4, 3600);
  double x1 = t.x - t.body[EARTH].x, y1 = t.y - t.body[EARTH].y;
  double c = (x0 * x1 + y0 * y1) / (t.radius[EARTH] * t.radius[EARTH]);
  CHECK(std::fabs(c) < 1e-3 && x0 * y1 - y0 * x1 > 0, "Startplatz dreht sich nicht mit (cos %.4f)", c);
  CHECK(std::fabs(t.v_surf) < 1e-6 && std::fabs(t.alt) < 1e-3, "steht nicht fest: v %.3g, Höhe %.3g", t.v_surf, t.alt);
  CHECK(std::fabs(t.v_rel_earth - 2 * M_PI * t.radius[EARTH] / (70 * DAY)) < 1, "Bodengeschwindigkeit %.1f m/s", t.v_rel_earth);

  // Senkrecht hoch mit vollem Schub, bis die Rakete den Einflussbereich der Erde verlässt
  sim_set_engine(1);
  double burn = 0;
  while (t.ref_body == EARTH && t.status <= FLYING && burn < 40 * DAY) {
    if (t.dv_used > 13e3) sim_set_engine(0);
    sim_step(K_STEP, 4096);
    burn += K_STEP;
  }
  CHECK(t.status == FLYING && t.ref_body == -1, "Status %g, Bezug %g", t.status, t.ref_body);
  CHECK(t.fuel > 0, "Tank leer vor dem Verlassen der Erde");
  std::printf("  Start: Erde verlassen nach %.1f Tagen mit dv %.1f km/s, danach %.1f km/s gegenüber der Erde\n",
              burn / DAY, t.dv_used / 1e3, t.v_rel_earth / 1e3);
}

static void test_kids_sun() {
  // Lehrstück im Spielmaßstab: ganzer Tank, Nase immer zur Sonne
  kids_init(false, 0.15, 0.7);
  const Telemetry& t = *sim_telemetry();
  sim_set_mode(MODE_TO_SUN);
  sim_set_engine(1);
  for (int i = 0; i < 4000 && t.fuel > 0; ++i) sim_step(K_STEP, 4096);
  CHECK(t.fuel == 0 && t.status == FLYING, "Brennphase: Tank %.0f, Status %g", t.fuel, t.status);
  for (int day = 0; day < 400 && t.peri_count < 1 && t.status == FLYING; ++day) run(DAY, 5000);
  CHECK(t.status == FLYING && t.peri_count == 1, "Status %g, Perihel %g", t.status, t.peri_count);
  CHECK(t.peri_r > 3 * t.r_sun_body && t.peri_r < 0.8 * AU, "Perihel %.3f AE", t.peri_r / AU);
  std::printf("  Zur Sonne (dv 30 km/s): vorbei in %.3f AE = %.1f Radien der Spielsonne\n",
              t.peri_r / AU, t.peri_r / t.r_sun_body);

  // Bremsen: fern der Erde gegen die Flugrichtung, bis die Rakete stillsteht
  kids_init(false, 0.15, 0.7);
  const Body e = t.body[EARTH];
  debug_set_rocket(-e.y, e.x, -e.vy, e.vx); // Erdbahn, 90 Grad voraus
  sim_set_mode(MODE_RETRO);
  sim_set_engine(1);
  for (int i = 0; i < 4000 && !t.auto_cutoff; ++i) sim_step(5000, 4096);
  CHECK(t.auto_cutoff == 1 && std::hypot(t.vx, t.vy) < 10, "kein Stillstand: v %.1f m/s", std::hypot(t.vx, t.vy));
  sim_set_engine(0);
  sim_predict(3 * 365.25 * DAY, -1);
  CHECK(t.pred_outcome == HIT_SUN, "Vorhersage %g", t.pred_outcome);
  for (int day = 0; day < 120 && t.status == FLYING; ++day) run(DAY, 5000);
  CHECK(t.status == HIT_SUN, "Status %g statt Sonnentreffer", t.status);
  std::printf("  Bremsen: Treffer nach %.1f Tagen, dv verbraucht %.1f km/s\n", t.mission_time / DAY, t.dv_used / 1e3);
}

static void test_kids_landing() {
  // Freier Fall aus 5 % des Radius über dem Mars: Aufsetzen mit 0,218-facher Fluchtgeschwindigkeit
  for (int variant = 0; variant < 3; ++variant) {
    const double factor = variant == 0 ? 0.15 : 0.35;
    kids_init(false, factor, 0.7);
    const Telemetry& t = *sim_telemetry();
    double R = t.radius[MARS];
    place_at(MARS, 1.05 * R, 0, 0, body_rot_rate(MARS) * R); // ruht über dem Boden
    if (variant == 2) sim_set_angle(M_PI);                    // Nase nach unten
    for (int i = 0; i < 3000 && t.status == FLYING; ++i) sim_step(K_STEP, 4096);
    if (variant == 1) {
      CHECK(t.status == LANDED && t.land_body == MARS, "Status %g, Körper %g", t.status, t.land_body);
      CHECK(std::fabs(t.last_land_speed / t.v_esc[MARS] - 0.218) < 0.01, "Aufsetzen mit %.3f v_esc", t.last_land_speed / t.v_esc[MARS]);
      CHECK(t.landings == 1 && t.fuel == K_FUEL, "Landungen %g, Tank %.0f", t.landings, t.fuel);
      // Die Rakete steht fest auf dem sich drehenden Mars ...
      run(20 * DAY, 3600);
      CHECK(std::fabs(t.alt) < 1e-3 && t.v_surf < 1e-6, "rutscht: Höhe %.3g, v %.3g", t.alt, t.v_surf);
      // ... und kann wieder starten
      sim_set_engine(1);
      sim_step(K_STEP, 100);
      CHECK(t.status == LANDED, "Start ohne Loslassen der Schubtaste");
      sim_set_engine(0);
      sim_set_engine(1);
      for (int i = 0; i < 200; ++i) sim_step(K_STEP, 4096);
      CHECK(t.status == FLYING && t.alt > 0.2 * R && t.tilt_cos > 0.99, "Neustart: Status %g, Höhe %.2f R", t.status, t.alt / R);
      std::printf("  Landen: sanft genug bei %.2f km/s (Grenze %.2f km/s), Neustart vom Mars gelingt\n",
                  t.last_land_speed / 1e3, t.land_limit / 1e3);
    } else {
      CHECK(t.status == HIT_MARS, "Variante %d: Status %g statt Bruchlandung", variant, t.status);
      CHECK(std::fabs(t.impact_speed / t.v_esc[MARS] - 0.218) < 0.01, "Aufschlag mit %.3f v_esc", t.impact_speed / t.v_esc[MARS]);
      // zurück zum letzten Landeplatz (hier: der Startplatz auf der Erde)
      sim_respawn();
      CHECK(t.status == LANDED && t.land_body == EARTH && t.fuel == K_FUEL, "Zurücksetzen: Status %g", t.status);
    }
  }
}

static void test_kids_assist() {
  struct Case { int body; double alt_radii; bool orbit; const char* name; };
  const Case cases[] = {
      {MARS, 1.5, false, "Mars, aus der Ruhe in 1,5 Radien Höhe"},
      {EARTH, 0.5, true, "Erde, aus der Kreisbahn in 0,5 Radien Höhe"},
      {MOON, 0.6, false, "Mond, aus der Ruhe in 0,6 Radien Höhe"},
      {MERCURY, 0.3, true, "Merkur, aus der Kreisbahn in 0,3 Radien Höhe"},
  };
  for (const Case& c : cases) {
    kids_init(true, 0.35, -1.0);
    const Telemetry& t = *sim_telemetry();
    double R = t.radius[c.body], r = (1 + c.alt_radii) * R;
    place_at(c.body, r, 0, 0, c.orbit ? std::sqrt(body_gm(c.body) / r) : 0);
    sim_set_mode(MODE_LAND);
    double time = 0, max_thrust = 0;
    for (int i = 0; i < 20000 && t.status == FLYING; ++i) {
      sim_step(K_STEP, 4096);
      time += K_STEP;
      max_thrust = std::fmax(max_thrust, t.thrust / t.thrust_max);
    }
    CHECK(t.status == LANDED && t.land_body == c.body, "%s: Status %g", c.name, t.status);
    CHECK(t.last_land_speed <= 0.35 * t.v_esc[c.body], "%s: Aufsetzen mit %.2f km/s", c.name, t.last_land_speed / 1e3);
    CHECK(max_thrust <= 1.0 + 1e-9, "%s: Schub %.3f über dem Höchstwert", c.name, max_thrust);
    std::printf("  Landehilfe %-46s aufgesetzt mit %.2f km/s (%.0f %% der Grenze) nach %.0f s Spielzeit\n",
                c.name, t.last_land_speed / 1e3, 100 * t.last_land_speed / (0.35 * t.v_esc[c.body]), time / 40000);
  }
}

static void test_kids_orbit_and_escape() {
  // Eine Runde um die Erde
  kids_init(false, 0.15, 0.7);
  const Telemetry& t = *sim_telemetry();
  double r = 1.5 * t.radius[EARTH], v = std::sqrt(body_gm(EARTH) / r);
  place_at(EARTH, r, 0, 0, v);
  double T = 2 * M_PI * r / v;
  for (int i = 0; i < 400; ++i) sim_step(T / 400, 4096);
  CHECK(t.ref_body == EARTH && std::fabs(t.orbit_angle / (2 * M_PI) - 1) < 0.03, "Umlaufwinkel %.3f", t.orbit_angle / (2 * M_PI));
  CHECK(t.alt > 0.3 * t.radius[EARTH] && t.alt < 0.7 * t.radius[EARTH], "Bahn nicht stabil: Höhe %.2f R", t.alt / t.radius[EARTH]);
  sim_predict(365.25 * DAY, EARTH);
  CHECK(t.pred_outcome == 0 && t.pred_count > 50 && t.pred_t_end < 1.2 * T, "Vorhersage: %g Punkte, %.2f Umläufe", t.pred_count, t.pred_t_end / T);
  std::printf("  Erdumlauf in 0,5 Radien Höhe: %.1f Tage = %.0f s Spielzeit\n", T / DAY, T / 40000);

  // Fluchtgeschwindigkeit: knapp darunter kehrt die Rakete um, knapp darüber ist sie weg
  for (double f : {0.75, 1.05}) {
    kids_init(false, 0.15, 0.7);
    double r0 = 2.9 * AU, vesc = std::sqrt(2 * GM_SUN / r0);
    debug_set_rocket(0, -r0, 0, -f * vesc);
    CHECK(std::fabs(t.v_escape / vesc - 1) < 1e-12 && (t.energy > 0) == (f > 1), "Energie %g", t.energy);
    for (int day = 0; day < 4000 && t.status == FLYING && !(f < 1 && t.v_rad < 0); day += 5) run(5 * DAY, 20000);
    if (f > 1) CHECK(t.status == ESCAPED && t.r_sun > t.r_out, "Status %g bei %.2f AE", t.status, t.r_sun / AU);
    else CHECK(t.status == FLYING && t.r_sun > t.r_out && t.v_rad < 0, "Status %g, r %.2f AE", t.status, t.r_sun / AU);
  }
  std::printf("  Fluchtgeschwindigkeit bei 1 AE: %.1f km/s (Erde: %.1f km/s)\n",
              std::sqrt(2 * GM_SUN / AU) / 1e3, std::sqrt(GM_SUN / AU) / 1e3);
}

// Schwung holen: antriebslos an der Venus vorbei. Hinter ihr vorbei gewinnt die
// Rakete Tempo um die Sonne, vor ihr vorbei verliert sie welches.
static void test_kids_swingby() {
  double best = 0, worst = 0;
  int counted = 0;
  for (int side = -1; side <= 1; side += 2) {
    kids_init(false, 0.15, 0.7);
    const Telemetry& t = *sim_telemetry();
    const Body v = t.body[VENUS];
    double rs = std::hypot(v.x, v.y), rx = v.x / rs, ry = v.y / rs; // weg von der Sonne
    double tx = -ry, ty = rx;                                        // Flugrichtung der Venus
    double d = 1.5 * t.soi[VENUS], b = side * 3.0 * t.radius[VENUS], u = 6e3;
    // kommt von innen (Sonnenseite) mit 6 km/s auf die Venus zu, seitlich versetzt
    place_at(VENUS, -rx * d + tx * b, -ry * d + ty * b, rx * u, ry * u);
    double v0 = std::hypot(t.vx, t.vy);
    bool inside = false;
    for (int i = 0; i < 4000 && t.status == FLYING; ++i) {
      sim_step(5000, 4096);
      if (t.ref_body == VENUS) inside = true;
      if (inside && t.ref_body == -1) break;
    }
    CHECK(inside && t.status == FLYING, "Seite %d: Venus nicht passiert (Status %g)", side, t.status);
    double gain = std::hypot(t.vx, t.vy) - v0;
    best = std::fmax(best, gain), worst = std::fmin(worst, gain);
    counted += static_cast<int>(t.swing_count);
    if (t.swing_count) CHECK(t.swing_body == VENUS && std::fabs(t.swing_gain - gain) < 600, "gemeldet %.0f, gemessen %.0f", t.swing_gain, gain);
  }
  CHECK(best > 1000 && worst < -1000, "Tempoänderung %.0f / %.0f m/s", best, worst);
  CHECK(counted == 1, "Schwungholen %d-mal gezählt", counted);
  std::printf("  Schwung holen an der Venus: %+.1f km/s auf der einen, %+.1f km/s auf der anderen Seite\n", best / 1e3, worst / 1e3);
}

int main() {
  std::printf("Mathematik\n");
  test_math();
  std::printf("Keplersche Gesetze\n");
  test_kepler();
  std::printf("Integrator\n");
  test_integrator();
  std::printf("Start\n");
  test_landed();
  std::printf("Flug\n");
  double r40 = test_to_sun(40e3, 0.3, 0.6);
  double r150 = test_to_sun(150e3, 0.1, 0.25);
  double r1000 = test_to_sun(1000e3, 0.01, 0.06);
  CHECK(r40 > r150 && r150 > r1000, "mehr Schub bringt nicht näher heran");
  test_retro();
  std::printf("Spielmaßstab\n");
  test_kids_world();
  test_kids_launch();
  test_kids_sun();
  test_kids_landing();
  test_kids_assist();
  test_kids_orbit_and_escape();
  test_kids_swingby();
  if (failures) {
    std::printf("%d failed\n", failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
