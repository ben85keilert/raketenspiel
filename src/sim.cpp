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
constexpr double HOUR = 3600.0;

inline double sqrt_(double x) { return __builtin_sqrt(x); }
inline double abs_(double x) { return __builtin_fabs(x); }
inline double floor_(double x) { return __builtin_floor(x); }
inline double min_(double a, double b) { return a < b ? a : b; }
inline double max_(double a, double b) { return a > b ? a : b; }
inline double hyp(double a, double b) { return sqrt_(a * a + b * b); }

// --- Körper ------------------------------------------------------------------
// Kepler-Elemente zur Epoche J2000, mittlere Ekliptik J2000 (JPL, „Approximate
// Positions of the Planets“, Tabelle 1). Neigung und Knoten bleiben weg (2D).
// GM aus JPL DE440, mittlere Radien aus JPL „Planetary Physical Parameters“.
// Drehdauer (siderisch, Stunden; negativ = rückläufig), Mond-GM, Mondradius und
// Mondbahn aus den NASA Planetary Fact Sheets.
struct Elements {
  double a_au, e, L_deg, peri_deg, gm, radius, rot_hours;
};
constexpr Elements ELEMENTS[N_BODIES] = {
    {0.38709927, 0.20563593, 252.25032350, 77.45779628, 2.2031868551e13, 2439.4e3, 1407.6},   // Merkur
    {0.72333566, 0.00677672, 181.97909950, 131.60246718, 3.24858592e14, 6051.8e3, -5832.5},   // Venus
    {1.00000261, 0.01671123, 100.46457166, 102.93768193, 3.98600435507e14, 6371.0084e3, 23.9}, // Erde (Erde-Mond-Schwerpunkt)
    {1.52371034, 0.09339410, -4.55343205, -23.94362959, 4.2828375816e13, 3389.50e3, 24.6},    // Mars
    {0.3844e9 / AU, 0.0, 0.0, 0.0, 4.90e12, 1737.4e3, 655.7},                                 // Mond (nur Spielmaßstab)
};

// Spielmaßstab
constexpr double KIDS_SCALE = 300.0;         // Vergrößerung von Planeten und Mond (Radius und Masse)
constexpr double KIDS_SUN_RADIUS = 0.05 * AU;
constexpr double KIDS_MOON_ORBIT = 3.2;      // Mondbahnradius in Erdradien
// Drehdauer in Tagen. Bei echter Drehdauer wäre die vergrößerte Oberfläche
// schneller als die Fluchtgeschwindigkeit; darum dreht sich die Erde hier in
// 70 Tagen (Äquator: 2 km/s), Mars wie in echt etwa gleich schnell, Merkur und
// Venus viel langsamer, Venus rückwärts. Der Mond zeigt der Erde immer dieselbe Seite.
constexpr double KIDS_ROT_DAYS[N_BODIES] = {420.0, -700.0, 70.0, 72.0, 0.0};

constexpr double R_OUT = 3.0 * AU; // Rand der Spielwelt

struct BodyDef {
  double a, b, e; // große und kleine Halbachse, Exzentrizität
  double n;       // mittlere Bewegung, rad/s (3. Keplersches Gesetz)
  double M0;      // mittlere Anomalie bei t = 0
  double cw, sw;  // cos/sin der Perihellänge
  int parent;     // -1: läuft um die Sonne, sonst Index des Zentralkörpers
  double gm, radius;
  double soi;     // Einflussbereich a (m/M)^(2/5)
  double v_esc;   // Fluchtgeschwindigkeit an der Oberfläche
  double rot0, rot_rate;
};

BodyDef B[N_BODIES];
int NB = 4;
int world_id = WORLD_REAL;
double scale_k = 1.0;
double sun_radius = R_SUN;
double gm_scale = 1.0;

constexpr int BUF_POINTS = 4096;
constexpr int ORBIT_POINTS = 1024;
double pred_buf[BUF_POINTS * 4];
double log_buf[BUF_POINTS * 5];
double orbit_buf[ORBIT_POINTS * 2];

// --- Zustand -----------------------------------------------------------------
struct Integ {
  double t;
  double y[4]; // x, y, vx, vy
  double fuel;
  double h;    // Schrittweitenvorschlag der Fehlersteuerung
  Body pl[N_BODIES]; // Körper zur Zeit t
};

struct Thrust {
  double F;      // N (Landehilfe: Obergrenze)
  double mdot;   // kg/s
  int mode;
  int ref;       // Bezugskörper für Flugrichtung und Landehilfe (-1: Sonne)
  double ux, uy; // feste Richtung (manuell) bzw. Ersatzrichtung
};

struct Rules {
  int infinite_fuel;
  double land_factor; // 0: jede Berührung ist ein Aufschlag
  double tilt_cos;
  int refuel;
};

struct Game {
  Integ s;
  int status;
  double t_epoch_days;
  double dry, fuel0, thrust_max, ve;
  Rules rules;
  double throttle;
  int engine, engine_lock;
  int mode;
  double man_ux, man_uy; // Richtung im manuellen Modus
  double dir_x, dir_y;   // zuletzt geflogene Schubrichtung
  int launched;
  double t_launch, t_stop;
  double h0;
  double min_r;
  int peri_count;
  double peri_r;
  double impact_speed;
  int auto_cutoff;
  double dv_spent;
  // Stehen und Landen
  int land_body;
  double land_c, land_s; // Standort im körperfesten System (Einheitsvektor)
  int landings;
  double last_land_speed;
  int last_body;
  double last_c, last_s;
  // Aufschlag / Ende
  int hit_body;          // -1 Sonne, sonst Körperindex
  double hit_dx, hit_dy; // Lage relativ zum getroffenen Körper
  // Bahnverfolgung
  int ref;               // Bezugskörper nach dem letzten Schritt
  double orbit_angle;
  int swing_in_body;
  double swing_in_v, swing_in_dv;
  int swing_count, swing_body;
  double swing_gain;
  int steps, log_count;
  // Vorhersage
  int pred_count, pred_outcome;
  double pred_min_r, pred_t_min, pred_t_end, pred_impact;
  double pred_min_d[N_BODIES];
};

Game G;
Telemetry T;

void orbit_state(const BodyDef& p, double t, Body& out);

void refresh_bodies(Integ& s) {
  for (int i = 0; i < NB; ++i) body_state(i, s.t, s.pl[i]);
}

double body_rot(int i, double t) { return B[i].rot0 + B[i].rot_rate * t; }

// Innerster Einflussbereich, in dem der Punkt liegt (Mond vor Erde).
int dominant(const Integ& s) {
  for (int i = NB - 1; i >= 0; --i)
    if (hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y) < B[i].soi) return i;
  return -1;
}

// Nächster Körper, gemessen an seinem Einflussbereich: 0 an der Oberfläche, 1 am Rand.
// Liegt der Punkt in einem Einflussbereich, zählt der innerste (Mond vor Erde).
int nearest(const Integ& s, double x, double y, double& ratio) {
  int best = 0;
  ratio = 1e300;
  for (int i = NB - 1; i >= 0; --i) {
    double d = hyp(x - s.pl[i].x, y - s.pl[i].y);
    double q = (d - B[i].radius) / (B[i].soi - B[i].radius);
    if (d < B[i].soi) {
      ratio = q;
      return i;
    }
    if (q < ratio) ratio = q, best = i;
  }
  return best;
}

// --- Kräfte ------------------------------------------------------------------
void gravity(double t, double x, double y, double& ax, double& ay) {
  double r2 = x * x + y * y;
  double k = -GM_SUN / (r2 * sqrt_(r2));
  ax = k * x;
  ay = k * y;
  for (int i = 0; i < NB; ++i) {
    Body b;
    body_state(i, t, b);
    double dx = x - b.x, dy = y - b.y;
    double d2 = dx * dx + dy * dy;
    double kp = -B[i].gm * gm_scale / (d2 * sqrt_(d2));
    ax += kp * dx;
    ay += kp * dy;
  }
}

void thrust_dir(double t, const double* y, const Thrust& th, double& ux, double& uy) {
  if (th.mode == MODE_TO_SUN) {
    double r = hyp(y[0], y[1]);
    if (r > 0) {
      ux = -y[0] / r;
      uy = -y[1] / r;
      return;
    }
  } else if (th.mode == MODE_RETRO || th.mode == MODE_PRO) {
    double vx = y[2], vy = y[3];
    if (th.ref >= 0) {
      Body b;
      body_state(th.ref, t, b);
      vx -= b.vx;
      vy -= b.vy;
    }
    double v = hyp(vx, vy);
    if (v > 1e-3) {
      double sgn = th.mode == MODE_PRO ? 1.0 : -1.0;
      ux = sgn * vx / v;
      uy = sgn * vy / v;
      return;
    }
  }
  ux = th.ux;
  uy = th.uy;
}

// Landehilfe. Zuerst die Seitwärtsbewegung gegenüber dem Boden abbauen und dabei
// die Höhe halten, dann mit gleichmäßiger Verzögerung sinken, sodass die Rakete
// mit einem Viertel des erlaubten Tempos aufsetzt. Senkrecht hat Vorrang, wenn
// der Schub nicht für beides reicht. Nie nach unten schieben.
void land_command(double t, const double* y, double m, const Thrust& th, double& ax, double& ay) {
  ax = ay = 0;
  if (th.ref < 0) return;
  const BodyDef& p = B[th.ref];
  Body b;
  body_state(th.ref, t, b);
  double px = y[0] - b.x, py = y[1] - b.y;
  double d = hyp(px, py);
  double upx = px / d, upy = py / d;
  double h = max_(d - p.radius, 1e-9 * p.radius);
  double g = p.gm * gm_scale / (d * d);
  double g_surf = p.gm * gm_scale / (p.radius * p.radius);
  double amax = th.F / m;
  double tau = 0.06 * sqrt_(p.radius / g_surf);
  double a_brake = 0.3 * max_(amax - g_surf, 0.1 * g_surf);
  double v_touch = 0.25 * max_(G.rules.land_factor, 0.05) * p.v_esc;
  // Geschwindigkeit relativ zum Boden unter der Rakete: senkrecht (sinken > 0) und seitwärts
  double vrx = y[2] - (b.vx - p.rot_rate * p.radius * upy);
  double vry = y[3] - (b.vy + p.rot_rate * p.radius * upx);
  double w = -(vrx * upx + vry * upy);
  double hx = vrx + w * upx, hy = vry + w * upy;
  double vh = hyp(hx, hy);
  // Sinktempo, das zur Höhe passt; solange es seitwärts noch schnell geht: Höhe halten
  double hold = 1.0 - (vh - 0.5 * v_touch) / (0.2 * p.v_esc);
  hold = hold < 0 ? 0 : (hold > 1 ? 1 : hold);
  double v_down = hold * sqrt_(v_touch * v_touch + 2.0 * a_brake * h);
  // Bahngeschwindigkeit trägt mit (Fliehkraft), der Rest der Schwerkraft wird ausgeglichen
  double up = g - vh * vh / d + (w - v_down) / tau;
  if (w > v_touch) up += (w * w - v_touch * v_touch) / (2.0 * h); // Bremsweg bis zum Boden
  up = up < 0 ? 0 : (up > amax ? amax : up);
  double side = min_(vh / tau, sqrt_(max_(amax * amax - up * up, 0.0)));
  ax = up * upx;
  ay = up * upy;
  if (vh > 1e-9) {
    ax -= side * hx / vh;
    ay -= side * hy / vh;
  }
}

void thrust_accel(double t, const double* y, double m, const Thrust& th, double& ax, double& ay) {
  ax = ay = 0;
  if (!(th.F > 0)) return;
  if (th.mode == MODE_LAND) {
    land_command(t, y, m, th, ax, ay);
    return;
  }
  double ux, uy;
  thrust_dir(t, y, th, ux, uy);
  ax = th.F / m * ux;
  ay = th.F / m * uy;
}

void deriv(double t, const double* y, double m, const Thrust& th, double* dy) {
  double ax, ay, tx, ty;
  gravity(t, y[0], y[1], ax, ay);
  thrust_accel(t, y, m, th, tx, ty);
  dy[0] = y[2];
  dy[1] = y[3];
  dy[2] = ax + tx;
  dy[3] = ay + ty;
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

int hit_test(const Integ& s) {
  if (hyp(s.y[0], s.y[1]) < sun_radius) return HIT_SUN;
  for (int i = 0; i < NB; ++i)
    if (hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y) < B[i].radius) return HIT_MERCURY + i;
  return 0;
}

// Ein angenommener Schritt, höchstens bis t_end. Rückgabe: 0 oder der Status
// eines Einschlags. `prox` begrenzt den Weg je Schritt auf diesen Bruchteil des
// Abstands zum nächsten Körper – so kann kein Körper übersprungen werden.
int advance(Integ& s, Thrust th, double dry, double t_end, double rtol, double prox) {
  const double y[4] = {s.y[0], s.y[1], s.y[2], s.y[3]};
  const double t_old = s.t, fuel_old = s.fuel;
  const double r = hyp(y[0], y[1]), v = hyp(y[2], y[3]);
  double dmin = r;
  double hlim = prox * r / max_(v, 1e-6);
  for (int i = 0; i < NB; ++i) {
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
    if (th.mdot > 0) {
      double t_fuel = s.fuel / th.mdot;
      if (t_fuel <= h) {
        h = t_fuel;
        burnout = true;
        to_end = false;
      }
    }
    if (th.mode == MODE_RETRO) {
      // Die Geschwindigkeit soll je Schritt höchstens halbiert werden, sonst
      // würde die Schubrichtung mitten im Schritt umklappen.
      double vr = v;
      if (th.ref >= 0) vr = hyp(y[2] - s.pl[th.ref].vx, y[3] - s.pl[th.ref].vy);
      double h_retro = 0.5 * vr / (th.F / m0);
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
    err = dp_step(t_old, y, m0, th, h, sc_r, sc_v, yn);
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

  s.t = to_end ? t_end : t_old + h;
  for (int j = 0; j < 4; ++j) s.y[j] = yn[j];
  if (burnout) {
    s.fuel = 0;
  } else if (th.mdot > 0) {
    s.fuel = max_(0.0, s.fuel - th.mdot * h);
  }
  refresh_bodies(s);

  int hit = hit_test(s);
  if (hit) {
    // Der Schritt endet im Inneren des Körpers: per Bisektion auf die
    // Oberfläche zurückgehen, damit Ort und Aufschlaggeschwindigkeit stimmen.
    double lo = 0, hi = h;
    for (int it = 0; it < 30; ++it) {
      double mid = 0.5 * (lo + hi);
      s.t = t_old + mid;
      dp_step(t_old, y, m0, th, mid, sc_r, sc_v, s.y);
      refresh_bodies(s);
      if (hit_test(s)) hi = mid; else lo = mid;
    }
    s.t = t_old + hi;
    dp_step(t_old, y, m0, th, hi, sc_r, sc_v, s.y);
    refresh_bodies(s);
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

// Geschwindigkeit des Bodens unter dem Punkt (x, y) auf Körper i.
void surface_velocity(const Integ& s, int i, double x, double y, double& vx, double& vy) {
  const Body& b = s.pl[i];
  double px = x - b.x, py = y - b.y;
  double d = hyp(px, py);
  vx = b.vx - B[i].rot_rate * B[i].radius * py / d;
  vy = b.vy + B[i].rot_rate * B[i].radius * px / d;
}

// Stand der Rakete am Boden: Ort, Geschwindigkeit, Richtung der Nase.
void landed_state(const Integ& s, double extra, double* y, double& ux, double& uy) {
  const int i = G.land_body;
  const Body& b = s.pl[i];
  const double R = B[i].radius + extra;
  if (world_id == WORLD_KIDS) {
    // fester Standort auf dem sich drehenden Körper
    double sr, cr;
    sincos(body_rot(i, s.t), sr, cr);
    ux = G.land_c * cr - G.land_s * sr;
    uy = G.land_c * sr + G.land_s * cr;
    y[0] = b.x + R * ux;
    y[1] = b.y + R * uy;
    y[2] = b.vx - B[i].rot_rate * B[i].radius * uy;
    y[3] = b.vy + B[i].rot_rate * B[i].radius * ux;
    return;
  }
  // Profi: Die Rakete steht dort auf der Erde, wohin die Schubrichtung zeigt.
  if (G.mode == MODE_TO_SUN) {
    double r = hyp(b.x, b.y);
    ux = -b.x / r;
    uy = -b.y / r;
  } else if (G.mode == MODE_RETRO || G.mode == MODE_PRO) {
    double v = hyp(b.vx, b.vy);
    double sgn = G.mode == MODE_PRO ? 1.0 : -1.0;
    ux = sgn * b.vx / v;
    uy = sgn * b.vy / v;
  } else {
    ux = G.man_ux;
    uy = G.man_uy;
  }
  y[0] = b.x + R * ux;
  y[1] = b.y + R * uy;
  y[2] = b.vx;
  y[3] = b.vy;
}

// Schub für den nächsten Schritt aus Bedienung und Regeln.
Thrust make_thrust(const Integ& s, int ref) {
  Thrust th{0, 0, G.mode, -1, G.mode == MODE_MANUAL ? G.man_ux : G.dir_x,
            G.mode == MODE_MANUAL ? G.man_uy : G.dir_y};
  const bool kids = world_id == WORLD_KIDS;
  const double m = G.dry + s.fuel;
  if (G.mode == MODE_LAND) {
    double ratio;
    int near = nearest(s, s.y[0], s.y[1], ratio);
    th.ref = ref >= 0 ? ref : (ratio < 3.0 ? near : -1);
    th.F = (s.fuel > 0 && th.ref >= 0) ? G.thrust_max : 0.0;
    if (th.F > 0 && !G.rules.infinite_fuel) {
      double ax, ay;
      land_command(s.t, s.y, m, th, ax, ay);
      th.mdot = hyp(ax, ay) * m / G.ve; // Näherung: Verbrauch wie zu Schrittbeginn
    }
    return th;
  }
  th.F = (G.engine && s.fuel > 0) ? G.throttle * G.thrust_max : 0.0;
  if (G.mode == MODE_RETRO || G.mode == MODE_PRO) th.ref = kids ? ref : -1;
  if (th.F > 0 && G.mode == MODE_RETRO) {
    double vx = s.y[2], vy = s.y[3];
    if (th.ref >= 0) vx -= s.pl[th.ref].vx, vy -= s.pl[th.ref].vy;
    if (hyp(vx, vy) < 5.0) {
      // Geschwindigkeit aufgebraucht: „gegen die Flugrichtung“ hat kein Ziel mehr.
      if (!kids) G.engine = 0;
      G.auto_cutoff = 1;
      th.F = 0;
    }
  }
  if (th.F > 0 && !G.rules.infinite_fuel) th.mdot = th.F / G.ve;
  return th;
}

// Richtung der Nase, auch ohne Schub.
void nose_dir(const Integ& s, int ref, double& ux, double& uy) {
  Thrust th = make_thrust(s, ref);
  if (G.mode == MODE_LAND) {
    double ax = 0, ay = 0;
    if (th.F > 0) land_command(s.t, s.y, G.dry + s.fuel, th, ax, ay);
    double a = hyp(ax, ay);
    if (a > 1e-12) {
      ux = ax / a, uy = ay / a;
    } else if (th.ref >= 0) {
      double px = s.y[0] - s.pl[th.ref].x, py = s.y[1] - s.pl[th.ref].y, d = hyp(px, py);
      ux = px / d, uy = py / d;
    } else {
      ux = G.dir_x, uy = G.dir_y;
    }
    return;
  }
  thrust_dir(s.t, s.y, th, ux, uy);
}

void liftoff() {
  refresh_bodies(G.s);
  double ux, uy;
  const double extra = world_id == WORLD_KIDS ? 1e-7 * B[G.land_body].radius : 1.0;
  landed_state(G.s, extra, G.s.y, ux, uy);
  G.s.h = 1.0;
  G.dir_x = G.man_ux = ux;
  G.dir_y = G.man_uy = uy;
  G.status = FLYING;
  if (!G.launched) {
    G.launched = 1;
    G.t_launch = G.s.t;
  }
  G.h0 = G.s.y[0] * G.s.y[3] - G.s.y[1] * G.s.y[2];
  G.min_r = hyp(G.s.y[0], G.s.y[1]);
  G.peri_count = 0;
  G.ref = dominant(G.s);
  G.orbit_angle = 0;
  G.swing_in_body = -2;
  G.land_body = -1;
}

void touch_down(int i, double speed) {
  Integ& s = G.s;
  double px = s.y[0] - s.pl[i].x, py = s.y[1] - s.pl[i].y, d = hyp(px, py);
  double sr, cr;
  sincos(body_rot(i, s.t), sr, cr);
  // Standort ins körperfeste System drehen
  G.land_c = (px * cr + py * sr) / d;
  G.land_s = (-px * sr + py * cr) / d;
  G.land_body = G.last_body = i;
  G.last_c = G.land_c;
  G.last_s = G.land_s;
  G.status = LANDED;
  ++G.landings;
  G.last_land_speed = speed;
  G.engine = 0;
  G.engine_lock = 1; // erst die Schubtaste loslassen
  if (G.mode != MODE_MANUAL) G.mode = MODE_MANUAL;
  if (G.rules.refuel) s.fuel = G.fuel0;
  G.orbit_angle = 0;
}

void log_point(double* buf, int stride, int& n, const Integ& s, int frame) {
  if (n >= BUF_POINTS) return;
  double* p = buf + stride * n++;
  p[0] = s.y[0];
  p[1] = s.y[1];
  // Die geflogene Bahn (stride 5) merkt sich im freien Raum den Ort relativ zur Erde.
  const int rel = (frame < 0 && stride > 4) ? static_cast<int>(EARTH) : frame;
  p[2] = s.y[0] - (rel >= 0 ? s.pl[rel].x : 0.0);
  p[3] = s.y[1] - (rel >= 0 ? s.pl[rel].y : 0.0);
  if (stride > 4) p[4] = frame;
}

void update_telemetry() {
  const Integ& s = G.s;
  T.t = s.t;
  T.date_days = G.t_epoch_days + s.t / DAY;
  T.status = G.status;
  double m = G.dry + s.fuel;
  double x, y, vx, vy, ux, uy;
  double agx = 0, agy = 0, atx = 0, aty = 0;
  int ref = -1;

  if (G.status == LANDED) {
    double st[4];
    landed_state(s, 0.0, st, ux, uy);
    x = st[0], y = st[1], vx = st[2], vy = st[3];
    // Die Rakete wird vom Körper mitgetragen: Sie erfährt dessen Bahnbeschleunigung.
    const Body& b = s.pl[G.land_body];
    double rb = hyp(b.x, b.y), k = -GM_SUN / (rb * rb * rb);
    agx = k * b.x;
    agy = k * b.y;
    ref = G.land_body;
    G.h0 = x * vy - y * vx;
    T.thrust = (G.engine && s.fuel > 0) ? G.throttle * G.thrust_max : 0.0;
  } else if (G.status == FLYING) {
    x = s.y[0], y = s.y[1], vx = s.y[2], vy = s.y[3];
    ref = dominant(s);
    Thrust th = make_thrust(s, ref);
    nose_dir(s, ref, ux, uy);
    gravity(s.t, x, y, agx, agy);
    thrust_accel(s.t, s.y, m, th, atx, aty);
    T.thrust = hyp(atx, aty) * m;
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
    ref = G.hit_body;
    T.thrust = 0;
  }
  T.mission_time = !G.launched ? 0.0 : (G.status > FLYING ? G.t_stop : s.t) - G.t_launch;

  T.x = x, T.y = y, T.vx = vx, T.vy = vy;
  T.agx = agx, T.agy = agy, T.atx = atx, T.aty = aty;
  T.ax = agx + atx, T.ay = agy + aty;
  double r = hyp(x, y), v = hyp(vx, vy);
  T.r_sun = r;
  T.v_rad = r > 0 ? (x * vx + y * vy) / r : 0;
  T.v_tan = r > 0 ? (x * vy - y * vx) / r : 0;
  T.h_spec = x * vy - y * vx;
  T.h_spec0 = G.h0;
  const Body& e = s.pl[EARTH];
  T.d_earth = hyp(x - e.x, y - e.y);
  T.v_rel_earth = hyp(vx - e.vx, vy - e.vy);
  T.mass = m, T.fuel = s.fuel, T.fuel0 = G.fuel0, T.dry_mass = G.dry;
  T.thrust_max = G.thrust_max, T.throttle = G.throttle;
  T.engine = G.engine, T.mode = G.mode;
  T.dir_x = ux, T.dir_y = uy;
  T.v_exhaust = G.ve;
  T.dv_remaining = G.ve * ln(m / G.dry);
  T.dv_used = G.dv_spent;
  T.min_r_sun = G.status == LANDED ? r : G.min_r;
  T.peri_count = G.peri_count, T.peri_r = G.peri_r;
  T.impact_speed = G.impact_speed;
  T.auto_cutoff = G.auto_cutoff;

  double tc = r / max_(v, 1e-6);
  double pull = GM_SUN / (r * r);
  int pull_body = -1;
  for (int i = 0; i < N_BODIES; ++i) {
    if (i >= NB) {
      T.body[i] = Body{0, 0, 0, 0};
      T.rot[i] = T.radius[i] = T.soi[i] = T.v_esc[i] = T.pred_min_d[i] = 0;
      continue;
    }
    double d = hyp(x - s.pl[i].x, y - s.pl[i].y);
    double w = hyp(vx - s.pl[i].vx, vy - s.pl[i].vy);
    tc = min_(tc, d / max_(w, 1e-6));
    double a = B[i].gm * gm_scale / (d * d);
    if (a > pull) pull = a, pull_body = i;
    T.body[i] = s.pl[i];
    T.rot[i] = body_rot(i, s.t);
    T.radius[i] = B[i].radius;
    T.soi[i] = B[i].soi;
    T.v_esc[i] = B[i].v_esc;
    T.pred_min_d[i] = G.pred_min_d[i];
  }
  T.t_char = tc;
  T.pull_body = pull_body;

  // Lage zum nächsten Körper
  double ratio;
  int nb = nearest(s, x, y, ratio);
  T.world = world_id, T.n_bodies = NB, T.scale_k = scale_k;
  T.ref_body = ref;
  T.near_body = nb;
  T.soi_ratio = ratio;
  {
    const Body& b = s.pl[nb];
    double px = x - b.x, py = y - b.y, d = hyp(px, py);
    double upx = px / d, upy = py / d;
    double svx, svy;
    surface_velocity(s, nb, x, y, svx, svy);
    T.alt = d - B[nb].radius;
    T.v_surf = hyp(vx - svx, vy - svy);
    T.v_vert = (vx - svx) * upx + (vy - svy) * upy;
    T.land_limit = G.rules.land_factor * B[nb].v_esc;
    T.tilt_cos = ux * upx + uy * upy;
  }
  T.v_ref = ref >= 0 ? hyp(vx - s.pl[ref].vx, vy - s.pl[ref].vy) : v;
  T.land_body = G.status == LANDED ? G.land_body : -1;
  T.landings = G.landings;
  T.last_land_speed = G.last_land_speed;
  T.energy = 0.5 * v * v - GM_SUN / r;
  T.v_escape = sqrt_(2.0 * GM_SUN / r);
  T.orbit_angle = G.orbit_angle;
  T.swing_count = G.swing_count, T.swing_gain = G.swing_gain, T.swing_body = G.swing_body;
  T.r_out = R_OUT;
  T.infinite_fuel = G.rules.infinite_fuel;

  T.steps = G.steps, T.log_count = G.log_count;
  T.pred_count = G.pred_count, T.pred_outcome = G.pred_outcome;
  T.pred_min_r_sun = G.pred_min_r, T.pred_t_min = G.pred_t_min, T.pred_t_end = G.pred_t_end;
  T.pred_impact_speed = G.pred_impact;
  T.au = AU, T.r_sun_body = sun_radius;
}

void clear_prediction() {
  G.pred_count = 0;
  G.pred_outcome = 0;
  G.pred_min_r = 0;
  G.pred_t_min = 0;
  G.pred_t_end = 0;
  G.pred_impact = 0;
  for (int i = 0; i < N_BODIES; ++i) G.pred_min_d[i] = 0;
}

void stop_at(int status, int body) {
  Integ& s = G.s;
  G.status = status;
  G.t_stop = s.t;
  G.engine = 0;
  G.hit_body = body;
  double bx = 0, by = 0;
  if (body >= 0) bx = s.pl[body].x, by = s.pl[body].y;
  G.hit_dx = s.y[0] - bx;
  G.hit_dy = s.y[1] - by;
}

void orbit_state(const BodyDef& p, double t, Body& out) {
  // Ort aus der Kepler-Gleichung E - e sin E = M (Newton-Verfahren)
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

double exp(double x) {
  if (x > 700) return 1.0e300;
  if (x < -700) return 0.0;
  double k = floor_(x / LN2 + 0.5);
  double r = x - k * LN2; // |r| <= 0,35
  double sum = 1.0, term = 1.0;
  for (int i = 1; i <= 18; ++i) term *= r / i, sum += term;
  int n = static_cast<int>(k);
  double f = n < 0 ? 0.5 : 2.0;
  for (int i = n < 0 ? -n : n; i > 0; --i) sum *= f;
  return sum;
}

void body_state(int i, double t, Body& out) {
  orbit_state(B[i], t, out);
  if (B[i].parent >= 0) {
    Body par;
    orbit_state(B[B[i].parent], t, par);
    out.x += par.x, out.y += par.y, out.vx += par.vx, out.vy += par.vy;
  }
}

double body_period(int i) { return TWO_PI / B[i].n; }
double body_semi_major_axis(int i) { return B[i].a; }
double body_eccentricity(int i) { return B[i].e; }
double body_gm(int i) { return B[i].gm; }
double body_rot_rate(int i) { return B[i].rot_rate; }

void debug_set_rocket(double x, double y, double vx, double vy) {
  G.s.y[0] = x, G.s.y[1] = y, G.s.y[2] = vx, G.s.y[3] = vy;
  G.s.h = 1.0;
  G.status = FLYING;
  G.launched = 1;
  G.t_launch = G.s.t;
  G.h0 = x * vy - y * vx;
  G.min_r = hyp(x, y);
  G.land_body = -1;
  G.man_ux = G.dir_x = 1, G.man_uy = G.dir_y = 0;
  refresh_bodies(G.s);
  G.ref = dominant(G.s);
  G.orbit_angle = 0;
  G.swing_in_body = -2;
  update_telemetry();
}

void debug_scale_planet_gm(double factor) { gm_scale = factor; }

} // namespace sim

using namespace sim;

extern "C" {

SIM_EXPORT(sim_init)
void sim_init(int world, double t0_days, double dry_mass, double fuel_mass, double thrust_max,
              double v_exhaust) {
  const bool kids = world == WORLD_KIDS;
  world_id = kids ? WORLD_KIDS : WORLD_REAL;
  NB = kids ? 5 : 4;
  scale_k = kids ? KIDS_SCALE : 1.0;
  sun_radius = kids ? KIDS_SUN_RADIUS : R_SUN;
  gm_scale = 1.0;
  for (int i = 0; i < N_BODIES; ++i) {
    const Elements& el = ELEMENTS[i];
    BodyDef& p = B[i];
    p.parent = i == MOON ? EARTH : -1;
    p.radius = el.radius * scale_k;
    p.gm = el.gm * scale_k;
    p.e = el.e;
    p.a = el.a_au * AU;
    if (i == MOON) p.a = KIDS_MOON_ORBIT * B[EARTH].radius;
    p.b = p.a * sqrt_(1.0 - el.e * el.e);
    // 3. Keplersches Gesetz für die Relativbewegung: n^2 a^3 = G (M + m).
    // Die Planeten laufen in beiden Welten gleich um die Sonne (mit ihrer echten Masse).
    const double gm_center = i == MOON ? B[EARTH].gm : GM_SUN;
    p.n = sqrt_((gm_center + (i == MOON ? p.gm : el.gm)) / (p.a * p.a * p.a));
    double M0 = (el.L_deg - el.peri_deg) * DEG + p.n * t0_days * DAY;
    p.M0 = M0 - TWO_PI * floor_(M0 / TWO_PI);
    sincos(el.peri_deg * DEG, p.sw, p.cw);
    p.soi = p.a * sim::exp(0.4 * ln(p.gm / gm_center));
    p.v_esc = sqrt_(2.0 * p.gm / p.radius);
    p.rot0 = 0;
    if (!kids) {
      p.rot_rate = TWO_PI / (el.rot_hours * HOUR);
    } else if (i == MOON) {
      p.rot_rate = p.n; // gebundene Rotation
      p.rot0 = p.M0;
    } else {
      p.rot_rate = TWO_PI / (KIDS_ROT_DAYS[i] * DAY);
    }
  }
  G = Game{};
  G.t_epoch_days = t0_days;
  G.dry = dry_mass;
  G.fuel0 = fuel_mass;
  G.s.fuel = fuel_mass;
  G.thrust_max = thrust_max;
  G.ve = v_exhaust;
  G.throttle = 1.0;
  G.mode = kids ? MODE_MANUAL : MODE_TO_SUN;
  G.man_ux = 1.0;
  G.status = LANDED;
  G.hit_body = -1;
  G.ref = EARTH;
  G.swing_in_body = -2;
  G.swing_body = -1;
  G.s.h = 1.0;
  refresh_bodies(G.s);
  // Startplatz: die Stelle der Erde, die gerade zur Sonne zeigt (dort ist Mittag).
  const Body& e = G.s.pl[EARTH];
  double re = hyp(e.x, e.y);
  G.land_body = G.last_body = EARTH;
  G.land_c = G.last_c = -e.x / re;
  G.land_s = G.last_s = -e.y / re;
  update_telemetry();
}

SIM_EXPORT(sim_set_rules)
void sim_set_rules(int infinite_fuel, double land_factor, double tilt_cos, int refuel) {
  G.rules.infinite_fuel = infinite_fuel ? 1 : 0;
  G.rules.land_factor = land_factor > 0 ? land_factor : 0.0;
  G.rules.tilt_cos = tilt_cos;
  G.rules.refuel = refuel ? 1 : 0;
  update_telemetry();
}

SIM_EXPORT(sim_set_engine)
void sim_set_engine(int on) {
  if (!on) G.engine_lock = 0;
  if (on && G.engine_lock) return;
  if (on && !G.engine) G.auto_cutoff = 0;
  G.engine = on ? 1 : 0;
  update_telemetry();
}

SIM_EXPORT(sim_set_throttle)
void sim_set_throttle(double throttle) {
  G.throttle = throttle < 0 ? 0 : (throttle > 1 ? 1 : throttle);
  update_telemetry();
}

SIM_EXPORT(sim_set_mode)
void sim_set_mode(int mode) {
  if (mode < MODE_MANUAL || mode > MODE_LAND || mode == G.mode) return;
  if (mode == MODE_LAND && !(G.rules.land_factor > 0)) return;
  if (mode == MODE_MANUAL && G.status == FLYING) {
    // Die Nase bleibt, wo sie gerade ist.
    nose_dir(G.s, dominant(G.s), G.man_ux, G.man_uy);
  }
  G.mode = mode;
  G.auto_cutoff = 0;
  update_telemetry();
}

SIM_EXPORT(sim_set_angle)
void sim_set_angle(double radians) {
  sincos(radians, G.man_uy, G.man_ux);
  update_telemetry();
}

SIM_EXPORT(sim_turn)
void sim_turn(double delta) {
  if (G.mode != MODE_MANUAL) sim_set_mode(MODE_MANUAL);
  double s, c;
  sincos(delta, s, c);
  double ux = G.man_ux * c - G.man_uy * s;
  double uy = G.man_ux * s + G.man_uy * c;
  double n = hyp(ux, uy);
  G.man_ux = ux / n;
  G.man_uy = uy / n;
  update_telemetry();
}

SIM_EXPORT(sim_respawn)
void sim_respawn() {
  if (G.status == LANDED) return;
  G.status = LANDED;
  G.land_body = G.last_body;
  G.land_c = G.last_c;
  G.land_s = G.last_s;
  G.s.fuel = G.fuel0;
  G.engine = 0;
  G.engine_lock = 1;
  G.mode = MODE_MANUAL;
  G.auto_cutoff = 0;
  G.impact_speed = 0;
  G.peri_count = 0;
  G.hit_body = -1;
  G.orbit_angle = 0;
  G.swing_in_body = -2;
  refresh_bodies(G.s);
  clear_prediction();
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
    double F = (G.engine && G.s.fuel > 0 && G.mode != MODE_LAND) ? G.throttle * G.thrust_max : 0.0;
    if (!(F > 0)) {
      G.s.t = t_end;
      break;
    }
    const BodyDef& p = B[G.land_body];
    double m = G.dry + G.s.fuel;
    double g = p.gm * gm_scale / (p.radius * p.radius);
    if (F > m * g) {
      liftoff();
      break;
    }
    double h = t_end - G.s.t;
    if (G.rules.infinite_fuel) {
      G.s.t = t_end;
      break;
    }
    double mdot = F / G.ve;
    double t_fuel = G.s.fuel / mdot;
    double m_lift = F / g; // unterhalb dieser Masse hebt die Rakete ab
    double t_lift = (m - m_lift) / mdot;
    if (m_lift > G.dry && t_lift <= h) {
      double f1 = max_(0.0, G.s.fuel - mdot * t_lift);
      G.dv_spent += G.ve * ln(m / (G.dry + f1));
      G.s.fuel = f1;
      G.s.t += t_lift;
      liftoff();
      break;
    }
    double f1 = t_fuel <= h ? 0.0 : G.s.fuel - mdot * h;
    G.dv_spent += G.ve * ln(m / (G.dry + f1));
    G.s.fuel = f1;
    G.s.t = t_fuel <= h ? G.s.t + t_fuel : t_end;
  }

  while (G.status == FLYING && G.s.t < t_end && G.steps < max_steps) {
    Integ& s = G.s;
    const int ref0 = G.ref;
    Thrust th = make_thrust(s, ref0);
    if (th.F > 0) nose_dir(s, ref0, G.dir_x, G.dir_y);
    const double F = th.F;
    const double m0 = G.dry + s.fuel, t_before = s.t;
    double r0 = hyp(s.y[0], s.y[1]);
    double rv0 = s.y[0] * s.y[2] + s.y[1] * s.y[3];
    double qx0 = 0, qy0 = 0;
    if (ref0 >= 0) qx0 = s.y[0] - s.pl[ref0].x, qy0 = s.y[1] - s.pl[ref0].y;
    double tax = 0, tay = 0;
    thrust_accel(s.t, s.y, m0, th, tax, tay);

    int hit = advance(s, th, G.dry, t_end, 1e-9, 0.1);
    ++G.steps;

    // verbrauchtes Geschwindigkeitsvermögen
    double m1 = G.dry + s.fuel;
    if (m1 < m0) G.dv_spent += G.ve * ln(m0 / m1);
    else G.dv_spent += hyp(tax, tay) * (s.t - t_before);

    int ref1 = hit ? ref0 : dominant(s);
    log_point(log_buf, 5, G.log_count, s, ref1);

    double r1 = hyp(s.y[0], s.y[1]);
    double rv1 = s.y[0] * s.y[2] + s.y[1] * s.y[3];
    double v1 = hyp(s.y[2], s.y[3]);
    G.min_r = min_(G.min_r, r1);
    if (!hit && rv0 < 0 && rv1 >= 0 && ref1 < 0) {
      double rp = min_(r0, r1);
      if (F == 0) rp = min_(rp, osc_perihelion(s.y));
      ++G.peri_count;
      G.peri_r = rp;
      G.min_r = min_(G.min_r, rp);
      if (F == 0 && rp < sun_radius) hit = HIT_SUN; // Sonne zwischen zwei Schritten gestreift
    }

    // Winkel um den Bezugskörper und Wechsel des Einflussbereichs
    if (ref1 == ref0 && ref0 >= 0) {
      double qx1 = s.y[0] - s.pl[ref0].x, qy1 = s.y[1] - s.pl[ref0].y;
      double sn = (qx0 * qy1 - qy0 * qx1) / (hyp(qx0, qy0) * hyp(qx1, qy1));
      G.orbit_angle += sn * (1.0 + sn * sn / 6.0);
    } else if (ref1 != ref0) {
      G.orbit_angle = 0;
      if (ref0 < 0 && ref1 >= 0) {
        G.swing_in_body = ref1;
        G.swing_in_v = v1;
        G.swing_in_dv = G.dv_spent;
      } else if (ref1 < 0 && ref0 == G.swing_in_body) {
        // Vorbeiflug: schneller um die Sonne als vorher, und das ohne Schub?
        double gain = v1 - G.swing_in_v;
        if (G.dv_spent - G.swing_in_dv < 300.0 && gain > 1000.0) {
          ++G.swing_count;
          G.swing_gain = gain;
          G.swing_body = ref0;
        }
        G.swing_in_body = -2;
      }
    }
    G.ref = ref1;

    if (hit == HIT_SUN) {
      stop_at(HIT_SUN, -1);
      G.impact_speed = v1;
    } else if (hit) {
      const int i = hit - HIT_MERCURY;
      double svx, svy, ux, uy;
      surface_velocity(s, i, s.y[0], s.y[1], svx, svy);
      double speed = hyp(s.y[2] - svx, s.y[3] - svy);
      double px = s.y[0] - s.pl[i].x, py = s.y[1] - s.pl[i].y, d = hyp(px, py);
      nose_dir(s, i, ux, uy);
      double tilt = G.mode == MODE_LAND ? 1.0 : (ux * px + uy * py) / d;
      if (G.rules.land_factor > 0 && speed <= G.rules.land_factor * B[i].v_esc &&
          tilt >= G.rules.tilt_cos) {
        touch_down(i, speed);
      } else {
        stop_at(hit, i);
        G.impact_speed = speed;
      }
    } else if (r1 > R_OUT && 0.5 * v1 * v1 - GM_SUN / r1 > 0) {
      stop_at(ESCAPED, -1);
    }
  }

  if (G.status != FLYING) G.s.t = t_end;
  refresh_bodies(G.s);
  if (G.status != FLYING) clear_prediction();
  update_telemetry();
  return G.s.t - t0;
}

// Vorhersage der antriebslosen Bahn ab jetzt: höchstens einen Umlauf (um die
// Sonne oder um den Körper, in dessen Einflussbereich die Rakete ist), bis zu
// einem Einschlag oder bis zum Ende des Zeitraums.
SIM_EXPORT(sim_predict)
int sim_predict(double horizon, int frame) {
  clear_prediction();
  if (G.status != FLYING) {
    update_telemetry();
    return 0;
  }
  if (frame < 0 || frame >= NB) frame = -1;
  Integ s = G.s;
  const Thrust coast{0, 0, MODE_MANUAL, -1, 1, 0};
  const double t_start = s.t, t_end = s.t + horizon;
  const int ref_start = dominant(s);
  int n = 0;
  log_point(pred_buf, 4, n, s, frame);
  double min_r = hyp(s.y[0], s.y[1]), t_min = 0, angle = 0, angle_ref = 0;
  double min_d[N_BODIES] = {0, 0, 0, 0, 0};
  for (int i = 0; i < NB; ++i) min_d[i] = hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y);
  int outcome = 0;

  while (n < BUF_POINTS && s.t < t_end) {
    double x0 = s.y[0], y0 = s.y[1], r0 = hyp(x0, y0);
    double rv0 = x0 * s.y[2] + y0 * s.y[3];
    double qx0 = 0, qy0 = 0;
    if (ref_start >= 0) qx0 = x0 - s.pl[ref_start].x, qy0 = y0 - s.pl[ref_start].y;
    int hit = advance(s, coast, G.dry, t_end, 1e-7, 0.05);
    log_point(pred_buf, 4, n, s, frame);
    double r1 = hyp(s.y[0], s.y[1]);
    double rv1 = s.y[0] * s.y[2] + s.y[1] * s.y[3];
    if (r1 < min_r) min_r = r1, t_min = s.t - t_start;
    for (int i = 0; i < NB; ++i)
      min_d[i] = min_(min_d[i], hyp(s.y[0] - s.pl[i].x, s.y[1] - s.pl[i].y));
    const int ref = hit ? ref_start : dominant(s);
    if (!hit && rv0 < 0 && rv1 >= 0 && ref < 0) {
      double rp = osc_perihelion(s.y);
      if (rp < min_r) min_r = rp, t_min = s.t - t_start;
      if (rp < sun_radius) hit = HIT_SUN;
    }
    if (hit) {
      outcome = hit;
      if (hit == HIT_SUN) {
        G.pred_impact = hyp(s.y[2], s.y[3]);
      } else {
        double svx, svy;
        surface_velocity(s, hit - HIT_MERCURY, s.y[0], s.y[1], svx, svy);
        G.pred_impact = hyp(s.y[2] - svx, s.y[3] - svy);
      }
      break;
    }
    double sn = (x0 * s.y[1] - y0 * s.y[0]) / (r0 * r1); // Sinus des überstrichenen Winkels
    angle += abs_(sn) * (1.0 + sn * sn / 6.0);
    if (angle > TWO_PI * 1.02 || r1 > 6.0 * AU) break;
    if (ref_start >= 0 && ref == ref_start) {
      double qx1 = s.y[0] - s.pl[ref_start].x, qy1 = s.y[1] - s.pl[ref_start].y;
      double sq = (qx0 * qy1 - qy0 * qx1) / (hyp(qx0, qy0) * hyp(qx1, qy1));
      angle_ref += abs_(sq) * (1.0 + sq * sq / 6.0);
      if (angle_ref > TWO_PI * 1.03) break; // geschlossene Bahn um den Körper
    }
  }

  G.pred_count = n;
  G.pred_outcome = outcome;
  G.pred_min_r = min_r;
  G.pred_t_min = t_min;
  G.pred_t_end = s.t - t_start;
  for (int i = 0; i < N_BODIES; ++i) G.pred_min_d[i] = min_d[i];
  update_telemetry();
  return n;
}

// Bahnellipse eines Körpers als geschlossener Linienzug, relativ zum Zentralkörper.
SIM_EXPORT(sim_orbit)
int sim_orbit(int body, int n) {
  if (body < 0 || body >= NB) return 0;
  if (n > ORBIT_POINTS) n = ORBIT_POINTS;
  if (n < 2) return 0;
  const BodyDef& p = B[body];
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
