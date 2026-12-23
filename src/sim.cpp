// Raketenspiel – Physikkern. Siehe sim.h.
#include "sim.h"

#ifdef __wasm__
#define SIM_EXPORT(name) __attribute__((export_name(#name)))
#else
#define SIM_EXPORT(name)
#endif

namespace sim {
namespace {

constexpr double PI = 3.141592653589793238462643383279502884;
constexpr double TWO_PI = 2.0 * PI;
constexpr double DEG = PI / 180.0;
constexpr double LN2 = 0.693147180559945309417232121458176568;

inline double sqrt_(double x) { return __builtin_sqrt(x); }
inline double abs_(double x) { return __builtin_fabs(x); }
inline double floor_(double x) { return __builtin_floor(x); }
inline double min_(double a, double b) { return a < b ? a : b; }
inline double max_(double a, double b) { return a > b ? a : b; }
inline double hyp(double a, double b) { return sqrt_(a * a + b * b); }

// --- Planeten ----------------------------------------------------------------
// Kepler-Elemente zur Epoche J2000, mittlere Ekliptik J2000 (JPL, „Approximate
// Positions of the Planets“, Tabelle 1). Neigung und Knoten bleiben weg (2D).
// GM aus JPL DE440, mittlere Radien aus JPL „Planetary Physical Parameters“.
struct Elements {
  double a_au, e, L_deg, peri_deg, gm, radius;
};
constexpr Elements ELEMENTS[N_PLANETS] = {
    {0.38709927, 0.20563593, 252.25032350, 77.45779628, 2.2031868551e13, 2439.4e3},    // Merkur
    {0.72333566, 0.00677672, 181.97909950, 131.60246718, 3.24858592e14, 6051.8e3},     // Venus
    {1.00000261, 0.01671123, 100.46457166, 102.93768193, 3.98600435507e14, 6371.0084e3}, // Erde (Erde-Mond-Schwerpunkt)
    {1.52371034, 0.09339410, -4.55343205, -23.94362959, 4.2828375816e13, 3389.50e3},   // Mars
};

struct Planet {
  double a, b, e; // große und kleine Halbachse, Exzentrizität
  double n;       // mittlere Bewegung, rad/s (3. Keplersches Gesetz)
  double M0;      // mittlere Anomalie bei t = 0
  double cw, sw;  // cos/sin der Perihellänge
  double gm, radius;
};

Planet P[N_PLANETS];
double gm_scale = 1.0;

constexpr int BUF_POINTS = 4096;
constexpr int ORBIT_POINTS = 1024;
double pred_buf[BUF_POINTS * 4];
double log_buf[BUF_POINTS * 4];
double orbit_buf[ORBIT_POINTS * 2];

// --- Zustand -----------------------------------------------------------------
struct Integ {
  double t;
  double y[4]; // x, y, vx, vy
  double fuel;
  double h;    // Schrittweitenvorschlag der Fehlersteuerung
  Body pl[N_PLANETS]; // Planeten zur Zeit t
};

struct Thrust {
  double F;      // N
  double mdot;   // kg/s
  int mode;
  double ux, uy; // feste Richtung (manuell) bzw. Ersatzrichtung
};

struct Game {
  Integ s;
  int status;
  double t_epoch_days;
  double dry, fuel0, thrust_max, ve;
  double throttle;
  int engine;
  int mode;
  double man_ux, man_uy; // Richtung im manuellen Modus
  double dir_x, dir_y;   // zuletzt geflogene Schubrichtung
  double t_launch, t_stop;
  double h0;
  double min_r;
  int peri_count;
  double peri_r;
  double impact_speed;
  int auto_cutoff;
  int hit_body;          // -1 Sonne, sonst Planetenindex
  double hit_dx, hit_dy; // Lage relativ zum getroffenen Körper
  int steps, log_count;
  // Vorhersage
  int pred_count, pred_outcome;
  double pred_min_r, pred_t_min, pred_t_end;
  double pred_min_d[N_PLANETS];
};

Game G;
Telemetry T;

void refresh_planets(Integ& s) {
  for (int i = 0; i < N_PLANETS; ++i) planet_state(i, s.t, s.pl[i]);
}

// --- Kräfte ------------------------------------------------------------------
void gravity(double t, double x, double y, double& ax, double& ay) {
  double r2 = x * x + y * y;
  double k = -GM_SUN / (r2 * sqrt_(r2));
  ax = k * x;
  ay = k * y;
  for (int i = 0; i < N_PLANETS; ++i) {
    Body b;
    planet_state(i, t, b);
    double dx = x - b.x, dy = y - b.y;
    double d2 = dx * dx + dy * dy;
    double kp = -P[i].gm * gm_scale / (d2 * sqrt_(d2));
    ax += kp * dx;
    ay += kp * dy;
  }
}

void thrust_dir(const Thrust& th, const double* y, double& ux, double& uy) {
  if (th.mode == MODE_TO_SUN) {
    double r = hyp(y[0], y[1]);
    if (r > 0) {
      ux = -y[0] / r;
      uy = -y[1] / r;
      return;
    }
  } else if (th.mode == MODE_RETRO || th.mode == MODE_PRO) {
    double v = hyp(y[2], y[3]);
    if (v > 1e-3) {
      double sgn = th.mode == MODE_PRO ? 1.0 : -1.0;
      ux = sgn * y[2] / v;
      uy = sgn * y[3] / v;
      return;
    }
  }
  ux = th.ux;
  uy = th.uy;
}

void deriv(double t, const double* y, double m, const Thrust& th, double* dy) {
  double ax, ay;
  gravity(t, y[0], y[1], ax, ay);
  if (th.F > 0) {
    double ux, uy;
    thrust_dir(th, y, ux, uy);
    ax += th.F / m * ux;
    ay += th.F / m * uy;
  }
  dy[0] = y[2];
  dy[1] = y[3];
  dy[2] = ax;
  dy[3] = ay;
}

// --- Dormand-Prince 5(4) -----------------------------------------------------
// Ein Versuchsschritt; liefert das Fehlermaß (<= 1 heißt: Toleranz eingehalten).
// Die Masse nimmt während des Schritts linear ab und wird exakt mitgeführt.
double dp_step(double t, const double* y, double m0, const Thrust& th, double h,
               double sc_r, double sc_v, double* yn) {
  double k1[4], k2[4], k3[4], k4[4], k5[4], k6[4], k7[4], w[4];
  const double md = th.mdot;
  deriv(t, y, m0, th, k1);
  for (int j = 0; j < 4; ++j) w[j] = y[j] + h * (1.0 / 5.0) * k1[j];
  deriv(t + h * (1.0 / 5.0), w, m0 - md * h * (1.0 / 5.0), th, k2);
  for (int j = 0; j < 4; ++j) w[j] = y[j] + h * (3.0 / 40.0 * k1[j] + 9.0 / 40.0 * k2[j]);
  deriv(t + h * (3.0 / 10.0), w, m0 - md * h * (3.0 / 10.0), th, k3);
  for (int j = 0; j < 4; ++j)
    w[j] = y[j] + h * (44.0 / 45.0 * k1[j] - 56.0 / 15.0 * k2[j] + 32.0 / 9.0 * k3[j]);
  deriv(t + h * (4.0 / 5.0), w, m0 - md * h * (4.0 / 5.0), th, k4);
  for (int j = 0; j < 4; ++j)
    w[j] = y[j] + h * (19372.0 / 6561.0 * k1[j] - 25360.0 / 2187.0 * k2[j] +
                       64448.0 / 6561.0 * k3[j] - 212.0 / 729.0 * k4[j]);
  deriv(t + h * (8.0 / 9.0), w, m0 - md * h * (8.0 / 9.0), th, k5);
  for (int j = 0; j < 4; ++j)
    w[j] = y[j] + h * (9017.0 / 3168.0 * k1[j] - 355.0 / 33.0 * k2[j] + 46732.0 / 5247.0 * k3[j] +
                       49.0 / 176.0 * k4[j] - 5103.0 / 18656.0 * k5[j]);
  deriv(t + h, w, m0 - md * h, th, k6);
  for (int j = 0; j < 4; ++j)
    yn[j] = y[j] + h * (35.0 / 384.0 * k1[j] + 500.0 / 1113.0 * k3[j] + 125.0 / 192.0 * k4[j] -
                        2187.0 / 6784.0 * k5[j] + 11.0 / 84.0 * k6[j]);
  deriv(t + h, yn, m0 - md * h, th, k7);
  double e[4];
  for (int j = 0; j < 4; ++j)
    e[j] = h * (71.0 / 57600.0 * k1[j] - 71.0 / 16695.0 * k3[j] + 71.0 / 1920.0 * k4[j] -
                17253.0 / 339200.0 * k5[j] + 22.0 / 525.0 * k6[j] - 1.0 / 40.0 * k7[j]);
  return max_(hyp(e[0], e[1]) / sc_r, hyp(e[2], e[3]) / sc_v);
}

// Ein angenommener Schritt, höchstens bis t_end. Rückgabe: 0 oder der Status
// eines Einschlags. `prox` begrenzt den Weg je Schritt auf diesen Bruchteil des
// Abstands zum nächsten Körper – so kann kein Körper übersprungen werden.
int hit_test(const Integ& s) {
  if (hyp(s.y[0], s.y[1]) < R_SUN) return HIT_SUN;
  for (int i = 0; i < N_PLANETS; ++i)
    if (hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y) < P[i].radius) return HIT_MERCURY + i;
  return 0;
}

int advance(Integ& s, Thrust th, double dry, double t_end, double rtol, double prox) {
  const double y[4] = {s.y[0], s.y[1], s.y[2], s.y[3]};
  const double t_old = s.t, fuel_old = s.fuel;
  const double r = hyp(y[0], y[1]), v = hyp(y[2], y[3]);
  double dmin = r;
  double hlim = prox * r / max_(v, 1e-6);
  for (int i = 0; i < N_PLANETS; ++i) {
    double d = hyp(y[0] - s.pl[i].x, y[1] - s.pl[i].y);
    double w = hyp(y[2] - s.pl[i].vx, y[3] - s.pl[i].vy);
    dmin = min_(dmin, d);
    hlim = min_(hlim, prox * d / max_(w, 1e-6));
  }
  const double m0 = dry + s.fuel;
  if (!(th.F > 0) || s.fuel <= 0) {
    th.F = 0;
    th.mdot = 0;
  }

  double h = min_(s.h, hlim);
  bool to_end = false, burnout = false;
  if (t_end - s.t <= h) {
    h = t_end - s.t;
    to_end = true;
  }
  if (th.F > 0) {
    double t_fuel = s.fuel / th.mdot;
    if (t_fuel <= h) {
      h = t_fuel;
      burnout = true;
      to_end = false;
    }
    if (th.mode == MODE_RETRO) {
      // Die Geschwindigkeit soll je Schritt höchstens halbiert werden, sonst
      // würde die Schubrichtung mitten im Schritt umklappen.
      double h_retro = 0.5 * v / (th.F / m0);
      if (h_retro < h) {
        h = h_retro;
        burnout = to_end = false;
      }
    }
  }

  const double sc_r = rtol * dmin, sc_v = rtol * max_(v, 100.0);
  double yn[4], err;
  bool rejected = false;
  for (int tries = 0;; ++tries) {
    err = dp_step(s.t, y, m0, th, h, sc_r, sc_v, yn);
    if (err <= 1.0) break;
    if (tries >= 40 || h < 1e-4) break;
    double f = (err == err) ? 0.9 / sqrt_(sqrt_(err)) : 0.2;
    h *= max_(f, 0.2);
    rejected = true;
    burnout = to_end = false;
  }

  double grow = (err > 1e-8) ? 0.9 / sqrt_(sqrt_(err)) : 5.0;
  grow = min_(5.0, max_(0.2, grow));
  double h_next = h * grow;
  if (!rejected && h < s.h) h_next = max_(h_next, s.h); // nur von außen gekürzt
  s.h = min_(h_next, 1.0e7);

  s.t = to_end ? t_end : s.t + h;
  for (int j = 0; j < 4; ++j) s.y[j] = yn[j];
  if (burnout) {
    s.fuel = 0;
  } else if (th.mdot > 0) {
    s.fuel = max_(0.0, s.fuel - th.mdot * h);
  }
  refresh_planets(s);

  int hit = hit_test(s);
  if (hit) {
    // Der Schritt endet im Inneren des Körpers: per Bisektion auf die
    // Oberfläche zurückgehen, damit Ort und Aufschlaggeschwindigkeit stimmen.
    double lo = 0, hi = h;
    for (int it = 0; it < 30; ++it) {
      double mid = 0.5 * (lo + hi);
      s.t = t_old + mid;
      dp_step(t_old, y, m0, th, mid, sc_r, sc_v, s.y);
      refresh_planets(s);
      if (hit_test(s)) hi = mid; else lo = mid;
    }
    s.t = t_old + hi;
    dp_step(t_old, y, m0, th, hi, sc_r, sc_v, s.y);
    refresh_planets(s);
    s.fuel = max_(0.0, fuel_old - th.mdot * hi);
    int again = hit_test(s);
    if (again) hit = again;
  }
  return hit;
}

// Perihelabstand der Kepler-Bahn um die Sonne, die zum Zustand y gehört.
double osc_perihelion(const double* y) {
  double x = y[0], yy = y[1], vx = y[2], vy = y[3];
  double r = hyp(x, yy), v2 = vx * vx + vy * vy;
  double h = x * vy - yy * vx, rv = x * vx + yy * vy;
  double ex = ((v2 - GM_SUN / r) * x - rv * vx) / GM_SUN;
  double ey = ((v2 - GM_SUN / r) * yy - rv * vy) / GM_SUN;
  return h * h / (GM_SUN * (1.0 + hyp(ex, ey)));
}

double thrust_now() {
  return (G.engine && G.s.fuel > 0) ? G.throttle * G.thrust_max : 0.0;
}

// Richtung, in die die stehende Rakete zeigt; dort steht sie auch auf der Erde.
void landed_dir(const Body& e, double& ux, double& uy) {
  if (G.mode == MODE_TO_SUN) {
    double r = hyp(e.x, e.y);
    ux = -e.x / r;
    uy = -e.y / r;
  } else if (G.mode == MODE_RETRO || G.mode == MODE_PRO) {
    double v = hyp(e.vx, e.vy);
    double sgn = G.mode == MODE_PRO ? 1.0 : -1.0;
    ux = sgn * e.vx / v;
    uy = sgn * e.vy / v;
  } else {
    ux = G.man_ux;
    uy = G.man_uy;
  }
}

void liftoff() {
  refresh_planets(G.s);
  const Body& e = G.s.pl[EARTH];
  double ux, uy;
  landed_dir(e, ux, uy);
  double R = P[EARTH].radius + 1.0;
  G.s.y[0] = e.x + R * ux;
  G.s.y[1] = e.y + R * uy;
  G.s.y[2] = e.vx;
  G.s.y[3] = e.vy;
  G.s.h = 1.0;
  G.dir_x = ux;
  G.dir_y = uy;
  G.status = FLYING;
  G.t_launch = G.s.t;
  G.h0 = G.s.y[0] * G.s.y[3] - G.s.y[1] * G.s.y[2];
  G.min_r = hyp(G.s.y[0], G.s.y[1]);
}

void log_point(double* buf, int& n, const Integ& s) {
  if (n >= BUF_POINTS) return;
  double* p = buf + 4 * n++;
  p[0] = s.y[0];
  p[1] = s.y[1];
  p[2] = s.y[0] - s.pl[EARTH].x;
  p[3] = s.y[1] - s.pl[EARTH].y;
}

void update_telemetry() {
  const Integ& s = G.s;
  T.t = s.t;
  T.date_days = G.t_epoch_days + s.t / DAY;
  T.status = G.status;
  double m = G.dry + s.fuel;
  double F = thrust_now();
  double x, y, vx, vy, ux, uy;
  double agx = 0, agy = 0, atx = 0, aty = 0;
  const Body& e = s.pl[EARTH];

  if (G.status == LANDED) {
    landed_dir(e, ux, uy);
    x = e.x + P[EARTH].radius * ux;
    y = e.y + P[EARTH].radius * uy;
    vx = e.vx;
    vy = e.vy;
    // Die Rakete wird von der Erde mitgetragen: Sie erfährt deren Bahnbeschleunigung.
    double re = hyp(e.x, e.y), k = -GM_SUN / (re * re * re);
    agx = k * e.x;
    agy = k * e.y;
    T.mission_time = 0;
    G.h0 = x * vy - y * vx;
  } else if (G.status == FLYING) {
    x = s.y[0];
    y = s.y[1];
    vx = s.y[2];
    vy = s.y[3];
    Thrust th{F, 0, G.mode, G.mode == MODE_MANUAL ? G.man_ux : G.dir_x,
              G.mode == MODE_MANUAL ? G.man_uy : G.dir_y};
    thrust_dir(th, s.y, ux, uy);
    gravity(s.t, x, y, agx, agy);
    atx = F / m * ux;
    aty = F / m * uy;
    T.mission_time = s.t - G.t_launch;
  } else {
    double bx = 0, by = 0, bvx = 0, bvy = 0;
    if (G.hit_body >= 0) {
      const Body& b = s.pl[G.hit_body];
      bx = b.x, by = b.y, bvx = b.vx, bvy = b.vy;
    }
    x = bx + G.hit_dx;
    y = by + G.hit_dy;
    vx = bvx;
    vy = bvy;
    ux = G.dir_x;
    uy = G.dir_y;
    F = 0;
    T.mission_time = G.t_stop - G.t_launch;
  }

  T.x = x, T.y = y, T.vx = vx, T.vy = vy;
  T.agx = agx, T.agy = agy, T.atx = atx, T.aty = aty;
  T.ax = agx + atx, T.ay = agy + aty;
  double r = hyp(x, y);
  T.r_sun = r;
  T.v_rad = r > 0 ? (x * vx + y * vy) / r : 0;
  T.v_tan = r > 0 ? (x * vy - y * vx) / r : 0;
  T.h_spec = x * vy - y * vx;
  T.h_spec0 = G.h0;
  T.d_earth = hyp(x - e.x, y - e.y);
  T.v_rel_earth = hyp(vx - e.vx, vy - e.vy);
  T.mass = m, T.fuel = s.fuel, T.fuel0 = G.fuel0, T.dry_mass = G.dry;
  T.thrust = F, T.thrust_max = G.thrust_max, T.throttle = G.throttle;
  T.engine = G.engine, T.mode = G.mode;
  T.dir_x = ux, T.dir_y = uy;
  T.v_exhaust = G.ve;
  T.dv_remaining = G.ve * ln(m / G.dry);
  T.dv_used = G.ve * ln((G.dry + G.fuel0) / m);
  T.min_r_sun = G.status == LANDED ? r : G.min_r;
  T.peri_count = G.peri_count, T.peri_r = G.peri_r;
  T.impact_speed = G.impact_speed;
  T.auto_cutoff = G.auto_cutoff;

  double v = hyp(vx, vy);
  double tc = r / max_(v, 1e-6);
  for (int i = 0; i < N_PLANETS; ++i) {
    double d = hyp(x - s.pl[i].x, y - s.pl[i].y);
    double w = hyp(vx - s.pl[i].vx, vy - s.pl[i].vy);
    tc = min_(tc, d / max_(w, 1e-6));
    T.planet[i] = s.pl[i];
    T.radius[i] = P[i].radius;
    T.pred_min_d[i] = G.pred_min_d[i];
  }
  T.t_char = tc;
  T.steps = G.steps, T.log_count = G.log_count;
  T.pred_count = G.pred_count, T.pred_outcome = G.pred_outcome;
  T.pred_min_r_sun = G.pred_min_r, T.pred_t_min = G.pred_t_min, T.pred_t_end = G.pred_t_end;
  T.au = AU, T.r_sun_body = R_SUN;
}

void clear_prediction() {
  G.pred_count = 0;
  G.pred_outcome = 0;
  G.pred_min_r = 0;
  G.pred_t_min = 0;
  G.pred_t_end = 0;
  for (int i = 0; i < N_PLANETS; ++i) G.pred_min_d[i] = 0;
}

} // namespace

// --- Mathematik ohne libm ----------------------------------------------------
void sincos(double x, double& s, double& c) {
  // Reduktion auf [-pi/4, pi/4] (pi/2 in zwei Teilen, Cody-Waite), dann Taylor.
  constexpr double TWO_OVER_PI = 0.63661977236758134308;
  constexpr double PIO2_HI = 1.57079632673412561417e+00;
  constexpr double PIO2_LO = 6.07710050650619224932e-11;
  double k = floor_(x * TWO_OVER_PI + 0.5);
  double y = (x - k * PIO2_HI) - k * PIO2_LO;
  double z = y * y;
  double sp = y * (1.0 + z * (-1.0 / 6.0 + z * (1.0 / 120.0 + z * (-1.0 / 5040.0 + z * (1.0 / 362880.0 +
              z * (-1.0 / 39916800.0 + z * (1.0 / 6227020800.0 + z * (-1.0 / 1307674368000.0 +
              z * (1.0 / 355687428096000.0)))))))));
  double cp = 1.0 + z * (-0.5 + z * (1.0 / 24.0 + z * (-1.0 / 720.0 + z * (1.0 / 40320.0 +
              z * (-1.0 / 3628800.0 + z * (1.0 / 479001600.0 + z * (-1.0 / 87178291200.0 +
              z * (1.0 / 20922789888000.0 + z * (-1.0 / 6402373705728000.0)))))))));
  switch (static_cast<int>(static_cast<long long>(k) & 3)) {
    case 0: s = sp, c = cp; break;
    case 1: s = cp, c = -sp; break;
    case 2: s = -sp, c = -cp; break;
    default: s = -cp, c = sp; break;
  }
}

double ln(double x) {
  if (!(x > 0)) return -1.0e300;
  int k = 0;
  while (x > 1.5) x *= 0.5, ++k;
  while (x < 0.75) x *= 2.0, --k;
  // ln x = 2 artanh((x-1)/(x+1)), Reihe bis z^21 (|z| <= 0,2)
  double z = (x - 1.0) / (x + 1.0), z2 = z * z, sum = 0;
  for (int i = 21; i >= 1; i -= 2) sum = sum * z2 + 1.0 / i;
  return k * LN2 + 2.0 * z * sum;
}

// Planetenort aus der Kepler-Gleichung E - e sin E = M (Newton-Verfahren).
void planet_state(int i, double t, Body& out) {
  const Planet& p = P[i];
  double M = p.M0 + p.n * t;
  M -= TWO_PI * floor_(M / TWO_PI + 0.5); // [-pi, pi]
  double sE, cE;
  sincos(M, sE, cE);
  double E = M + p.e * sE;
  for (int it = 0; it < 12; ++it) {
    sincos(E, sE, cE);
    double dE = (E - p.e * sE - M) / (1.0 - p.e * cE);
    E -= dE;
    if (abs_(dE) < 1e-14) break;
  }
  double xo = p.a * (cE - p.e), yo = p.b * sE;
  double Ed = p.n / (1.0 - p.e * cE);
  double vxo = -p.a * sE * Ed, vyo = p.b * cE * Ed;
  out.x = p.cw * xo - p.sw * yo;
  out.y = p.sw * xo + p.cw * yo;
  out.vx = p.cw * vxo - p.sw * vyo;
  out.vy = p.sw * vxo + p.cw * vyo;
}

double planet_period(int i) { return TWO_PI / P[i].n; }
double planet_semi_major_axis(int i) { return P[i].a; }
double planet_eccentricity(int i) { return P[i].e; }

void debug_set_rocket(double x, double y, double vx, double vy) {
  G.s.y[0] = x, G.s.y[1] = y, G.s.y[2] = vx, G.s.y[3] = vy;
  G.s.h = 1.0;
  G.status = FLYING;
  G.t_launch = G.s.t;
  G.h0 = x * vy - y * vx;
  G.min_r = hyp(x, y);
  refresh_planets(G.s);
  update_telemetry();
}

void debug_scale_planet_gm(double factor) { gm_scale = factor; }

} // namespace sim

using namespace sim;

extern "C" {

SIM_EXPORT(sim_init)
void sim_init(double t0_days, double dry_mass, double fuel_mass, double thrust_max,
              double v_exhaust) {
  gm_scale = 1.0;
  for (int i = 0; i < N_PLANETS; ++i) {
    const Elements& el = ELEMENTS[i];
    Planet& p = P[i];
    p.a = el.a_au * AU;
    p.e = el.e;
    p.b = p.a * sqrt_(1.0 - el.e * el.e);
    p.gm = el.gm;
    p.radius = el.radius;
    // 3. Keplersches Gesetz für die Relativbewegung: n^2 a^3 = G (M + m)
    p.n = sqrt_((GM_SUN + el.gm) / (p.a * p.a * p.a));
    double M0 = (el.L_deg - el.peri_deg) * DEG + p.n * t0_days * DAY;
    p.M0 = M0 - TWO_PI * floor_(M0 / TWO_PI);
    sincos(el.peri_deg * DEG, p.sw, p.cw);
  }
  G = Game{};
  G.t_epoch_days = t0_days;
  G.dry = dry_mass;
  G.fuel0 = fuel_mass;
  G.s.fuel = fuel_mass;
  G.thrust_max = thrust_max;
  G.ve = v_exhaust;
  G.throttle = 1.0;
  G.mode = MODE_TO_SUN;
  G.man_ux = 1.0;
  G.status = LANDED;
  G.hit_body = -1;
  G.s.h = 1.0;
  refresh_planets(G.s);
  update_telemetry();
}

SIM_EXPORT(sim_set_engine)
void sim_set_engine(int on) {
  G.engine = on ? 1 : 0;
  if (on) G.auto_cutoff = 0;
  update_telemetry();
}

SIM_EXPORT(sim_set_throttle)
void sim_set_throttle(double throttle) {
  G.throttle = throttle < 0 ? 0 : (throttle > 1 ? 1 : throttle);
  update_telemetry();
}

SIM_EXPORT(sim_set_mode)
void sim_set_mode(int mode) {
  if (mode < MODE_MANUAL || mode > MODE_PRO) return;
  G.mode = mode;
  G.auto_cutoff = 0;
  update_telemetry();
}

SIM_EXPORT(sim_set_angle)
void sim_set_angle(double radians) {
  sincos(radians, G.man_uy, G.man_ux);
  update_telemetry();
}

// Rechnet dt Sekunden weiter (höchstens max_steps Integrationsschritte) und
// liefert die tatsächlich simulierte Zeit.
SIM_EXPORT(sim_step)
double sim_step(double dt, int max_steps) {
  G.steps = 0;
  G.log_count = 0;
  if (!(dt > 0)) {
    update_telemetry();
    return 0;
  }
  if (max_steps > BUF_POINTS) max_steps = BUF_POINTS;
  if (max_steps < 1) max_steps = 1;
  const double t0 = G.s.t, t_end = t0 + dt;

  // Am Boden: Reicht der Schub nicht zum Abheben, verbrennt nur Treibstoff.
  while (G.status == LANDED && G.s.t < t_end) {
    double F = thrust_now();
    if (!(F > 0)) {
      G.s.t = t_end;
      break;
    }
    double m = G.dry + G.s.fuel;
    double g = P[EARTH].gm * gm_scale / (P[EARTH].radius * P[EARTH].radius);
    if (F > m * g) {
      liftoff();
      break;
    }
    double mdot = F / G.ve;
    double t_fuel = G.s.fuel / mdot;
    double m_lift = F / g; // unterhalb dieser Masse hebt die Rakete ab
    double t_lift = (m - m_lift) / mdot;
    double h = t_end - G.s.t;
    if (m_lift > G.dry && t_lift <= h) {
      G.s.fuel = max_(0.0, G.s.fuel - mdot * t_lift);
      G.s.t += t_lift;
      liftoff();
      break;
    }
    if (t_fuel <= h) {
      G.s.fuel = 0;
      G.s.t += t_fuel;
    } else {
      G.s.fuel -= mdot * h;
      G.s.t = t_end;
    }
  }

  while (G.status == FLYING && G.s.t < t_end && G.steps < max_steps) {
    Integ& s = G.s;
    double v = hyp(s.y[2], s.y[3]);
    double F = thrust_now();
    if (F > 0 && G.mode == MODE_RETRO && v < 5.0) {
      // Bahngeschwindigkeit aufgebraucht: „retrograd“ hat kein Ziel mehr.
      G.engine = 0;
      G.auto_cutoff = 1;
      F = 0;
    }
    Thrust th{F, F / G.ve, G.mode, G.mode == MODE_MANUAL ? G.man_ux : G.dir_x,
              G.mode == MODE_MANUAL ? G.man_uy : G.dir_y};
    if (F > 0) thrust_dir(th, s.y, G.dir_x, G.dir_y);
    double r0 = hyp(s.y[0], s.y[1]);
    double rv0 = s.y[0] * s.y[2] + s.y[1] * s.y[3];

    int hit = advance(s, th, G.dry, t_end, 1e-9, 0.1);
    ++G.steps;
    log_point(log_buf, G.log_count, s);

    double r1 = hyp(s.y[0], s.y[1]);
    double rv1 = s.y[0] * s.y[2] + s.y[1] * s.y[3];
    G.min_r = min_(G.min_r, r1);
    double d_earth = hyp(s.y[0] - s.pl[EARTH].x, s.y[1] - s.pl[EARTH].y);
    if (!hit && rv0 < 0 && rv1 >= 0 && d_earth > 0.01 * AU) {
      double rp = min_(r0, r1);
      if (F == 0) rp = min_(rp, osc_perihelion(s.y));
      ++G.peri_count;
      G.peri_r = rp;
      G.min_r = min_(G.min_r, rp);
      if (F == 0 && rp < R_SUN) hit = HIT_SUN; // Sonne zwischen zwei Schritten gestreift
    }
    if (hit) {
      G.status = hit;
      G.t_stop = s.t;
      G.engine = 0;
      G.hit_body = hit == HIT_SUN ? -1 : hit - HIT_MERCURY;
      double bx = 0, by = 0, bvx = 0, bvy = 0;
      if (G.hit_body >= 0) {
        const Body& b = s.pl[G.hit_body];
        bx = b.x, by = b.y, bvx = b.vx, bvy = b.vy;
      }
      G.hit_dx = s.y[0] - bx;
      G.hit_dy = s.y[1] - by;
      G.impact_speed = hyp(s.y[2] - bvx, s.y[3] - bvy);
    }
  }

  if (G.status >= HIT_SUN) G.s.t = t_end;
  refresh_planets(G.s);
  if (G.status != FLYING) clear_prediction();
  update_telemetry();
  return G.s.t - t0;
}

// Vorhersage der antriebslosen Bahn ab jetzt: höchstens einen Sonnenumlauf,
// bis zu einem Einschlag oder bis zum Ende des Zeitraums.
SIM_EXPORT(sim_predict)
int sim_predict(double horizon) {
  clear_prediction();
  if (G.status != FLYING) {
    update_telemetry();
    return 0;
  }
  Integ s = G.s;
  const Thrust coast{0, 0, MODE_MANUAL, 1, 0};
  const double t_start = s.t, t_end = s.t + horizon;
  int n = 0;
  log_point(pred_buf, n, s);
  double min_r = hyp(s.y[0], s.y[1]), t_min = 0, angle = 0;
  double min_d[N_PLANETS];
  for (int i = 0; i < N_PLANETS; ++i) min_d[i] = hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y);
  int outcome = 0;

  while (n < BUF_POINTS && s.t < t_end) {
    double x0 = s.y[0], y0 = s.y[1], r0 = hyp(x0, y0);
    double rv0 = x0 * s.y[2] + y0 * s.y[3];
    int hit = advance(s, coast, G.dry, t_end, 1e-7, 0.05);
    log_point(pred_buf, n, s);
    double r1 = hyp(s.y[0], s.y[1]);
    double rv1 = s.y[0] * s.y[2] + s.y[1] * s.y[3];
    if (r1 < min_r) min_r = r1, t_min = s.t - t_start;
    for (int i = 0; i < N_PLANETS; ++i)
      min_d[i] = min_(min_d[i], hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y));
    if (!hit && rv0 < 0 && rv1 >= 0 &&
        hyp(s.y[0] - s.pl[EARTH].x, s.y[1] - s.pl[EARTH].y) > 0.01 * AU) {
      double rp = osc_perihelion(s.y);
      if (rp < min_r) min_r = rp, t_min = s.t - t_start;
      if (rp < R_SUN) hit = HIT_SUN;
    }
    if (hit) {
      outcome = hit;
      break;
    }
    double sn = (x0 * s.y[1] - y0 * s.y[0]) / (r0 * r1); // Sinus des überstrichenen Winkels
    angle += abs_(sn) * (1.0 + sn * sn / 6.0);
    if (angle > TWO_PI * 1.02 || r1 > 6.0 * AU) break;
  }

  G.pred_count = n;
  G.pred_outcome = outcome;
  G.pred_min_r = min_r;
  G.pred_t_min = t_min;
  G.pred_t_end = s.t - t_start;
  for (int i = 0; i < N_PLANETS; ++i) G.pred_min_d[i] = min_d[i];
  update_telemetry();
  return n;
}

// Bahnellipse eines Planeten als geschlossener Linienzug.
SIM_EXPORT(sim_orbit)
int sim_orbit(int planet, int n) {
  if (planet < 0 || planet >= N_PLANETS) return 0;
  if (n > ORBIT_POINTS) n = ORBIT_POINTS;
  if (n < 2) return 0;
  const Planet& p = P[planet];
  for (int j = 0; j < n; ++j) {
    double sE, cE;
    sincos(TWO_PI * j / (n - 1), sE, cE);
    double xo = p.a * (cE - p.e), yo = p.b * sE;
    orbit_buf[2 * j] = p.cw * xo - p.sw * yo;
    orbit_buf[2 * j + 1] = p.sw * xo + p.cw * yo;
  }
  return n;
}

SIM_EXPORT(sim_telemetry)
const Telemetry* sim_telemetry() { return &T; }

SIM_EXPORT(sim_telemetry_count)
int sim_telemetry_count() { return static_cast<int>(sizeof(Telemetry) / sizeof(double)); }

SIM_EXPORT(sim_predict_buffer)
const double* sim_predict_buffer() { return pred_buf; }

SIM_EXPORT(sim_log_buffer)
const double* sim_log_buffer() { return log_buf; }

SIM_EXPORT(sim_orbit_buffer)
const double* sim_orbit_buffer() { return orbit_buf; }

SIM_EXPORT(sim_buffer_capacity)
int sim_buffer_capacity() { return BUF_POINTS; }

} // extern "C"
