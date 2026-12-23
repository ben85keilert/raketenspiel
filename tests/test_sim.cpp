// Physiktests für den Kern, nativ übersetzt (make test-native).
#include <cmath>
#include <cstdio>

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
  std::printf("  Mathematik: sincos %.2g, ln %.2g\n", max_err, max_rel);
}

static void test_kepler() {
  sim_init(T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  const char* names[] = {"Merkur", "Venus", "Erde", "Mars"};
  const double periods_days[] = {87.969, 224.701, 365.256, 686.980}; // siderisch, NASA Fact Sheets
  for (int i = 0; i < N_PLANETS; ++i) {
    double a = planet_semi_major_axis(i), e = planet_eccentricity(i), T = planet_period(i);
    double mu = a * a * a * std::pow(2 * M_PI / T, 2); // n^2 a^3 = G (M + m)
    Body b0;
    planet_state(i, 0, b0);
    double h0 = b0.x * b0.vy - b0.y * b0.vx;
    double rmin = 1e99, rmax = 0, max_dh = 0, max_dE = 0;
    for (int k = 0; k <= 2000; ++k) {
      Body b;
      planet_state(i, T * k / 2000.0, b);
      double r = std::hypot(b.x, b.y), v2 = b.vx * b.vx + b.vy * b.vy;
      rmin = std::fmin(rmin, r), rmax = std::fmax(rmax, r);
      // 2. Gesetz: Flächengeschwindigkeit (Drehimpuls) konstant
      max_dh = std::fmax(max_dh, std::fabs((b.x * b.vy - b.y * b.vx) / h0 - 1));
      // Vis-viva: v^2 = mu (2/r - 1/a)
      max_dE = std::fmax(max_dE, std::fabs(v2 / (mu * (2 / r - 1 / a)) - 1));
    }
    Body b1;
    planet_state(i, T, b1);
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
  sim_init(T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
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
  sim_init(T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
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
  sim_init(T0, DRY, FUEL, THRUST, ve_for_dv(dv));
  sim_set_mode(MODE_TO_SUN);
  sim_set_engine(1);
  const Telemetry& t = *sim_telemetry();
  run(2 * 3600, 2); // Brennphase fein
  double pred = 0;
  for (int day = 0; day < 400 && t.peri_count < 1 && t.status == FLYING; ++day) {
    if (t.fuel == 0 && pred == 0) {
      sim_predict(3 * 365.25 * DAY);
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
  sim_init(T0, DRY, FUEL, THRUST, ve_for_dv(40e3));
  sim_set_mode(MODE_RETRO);
  sim_set_engine(1);
  const Telemetry& t = *sim_telemetry();
  run(3600, 2);
  CHECK(t.auto_cutoff == 1, "keine Abschaltung bei v = 0");
  CHECK(t.fuel > 0, "Treibstoff reicht nicht");
  sim_predict(3 * 365.25 * DAY);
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
  if (failures) {
    std::printf("%d failed\n", failures);
    return 1;
  }
  std::printf("all passed\n");
  return 0;
}
