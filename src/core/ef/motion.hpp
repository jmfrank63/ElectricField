#pragma once
// Motion of the charges of a system under their mutual electric forces (trackers EMF-10, EMF-11).
// Classical mechanics and nothing else: for every charge  dx/dt = v  and  m dv/dt = F,  with F from
// ef/forces.hpp. No radiation, no magnetic force, no speed limit. Core units throughout (ef/units.hpp).
//
// The 11 Runge-Kutta methods of the field-line tracer (ef/rk.hpp) do the stepping. They integrate one
// value type; here that value is the whole state, 6 numbers per charge (MotionVec).
//
// What moves today: uniformly charged balls (ChargeModel::Uniform), each on its own. Moving charges are
// never points (see kMinMotionRadius). Since EMF-11 two balls that meet bounce elastically and by default
// (ContactRule::Bounce): they are hard, never overlap, and the frictionless collision along the line of
// centres keeps momentum and kinetic energy. Setting contact = ContactRule::PassThrough keeps the older
// behaviour, where the balls pass through each other with the overlap force, for comparison. Not yet:
// rigid groups (Charge::group) and the equipotential-surface model, where a force acts on a body as a
// whole. Motion refuses such systems.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

#include "ef/charge_system.hpp"
#include "ef/forces.hpp"
#include "ef/method.hpp"

namespace ef {

// The value the solvers integrate: x, y, z, vx, vy, vz of every charge in charge order. An empty value
// stands for zero of any size, which is what the solvers' T(0.0) creates.
struct MotionVec {
  std::vector<double> v;

  MotionVec() = default;
  explicit MotionVec(double) {}  // zero
  static MotionVec zeros(std::size_t n) {
    MotionVec r;
    r.v.assign(n, 0.);
    return r;
  }

  MotionVec& operator+=(const MotionVec& o) {
    if (o.v.empty()) return *this;
    if (v.empty()) {
      v = o.v;
      return *this;
    }
    for (std::size_t i = 0; i < v.size(); ++i) v[i] += o.v[i];
    return *this;
  }
  MotionVec& operator-=(const MotionVec& o) {
    if (o.v.empty()) return *this;
    if (v.empty()) v.assign(o.v.size(), 0.);
    for (std::size_t i = 0; i < v.size(); ++i) v[i] -= o.v[i];
    return *this;
  }
  MotionVec& operator*=(double s) {
    for (double& x : v) x *= s;
    return *this;
  }
  friend MotionVec operator+(MotionVec a, const MotionVec& b) { return a += b; }
  friend MotionVec operator-(MotionVec a, const MotionVec& b) { return a -= b; }
  friend MotionVec operator*(MotionVec a, double s) { return a *= s; }
  friend MotionVec operator*(double s, MotionVec a) { return a *= s; }
};

// Largest component. Only what the solvers' own step control would use; Motion measures the error of a
// step against the scales of the system instead (see Motion::scales).
inline double magnitude(const MotionVec& a) {
  double m = 0;
  for (const double x : a.v) m = std::max(m, std::abs(x));
  return m;
}

// Moving charges are never points. Between two points the force grows without limit as they approach,
// and two opposite ones meet after a finite time; no motion can be computed through that. A system
// without a ball radius (the built-in arrangements, old files) is therefore moved as balls of this
// radius, the agreed minimal size of a charge. Between balls the force is finite everywhere.
inline constexpr double kMinMotionRadius = 1.;

// What two balls do when their centres come within 2R of each other (R = the system's ball radius).
//  Bounce:      hard balls meet elastically (EMF-11, the default). The normal part of the relative
//               velocity reverses as in a frictionless 1-D collision, the tangential part continues;
//               the balls never overlap, and a pair the electric force presses together rests at
//               contact instead of rattling. A contact that cannot be resolved makes the step report
//               Unresolved rather than passing a ball through another.
//  PassThrough: the older behaviour (EMF-10): the overlap force is finite, so the balls pass through
//               each other. Kept as a per-configuration setting for comparison.
enum class ContactRule { Bounce, PassThrough };

struct MotionSettings {
  Method method = Method::AdaptiveCashKarp;
  // Fixed-step methods: the time step. Adaptive methods: the first step tried.
  double step = 1e-3;
  // Adaptive methods: the largest error allowed in one step, as a fraction of the smallest distance
  // between two charges (positions) and of the typical speed (velocities).
  double tolerance = 1e-9;
  // Adaptive methods: limits of the step; 0 = none.
  double minStep = 0;
  double maxStep = 0;
  // What happens where two balls meet. Bounce is the decided default (EMF-11): hard balls, elastic,
  // frictionless. PassThrough reproduces the old overlap-force behaviour for comparison.
  ContactRule contact = ContactRule::Bounce;
};

// The quantities that motion under internal forces must keep constant, and the two that it trades.
struct MotionTotals {
  double mass = 0;
  double kinetic = 0;
  double potential = 0;  // ef::potentialEnergy
  Vec3 momentum;
  Vec3 angularMomentum;  // about the origin
  Vec3 centreOfMass;
  double energy() const { return kinetic + potential; }
};

inline MotionTotals totals(const ChargeSystem& s) {
  MotionTotals t;
  for (const Charge& c : s.charges) {
    const Vec3 x = c.position3();
    t.mass += c.mass;
    t.kinetic += 0.5 * c.mass * (c.velocity * c.velocity);
    t.momentum += c.velocity * c.mass;
    t.angularMomentum += cross(x, c.velocity) * c.mass;
    t.centreOfMass += x * c.mass;
  }
  if (t.mass > 0) t.centreOfMass /= t.mass;
  t.potential = potentialEnergy(s);
  return t;
}

// The speed of the fastest charge. Compare with Units::speedOfLight() to see whether a run has left the
// range where classical motion means anything.
inline double fastest(const ChargeSystem& s) {
  double v = 0;
  for (const Charge& c : s.charges) v = std::max(v, c.velocity.Length());
  return v;
}

// Why Motion::advance returned.
enum class MotionStop {
  Reached,     // the requested time
  StepLimit,   // the allowed number of steps was used up first
  Unresolved,  // adaptive methods: no step is small enough for the tolerance. Only an extremely small ball
               // radius can cause this, by making the force almost unlimited where two balls coincide.
               // The state is the last one that could still be computed.
  NotFinite    // a position or velocity is no longer a finite number
};

class Motion {
 public:
  // Throws std::invalid_argument for a system or settings it cannot move (see the top of this file).
  explicit Motion(ChargeSystem system, MotionSettings settings = {}) : m_sys(std::move(system)), m_set(settings) {
    if (!(m_sys.radius > 0)) m_sys.radius = kMinMotionRadius;  // never points; system().radius says what is used
    if (m_sys.conductor())
      throw std::invalid_argument("motion: the equipotential-surface model moves bodies as a whole, which is not built yet");
    if (!(m_set.step > 0) || !std::isfinite(m_set.step)) throw std::invalid_argument("motion: the time step must be positive");
    if (!(m_set.tolerance > 0) || !std::isfinite(m_set.tolerance)) throw std::invalid_argument("motion: the tolerance must be positive");
    if (m_set.minStep < 0 || m_set.maxStep < 0) throw std::invalid_argument("motion: step limits cannot be negative");
    m_invMass.reserve(m_sys.charges.size());
    for (const Charge& c : m_sys.charges) {
      if (c.group != 0) throw std::invalid_argument("motion: rigid groups of balls cannot move yet");
      if (!(c.mass > 0) || !std::isfinite(c.mass)) throw std::invalid_argument("motion: every mass must be positive");
      m_invMass.push_back(1. / c.mass);
    }
    // Integrate in a centre-of-mass-centred frame (see maybeRebase): the internal positions are the
    // caller's minus m_offset. For ordinary coordinates the offset is 0 and nothing changes. PassThrough
    // keeps its legacy frame and path exactly as before, bit for bit.
    if (m_set.contact == ContactRule::Bounce) maybeRebase();
    m_work = m_sys;
    syncView();
    m_h = m_set.maxStep > 0 ? std::min(m_set.step, m_set.maxStep) : m_set.step;
  }

  // The system in the caller's original frame: the internal offset is added back on read. Between steps
  // this is a faithful view of the state; the integrated positions themselves may live near the origin.
  const ChargeSystem& system() const { return m_view; }
  const MotionSettings& settings() const { return m_set; }
  double time() const { return m_time; }
  double lastStep() const { return m_last; }          // the size of the step taken last
  std::size_t steps() const { return m_steps; }       // steps taken
  std::size_t rejected() const { return m_rejected; } // adaptive: trial steps that were too inaccurate and repeated smaller
  // Times the internal integration frame was moved to the centre of mass (Bounce only). Rare: once at
  // construction for far coordinates and then only when the system drifts far in the internal frame.
  std::size_t rebases() const { return m_rebases; }
  // Adaptive methods: true once no step was small enough for the tolerance (see MotionStop::Unresolved).
  // The run does not move on from there. A fixed-step method cannot notice this; watch its energy instead.
  bool unresolved() const { return m_unresolved; }
  bool finite() const {
    for (const Charge& c : m_sys.charges) {
      const Vec3 x = c.position3();
      if (!std::isfinite(x.X + x.Y + x.Z + c.velocity.X + c.velocity.Y + c.velocity.Z)) return false;
    }
    return true;
  }

  // One step: of the set size for a fixed-step method, of the size the error allows for an adaptive one.
  // False, with the state unchanged, when the run is unresolved().
  bool step() { return stepUpTo(std::numeric_limits<double>::infinity()); }

  // Moves on by `duration` and lands on that time exactly, shortening the last step.
  MotionStop advance(double duration, std::size_t maxSteps = 10'000'000) {
    const double target = m_time + duration;
    std::size_t used = 0;
    while (target - m_time > 4. * std::numeric_limits<double>::epsilon() * std::max(std::abs(target), std::abs(m_time))) {
      if (used++ >= maxSteps) return MotionStop::StepLimit;
      if (!stepUpTo(target - m_time)) return MotionStop::Unresolved;
      if (!finite()) return MotionStop::NotFinite;
    }
    if (duration > 0) m_time = target;
    return MotionStop::Reached;
  }

 private:
  static constexpr std::size_t kPerCharge = 6;

  // The internal origin follows the system (EMF-11). Every force and potential depends only on differences
  // of positions, so moving the origin is exact physics: velocities, separations and the energy are
  // unchanged. It keeps the integrated coordinates small next to the ball radius, so a contact located at
  // 1e14 is as well conditioned as one at the origin. The caller never sees the offset: system() adds it
  // back and totals() works on those positions. The internal origin moves only when the INTERNAL
  // coordinates grow far (kRebaseRatio times) beyond the system's own extent: after a rebase they sit
  // near the centre of mass, so the trigger cannot fire again until the system genuinely drifts that far
  // in the internal frame. Triggering on the reconstructed absolute position instead would re-fire every
  // step (small internal + large offset) and round the offset away. Rebasing is further guarded so it
  // only ever preserves all representable adjacent gaps (64 ulps) and pair separations; an axis whose
  // shift would damage them keeps its coordinate, and if nothing is safe the run stays in the caller's
  // frame. See safeOffset().
  static constexpr double kRebaseRatio = 1e6;

  // Largest distance between two centres; the ball radius when there is only one charge.
  double extent() const {
    double e = m_sys.radius;
    const std::size_t n = m_sys.charges.size();
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = i + 1; j < n; ++j)
        e = std::max(e, (m_sys.charges[i].position3() - m_sys.charges[j].position3()).Length());
    return e;
  }

  // Mass-weighted centre of the internal (= offset-relative) positions.
  Vec3 relativeCentre() const {
    Vec3 c;
    double mass = 0;
    for (const Charge& ch : m_sys.charges) {
      c += ch.position3() * ch.mass;
      mass += ch.mass;
    }
    return mass > 0 ? c / mass : c;
  }

  // The ulp of a double at magnitude |x| (0 for zero / non-finite).
  static double ulpAt(double x) {
    const double a = std::abs(x);
    if (!(a > 0.) || !std::isfinite(a)) return 0.;
    return std::nextafter(a, std::numeric_limits<double>::infinity()) - a;
  }

  // Would shifting every coordinate on one axis by `c` preserve that axis's representable gaps? Two
  // distinct coordinates closer than 64 ulps of c would collapse to the same value (or round by more
  // than their gap); equal coordinates stay equal under a uniform shift. This is the per-axis minimal-gap
  // test: a huge x translation must not be allowed to decide the fate of a small y structure.
  bool axisShiftSafe(int axis, double c) const {
    const double u = ulpAt(c);
    if (u == 0.) return true;
    std::vector<double> v;
    v.reserve(m_sys.charges.size());
    for (const Charge& ch : m_sys.charges) v.push_back(axis == 0 ? ch.position.X : axis == 1 ? ch.position.Y : ch.z);
    std::sort(v.begin(), v.end());
    for (std::size_t i = 1; i < v.size(); ++i) {
      if (v[i] == v[i - 1]) continue;  // identical coordinates stay identical under a uniform shift
      if (v[i] - v[i - 1] < 64. * u) return false;
    }
    return true;
  }

  // Does subtracting `off` preserve every pair separation to the representation of that separation? A
  // rebase that would move a gap by more than 64 ulps of its own scale can flip a contact decision (e.g.
  // a 1e-4 gap under a 1e12 centre component), so it must not happen.
  bool shiftPreservesSeparations(const Vec3& off) const {
    const double contact = contactDistance();
    for (std::size_t i = 0; i < m_sys.charges.size(); ++i) {
      for (std::size_t j = i + 1; j < m_sys.charges.size(); ++j) {
        const Vec3 pi = m_sys.charges[i].position3(), pj = m_sys.charges[j].position3();
        const double oldSep = (pi - pj).Length();
        const double newSep = ((pi - off) - (pj - off)).Length();
        const double bound = 64. * std::numeric_limits<double>::epsilon() * std::max(oldSep, contact);
        if (std::abs(newSep - oldSep) > bound) return false;
      }
    }
    return true;
  }

  // The safe origin shift: include a centre component only when shifting that axis keeps its representable
  // gaps, and only when the resulting shift preserves every pair separation. An unsafe axis keeps its
  // coordinate (that offset component stays 0), so a huge x translation can be removed while a small y
  // contact structure is left intact. Returns zero when no safe shift exists: the run then honestly stays
  // in the caller's frame. The result is still one vector applied identically to every charge.
  Vec3 safeOffset() const {
    const Vec3 centre = relativeCentre();
    const double c[3] = {centre.X, centre.Y, centre.Z};
    Vec3 off;
    for (int a = 0; a < 3; ++a) {
      if (c[a] == 0. || !axisShiftSafe(a, c[a])) continue;
      Vec3 axisOff;
      if (a == 0) axisOff.X = c[a];
      if (a == 1) axisOff.Y = c[a];
      if (a == 2) axisOff.Z = c[a];
      if (!shiftPreservesSeparations(axisOff)) continue;
      if (a == 0) off.X = c[a];
      if (a == 1) off.Y = c[a];
      if (a == 2) off.Z = c[a];
    }
    if (!shiftPreservesSeparations(off)) return Vec3{};
    return off;
  }

  void applyOffset(const Vec3& off) {
    for (Charge& ch : m_sys.charges) {
      const Vec3 x = ch.position3() - off;
      ch.position = Vec2(x.X, x.Y);
      ch.z = x.Z;
    }
    m_offset += off;
    ++m_rebases;
    m_work = m_sys;
    syncView();
  }

  // Trigger on the internal coordinates only. After a rebase these are near the centre of mass (small),
  // so this is a rare event, not a per-step one; it fires again only when the system has drifted
  // kRebaseRatio extents in the internal frame. The safe-shift guard is re-evaluated each time: it may
  // refuse an axis forever if the geometry there cannot survive the rounding, which is the honest outcome.
  void maybeRebase() {
    if (m_sys.charges.empty()) return;
    const double scale = std::max(extent(), std::numeric_limits<double>::min());
    bool far = false;
    for (const Charge& ch : m_sys.charges) {
      if (ch.position3().Length() > kRebaseRatio * scale) {
        far = true;
        break;
      }
    }
    if (!far) return;
    const Vec3 off = safeOffset();
    if (off.X == 0. && off.Y == 0. && off.Z == 0.) return;  // nothing safe to shift
    applyOffset(off);
  }

  // Refresh the caller's view: internal positions plus the (single, uniform) offset.
  void syncView() {
    m_view = m_sys;
    if (m_offset.X == 0. && m_offset.Y == 0. && m_offset.Z == 0.) return;  // bit for bit when not rebased
    for (Charge& ch : m_view.charges) {
      const Vec3 x = ch.position3() + m_offset;
      ch.position = Vec2(x.X, x.Y);
      ch.z = x.Z;
    }
  }

  MotionVec pack() const {
    MotionVec y = MotionVec::zeros(kPerCharge * m_sys.charges.size());
    for (std::size_t i = 0; i < m_sys.charges.size(); ++i) {
      const Charge& c = m_sys.charges[i];
      double* p = &y.v[kPerCharge * i];
      p[0] = c.position.X, p[1] = c.position.Y, p[2] = c.z;
      p[3] = c.velocity.X, p[4] = c.velocity.Y, p[5] = c.velocity.Z;
    }
    return y;
  }
  void unpack(const MotionVec& y) {
    for (std::size_t i = 0; i < m_sys.charges.size(); ++i) {
      Charge& c = m_sys.charges[i];
      const double* p = &y.v[kPerCharge * i];
      c.position = Vec2(p[0], p[1]);
      c.z = p[2];
      c.velocity = Vec3(p[3], p[4], p[5]);
    }
  }

  // d(state)/dt: the velocities, and the forces of ef/forces.hpp divided by the masses.
  MotionVec derivative(const MotionVec& y) {
    const std::size_t n = m_work.charges.size();
    for (std::size_t i = 0; i < n; ++i) {
      const double* p = &y.v[kPerCharge * i];
      m_work.charges[i].position = Vec2(p[0], p[1]);
      m_work.charges[i].z = p[2];
    }
    const std::vector<Vec3> f = forces(m_work);
    MotionVec d = MotionVec::zeros(kPerCharge * n);
    for (std::size_t i = 0; i < n; ++i) {
      const double* p = &y.v[kPerCharge * i];
      double* q = &d.v[kPerCharge * i];
      q[0] = p[3], q[1] = p[4], q[2] = p[5];
      q[3] = f[i].X * m_invMass[i], q[4] = f[i].Y * m_invMass[i], q[5] = f[i].Z * m_invMass[i];
    }
    return d;
  }

  // What an error is measured against, so that the tolerance means the same in any units.
  //  length: the smallest distance between two centres. For balls not below the radius: inside that the
  //          force is smooth and nothing needs resolving. This is what shrinks the step when charges close in.
  //  speed:  sqrt(2 (kinetic energy + sum of |pair energies|) / total mass).
  struct Scales {
    double length = 1;
    double speed = 1;
  };
  Scales scales(const MotionVec& y) const {
    const std::size_t n = m_sys.charges.size();
    double minD = std::numeric_limits<double>::infinity();
    double mass = 0, energy = 0;
    for (std::size_t i = 0; i < n; ++i) {
      const double* p = &y.v[kPerCharge * i];
      const double m = m_sys.charges[i].mass;
      mass += m;
      energy += 0.5 * m * (p[3] * p[3] + p[4] * p[4] + p[5] * p[5]);
      for (std::size_t j = i + 1; j < n; ++j) {
        const double* q = &y.v[kPerCharge * j];
        const double d = Vec3(p[0] - q[0], p[1] - q[1], p[2] - q[2]).Length();
        minD = std::min(minD, d);
        energy += std::abs(m_sys.charges[i].charge * m_sys.charges[j].charge * pairEnergy(d, m_sys.radius));
      }
    }
    Scales s;
    if (n >= 2 && std::isfinite(minD)) s.length = std::max(minD, m_sys.radius);
    const double speed = mass > 0 ? std::sqrt(2. * energy / mass) : 0;
    if (speed > 0 && std::isfinite(speed)) s.speed = speed;
    return s;
  }
  double scaledError(const MotionVec& err, const Scales& s) const {
    double e = 0;
    for (std::size_t i = 0; i * kPerCharge < err.v.size(); ++i) {
      const double* p = &err.v[kPerCharge * i];
      e = std::max(e, Vec3(p[0], p[1], p[2]).Length() / s.length);
      e = std::max(e, Vec3(p[3], p[4], p[5]).Length() / s.speed);
    }
    return e;
  }

  // Below this a step no longer changes the time; a step this small is accepted whatever its error.
  double floorStep() const { return std::max(m_set.minStep, 1e-13 * std::max(std::abs(m_time), m_set.step)); }

  // Fixed step.
  template <unsigned Stages>
  MotionVec stepWith(rk::RungeKutta<MotionVec, Stages>& solver, const MotionVec& y, double room, double& taken) {
    taken = std::min(m_set.step, room);
    return solver.SolveStepFixed([this](double, const MotionVec& at) { return derivative(at); }, y, m_time, taken);
  }

  // Adaptive step: both solutions of the embedded pair, their difference measured against the scales,
  // repeated smaller until it is within the tolerance. (Chosen over the fixed-step overload for the
  // adaptive solvers because their class is the nearer base.)
  template <unsigned Stages, unsigned Order>
  MotionVec stepWith(rk::AdaptiveRungeKutta<MotionVec, Stages, Order>& solver, const MotionVec& y, double room, double& taken) {
    const Scales sc = scales(y);
    const double exponent = 1. / info(m_set.method).order;
    // ef/rk.hpp keeps Dormand-Prince's second weight row as the error weights themselves (see the note
    // there), so for that method the "low" solution minus the start is the error.
    const bool lowIsError = m_set.method == Method::AdaptiveDormandPrince;
    const bool limited = room < m_h;
    double h = std::min(m_h, room);
    bool repeated = false;
    for (;;) {
      MotionVec high, low;
      solver.SolveStepPair([this](double, const MotionVec& at) { return derivative(at); }, y, m_time, h, high, low);
      const double e = scaledError(lowIsError ? low - y : high - low, sc);
      if (e > m_set.tolerance && h <= floorStep()) {
        // No smaller step exists. Leave the state where it is.
        m_unresolved = true;
        m_h = h;
        taken = 0;
        return y;
      }
      if (e <= m_set.tolerance) {
        double grow = 5.;
        if (e > 0 && std::isfinite(e)) grow = std::clamp(0.9 * std::pow(m_set.tolerance / e, exponent), 0.2, 5.);
        // A step shortened only to land on a requested time says nothing about the step the motion allows.
        if (!limited || repeated) m_h = h * grow;
        if (m_set.maxStep > 0) m_h = std::min(m_h, m_set.maxStep);
        m_h = std::max(m_h, floorStep());
        taken = h;
        return high;
      }
      ++m_rejected;
      repeated = true;
      const double shrink = std::isfinite(e) ? std::clamp(0.9 * std::pow(m_set.tolerance / e, exponent), 0.1, 0.9) : 0.1;
      h = std::max(h * shrink, floorStep());
    }
  }

  // --- Contact (EMF-11) -----------------------------------------------------------------------------
  // Decision table, evaluated fresh on the accepted chord (pre-step state -> post-step state):
  //  1. NO CONTACT ON THE CHORD: the pair recedes, the chord misses the contact sphere, or the entry
  //     fraction lies outside the chord. Free motion; nothing is carried from any trial.
  //  2. FRESH RESOLVABLE ENTRY: a certified physical entry inside the chord whose contact distance is
  //     above s_geom. The step is re-integrated exactly to the entry, the elastic impulse is applied at
  //     the contact state (positions projected to 2R best effort), and the remainder is integrated and
  //     re-detected. The split loop is bounded; exhausting it is Unresolved.
  //  3. UNREPRESENTABLE ENTRY: a certified entry whose contact distance is below s_geom. The step fails
  //     honestly: the caller's state is restored, unresolved() is set, step() returns false.
  //  4. RESTING / SUB-RESOLUTION CONTACT: a pair at (or within s_slack of) 2R whose whole possible
  //     excursion around contact on the step - the gap reached plus the further turning or free
  //     displacement - is below s_geom. It is held at 2R (positions projected, no impulse) while the
  //     electric force keeps acting. A resolvable excursion is a fresh entry and stays an elastic impact.
  //
  // Scales (one hierarchy):
  //  s_slack = kContactSlack * radius (1e-10 R): the touching/landing band. Decides "counts as touching
  //            or at 2R" (initial contact resolution, resting candidacy) and how far inside contact a
  //            located contact lands. Radius-proportional, never coordinate-scaled.
  //  s_eps   = kResolveEpsilon * radius (1e-12 R): residual overlap accepted by the resolver postcondition.
  //  s_geom  = kContactResolution * eps * |x| (64 ulps of the INTERNAL position): representational
  //            resolution. Because the integration frame follows the centre of mass (see maybeRebase),
  //            |x| is the system's own extent, not the caller's coordinate, so s_geom stays tiny next to
  //            the contact distance. Used ONLY for "can this be represented/located" (case 3 and the
  //            resting excursion bound); it never sets the landing depth and never authorizes an impulse.
  //  s_end   = kContactEndMargin (~64 eps of a step fraction): rounding of the entry fraction at the
  //            step's end for a shortened step. A closest approach inside s_end of the end cannot
  //            certify "no contact".
  //  s_fraction = kContactFractionUlps * eps * max(1, |fraction|): the accepted-chord endpoint and
  //            simultaneity allowance. Fraction space only - never scaled by coordinates or chord length.
  //
  // Two invariants follow: (1) impulse authorization is exactly two paths - a fresh certified entry on
  // the accepted chord (each pair certified independently; applied at the contact state, with pairs whose
  // fractions agree to s_fraction impulsed together), or a meaningful overlap at a step end. No
  // certificate is carried from a trial, and endpoint proximity alone authorizes nothing; an entry
  // certifiably after the accepted step (fraction beyond 1 by more than s_fraction) is free motion.
  // (2) A pair whose gap is too large to rest is also not eligible for an impulse by proximity: positive
  // gaps are free motion, never a bounce.
  static constexpr double kContactSlack = 1e-10;
  static constexpr double kResolveEpsilon = 1e-12;
  static constexpr double kContactEndMargin = 64. * std::numeric_limits<double>::epsilon();
  // Endpoint/simultaneity allowance on an accepted chord, in ulps of the entry fraction itself.
  static constexpr double kContactFractionUlps = 4.;
  static constexpr double kContactResolution = 64.;
  // Shrinking the step onto a contact needs two or three tries; resolving a pile needs a few passes.
  // These caps only keep a pathological pile from hanging the run. Reaching one makes the step fail
  // (MotionStop::Unresolved) instead of committing a state with a pair still inside a contact.
  static constexpr std::size_t kContactAttempts = 64;
  static constexpr std::size_t kResolverPasses = 256;

  double contactDistance() const { return 2. * m_sys.radius; }
  double contactSlack() const { return kContactSlack * m_sys.radius; }
  double resolveEpsilon() const { return kResolveEpsilon * m_sys.radius; }

  static Vec3 positionOf(const MotionVec& y, std::size_t i) {
    const double* p = &y.v[kPerCharge * i];
    return Vec3(p[0], p[1], p[2]);
  }
  static Vec3 velocityOf(const MotionVec& y, std::size_t i) {
    const double* p = &y.v[kPerCharge * i];
    return Vec3(p[3], p[4], p[5]);
  }

  // The distance below which this pair's contact cannot be told apart from a contact: 64 coordinate ulps.
  double contactResolution(const MotionVec& state, std::size_t i, std::size_t j) const {
    const double contact = contactDistance();
    const double coordinate =
        std::max({positionOf(state, i).Length(), positionOf(state, j).Length(), contact});
    return kContactResolution * std::numeric_limits<double>::epsilon() * coordinate;
  }
  double contactResolution(const MotionVec& from, const MotionVec& to, std::size_t i, std::size_t j) const {
    const double contact = contactDistance();
    const double coordinate = std::max({positionOf(from, i).Length(), positionOf(from, j).Length(),
                                        positionOf(to, i).Length(), positionOf(to, j).Length(), contact});
    return kContactResolution * std::numeric_limits<double>::epsilon() * coordinate;
  }

  // Case 4 of the table above. The pair is at (or within the slack of) contact; how far can its normal
  // motion carry it away from contact before the electric force turns it around, or over one step if it
  // does not turn? When that whole excursion is below the geometric resolution, the contact cannot be
  // located on this step: hold the pair at 2R (the resolver projects and applies no impulse) instead of
  // bouncing it. A resolvable excursion (the 0.001 re-impact) returns false and stays an elastic impact.
  bool restingContact(const MotionVec& state, std::size_t i, std::size_t j) const {
    const Vec3 r = positionOf(state, i) - positionOf(state, j);
    const double len = r.Length();
    if (len > contactDistance() + contactSlack()) return false;
    const double resolution = contactResolution(state, i, j);
    // At a scale where the contact distance itself is below the coordinate resolution, the contact is
    // unrepresentable (case 3), not resting: do not silently absorb a real collision there.
    if (contactDistance() <= resolution) return false;
    const Vec3 nrm = len > 0 ? r / len : Vec3(1, 0, 0);
    const Vec3 vi = velocityOf(state, i), vj = velocityOf(state, j);
    const double vn = (vi - vj) * nrm;
    const double qq = static_cast<double>(m_sys.charges[i].charge) * static_cast<double>(m_sys.charges[j].charge);
    // Signed relative normal acceleration, positive when the electric force pushes the centres apart.
    const double accel = qq * pairForce(len, m_sys.radius) * (m_invMass[i] + m_invMass[j]);
    // The further excursion is the turning amplitude vn^2 / (2|a|): the distance the pair can still move
    // before the force stops it. It does not depend on the accepted step size (a genuine impact arriving
    // with a resolvable velocity must stay elastic even when the contact step is tiny). A neutral pair
    // has no turning amplitude; any non-zero normal velocity is a real impact.
    double further = 0.;
    if (accel != 0.) {
      further = vn * vn / (2. * std::abs(accel));
    } else if (vn != 0.) {
      further = std::numeric_limits<double>::infinity();
    }
    // The whole excursion from contact is the gap already reached plus whatever more the pair can still
    // do. Missing the gap would absorb a resolvable separation near its turning point (and its energy).
    const double gap = std::max(0., len - contactDistance());
    return gap + further <= resolution;
  }

  // Where a step first meets a contact. `inside` means the contact is certifiably within the step, at
  // `fraction` of it. `unrepresentable` means a contact was found but cannot be placed in a double: the
  // entry time rounds to the step's end, or the ball is far smaller than its coordinates. Such a step
  // cannot be certified and must not be committed (it could silently pass one ball through the other).
  struct StepContact {
    double fraction = 1.;
    bool inside = false;
    bool unrepresentable = false;
  };

  // Walk the decision table above for one trial step. Returns the earliest certified contact, or the
  // fact that a contact could not be placed. Receding pairs and crossings outside the step leave it
  // untouched.
  StepContact contactInStep(const MotionVec& from, const MotionVec& to) const {
    const std::size_t n = m_sys.charges.size();
    StepContact found;
    if (n < 2) return found;
    const double contact = contactDistance();
    const double contact2 = contact * contact;
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 r0 = positionOf(from, i) - positionOf(from, j);
        const Vec3 r1 = positionOf(to, i) - positionOf(to, j);
        const double len0 = r0.Length();
        const Vec3 n0 = len0 > 0 ? r0 / len0 : Vec3(1, 0, 0);
        const double vn0 = (velocityOf(from, i) - velocityOf(from, j)) * n0;
        const bool entering = len0 > contact + contactSlack() && vn0 < 0.;
        // 4. Resting / sub-resolution contact: already touching, and the whole excursion the force
        //    allows around contact on this step is below s_geom. Hold it (the resolver projects and
        //    applies no impulse) rather than shrink for the force-driven penetration. If the chord
        //    would carry it through or drive it more than a radius in, fall through and locate instead.
        if (restingContact(from, i, j) && r1 * r0 >= 0 && r1.Length() >= m_sys.radius) continue;
        // 1. No contact on this step: a chord that misses the PHYSICAL contact sphere, a receding pair,
        //    or an entry certifiably at/after the step's end. None of these may trip a guard.
        const Vec3 dr = r1 - r0;
        const double l2 = dr * dr;
        if (!(l2 > 0)) continue;
        const double length = std::sqrt(l2);
        const Vec3 direction = dr / length;
        const double t = r0 * direction;         // where the start lies along the path
        const Vec3 perp = r0 - direction * t;    // its closest distance from the path
        const double perp2 = perp * perp;
        if (perp2 > contact2) continue;          // the straight path misses the physical sphere
        // The entry fraction is always against the physical sphere; the landing depth never shrinks the
        // detection sphere. Detection existence is physical geometry, not representability.
        const double first = (-std::sqrt(contact2 - perp2) - t) / length;
        if (first < 0.) continue;                 // the crossing lies behind the start (receding)
        const double resolution = contactResolution(from, to, i, j);
        // The landing depth is s_slack only. A located impulse is applied at the contact state, so no
        // representable overlap is needed; s_geom does not appear in the landing.
        const double landing = contactSlack();
        if (first >= 1. - kContactEndMargin) {
          // The entry time is at/after the step's end as far as a double can tell. "No contact" may be
          // certified only when the closest approach is strictly, representably beyond the end.
          const double closest = -t / length;
          const bool ambiguous = closest < 1. + kContactEndMargin;
          // An endpoint deeper than one coordinate resolution inside contact means the entry did happen
          // inside the step but cannot be placed.
          const bool deep = contact <= resolution ? (r1.Length() < contact) : (r1.Length() < contact - resolution);
          // An outside endpoint alone proves nothing: the pair can have entered and left contact before
          // the end.
          if (deep || (ambiguous && r1.Length() >= contact)) found.unrepresentable = true;
          continue;
        }
        // 2/3. A physical entry is strictly inside the step. If its contact distance is below the
        // coordinate resolution it cannot be located; report honestly rather than pass through.
        if (contact <= resolution) {
          found.unrepresentable = true;
          continue;
        }
        // Land a touching band past the physical first touch along the chord. Using the landing sphere's
        // entry instead would land at the tangent point for a near-grazing collision, where the normal
        // velocity has already vanished.
        double target = entering ? first : first + landing / length;
        if (target < 1. - kContactEndMargin) {
          found.fraction = std::min(found.fraction, target);
          found.inside = true;
        } else if (first > kContactEndMargin && first < 1. - kContactEndMargin) {
          // The landing target is at or just past the step end. If the current endpoint already
          // penetrates by a representable amount no deeper than the landing, this step is a valid
          // landing. A deep overshoot (the 1e-9 case, where the endpoint is past coincidence) still
          // lands on the physical entry.
          const double depth = contact - r1.Length();
          if (depth < 0. || depth > landing + resolution) {
            found.fraction = std::min(found.fraction, first);
            found.inside = true;
          }
        }
        // Otherwise the contact is at the step end (or on its start): accept as it is.
      }
    }
    return found;
  }

  // A fresh contact on an accepted chord. Each pair is certified independently: an entry fraction
  // representably inside the chord lands and is resolved when its fraction comes due; one representably
  // beyond the chord end is free motion until its own step. The allowance is a few ulps of the fraction
  // itself, never scaled by the coordinates or the chord length, so a short chord cannot widen the end.
  // Pairs whose fractions agree to a few ulps of the fraction are simultaneous and are impulsed together.
  struct ChordContact {
    double fraction = 1.;
    bool any = false;
    bool unrepresentable = false;
    std::vector<std::size_t> pairs;
  };
  ChordContact chordContact(const MotionVec& from, const MotionVec& to) const {
    const std::size_t n = m_sys.charges.size();
    ChordContact best;
    const double contact = contactDistance();
    const double contact2 = contact * contact;
    // The endpoint allowance lives in fraction space only: a few ulps of the entry fraction itself.
    // Never scaled by the coordinates or the chord length, so an entry at fraction 1.5 is demonstrably
    // after the end however short the chord.
    const auto fractionTol = [](double f) {
      return kContactFractionUlps * std::numeric_limits<double>::epsilon() * std::max(1., std::abs(f));
    };
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 r0 = positionOf(from, i) - positionOf(from, j);
        const double len0 = r0.Length();
        const Vec3 n0 = len0 > 0 ? r0 / len0 : Vec3(1, 0, 0);
        const double vn0 = (velocityOf(from, i) - velocityOf(from, j)) * n0;
        // Approaching and not yet overlapping. A pair exactly at 2R and closing has its entry at fraction
        // 0 through the geometry below, so a transferred collision (Newton's cradle) resolves at once.
        // An overlap is the resolver's (it cleans up and applies the impulse); a separated pair inside
        // the touching slack still gets its true entry fraction, never a premature impulse.
        if (!(len0 >= contact && vn0 < 0.)) continue;
        const std::size_t index = i * n + j;
        const Vec3 r1 = positionOf(to, i) - positionOf(to, j);
        const Vec3 dr = r1 - r0;
        const double l2 = dr * dr;
        if (!(l2 > 0)) continue;
        const double length = std::sqrt(l2);
        const Vec3 direction = dr / length;
        const double t = r0 * direction;
        const Vec3 perp = r0 - direction * t;
        const double perp2 = perp * perp;
        if (perp2 > contact2) continue;
        const double first = (-std::sqrt(contact2 - perp2) - t) / length;
        const double tol = fractionTol(first);
        if (first < -tol || first > 1. + tol) continue;
        const double resolution = contactResolution(from, to, i, j);
        if (contact <= resolution) {
          best.unrepresentable = true;
          continue;
        }
        const double f = std::min(std::max(first, 0.), 1.);
        if (!best.any || f < best.fraction - tol) {
          best.fraction = f;
          best.any = true;
          best.pairs.assign(1, index);
        } else if (std::abs(f - best.fraction) <= tol) {
          if (f < best.fraction) best.fraction = f;
          best.pairs.push_back(index);
        }
      }
    }
    return best;
  }

  // Apply the elastic impulse at the contact state, projecting the centres to 2R best effort. A resting
  // pair is held (normal velocity zeroed); a separating or tangential pair is only held at 2R.
  void applyImpulse(std::size_t i, std::size_t j, const MotionVec& pre) {
    Charge& a = m_sys.charges[i];
    Charge& b = m_sys.charges[j];
    const Vec3 d = a.position3() - b.position3();
    const double len = d.Length();
    const Vec3 nrm = len > 0 ? d / len : Vec3(1, 0, 0);
    const double wa = m_invMass[i], wb = m_invMass[j];
    const double share = wa / (wa + wb);
    // Project a representable overlap back to 2R; a pair only inside the touching band (still separated)
    // is left where it is. Projecting a positive gap inward would manufacture an overlap.
    const double gap = std::max(0., contactDistance() - len);
    const Vec3 pa = a.position3() + nrm * (gap * share);
    a.position = Vec2(pa.X, pa.Y);
    a.z = pa.Z;
    const Vec3 pb = b.position3() - nrm * (gap * (1. - share));
    b.position = Vec2(pb.X, pb.Y);
    b.z = pb.Z;
    const double vn = (a.velocity - b.velocity) * nrm;
    if (vn < 0.) {
      if (restingContact(pre, i, j)) {
        a.velocity -= nrm * (vn * share);
        b.velocity += nrm * (vn * (1. - share));
      } else {
        const double impulse = -2. * vn / (wa + wb);
        a.velocity += nrm * (impulse * wa);
        b.velocity -= nrm * (impulse * wb);
      }
    }
  }

  // True when the state at the start of a step has an overlap to clean up, or - on the very first step -
  // a pair genuinely touching within s_slack and still approaching (an impact at t = 0). A positive gap
  // at any later step is free motion for the contact locator to find, never a start-of-step bounce.
  bool needsInitialResolution() const {
    const std::size_t n = m_sys.charges.size();
    const double contact = contactDistance();
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 pi = m_sys.charges[i].position3(), pj = m_sys.charges[j].position3();
        const Vec3 d = pi - pj;
        const double len = d.Length();
        if (len < contact) return true;  // any overlap, even sub-s_eps: the start resolver cleans it up
        if (m_steps == 0 && len <= contact + contactSlack()) {
          const Vec3 nrm = len > 0 ? d / len : Vec3(1, 0, 0);
          if ((m_sys.charges[i].velocity - m_sys.charges[j].velocity) * nrm < 0) return true;
        }
      }
    }
    return false;
  }

  // The postcondition of resolveContacts(): no meaningful overlap is left. A residual sub-s_eps
  // penetration is below the representation of this resolution and is left to the motion; positive gaps
  // are free motion and never contacts.
  bool contactsResolved() const {
    const std::size_t n = m_sys.charges.size();
    const double contact = contactDistance();
    const double eps = resolveEpsilon();
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 d = m_sys.charges[i].position3() - m_sys.charges[j].position3();
        if (d.Length() < contact - eps) return false;
      }
    }
    return true;
  }

  // Hard balls never overlap, and where they meet they collide elastically and without friction
  // (EMF-11):
  //  (a) always put an overlapped pair back to exactly 2R along the line of centres, each ball moving in
  //      inverse proportion to its mass, so their centre of mass stays where the integration put it;
  //  (b) if the pair approaches, either
  //      - a genuine impact: reverse the normal part of the relative velocity. The impulse
  //        J = -2 vn / (1/m1 + 1/m2) along the line of centres keeps momentum and kinetic energy
  //        exactly (restitution 1) and leaves the tangential parts alone;
  //      - a sustained contact (already touching before the step and not closing in then): remove the
  //        normal relative velocity instead of reversing it. The electric force keeps pressing the pair
  //        together; holding the centres at 2R turns that force into the contact force. The step moved
  //        them in by O(h^2), gaining the matching kinetic energy; moving them back and zeroing the
  //        velocity returns the same energy, leaving only O(h^3) per step, so a resting pair does not
  //        leak its energy away over a run.
  // Returns false when the postconditions could not be established; the caller then leaves the state
  // where it was instead of committing a half-resolved contact.
  bool resolveContacts(const MotionVec* state, bool atStart, const std::vector<char>* chordBounced = nullptr,
                       const std::vector<char>* chordDone = nullptr) {
    const std::size_t n = m_sys.charges.size();
    if (n < 2) return true;
    const bool first = atStart && m_steps == 0;
    if (!atStart && contactsResolved()) return true;
    const double contact = contactDistance();
    const double eps = resolveEpsilon();
    // Balls that received a genuine elastic impulse: those the split loop already bounced this step plus
    // any this resolver bounces. A just-impulsed ball may not be mistaken for resting contact, or a
    // transmitted collision (Newton's cradle) would be absorbed as rest. A pair the split loop already
    // resolved is left alone (it has had its impulse) so it cannot be bounced a second time here.
    std::vector<char> bounced(n, 0);
    if (chordBounced) bounced = *chordBounced;
    for (std::size_t pass = 0; pass < kResolverPasses; ++pass) {
      for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
          Charge& a = m_sys.charges[i];
          Charge& b = m_sys.charges[j];
          const Vec3 d = a.position3() - b.position3();
          const double len = d.Length();
          if (chordDone && (*chordDone)[i * n + j]) {
            // Already impulsed at its contact by the split loop. Only keep the hard-ball non-overlap.
            if (len < contact) {
              const Vec3 nrm = len > 0 ? d / len : Vec3(1, 0, 0);
              const double gap = contact - len;
              const double wa = m_invMass[i], wb = m_invMass[j];
              const double share = wa / (wa + wb);
              const Vec3 pa = a.position3() + nrm * (gap * share);
              a.position = Vec2(pa.X, pa.Y);
              a.z = pa.Z;
              const Vec3 pb = b.position3() - nrm * (gap * (1. - share));
              b.position = Vec2(pb.X, pb.Y);
              b.z = pb.Z;
            }
            continue;
          }
          // A start-of-step overlap of any size is cleaned up here (a sub-s_eps landing left by the
          // previous step becomes a proper elastic bounce or rest). After a step only a meaningful
          // overlap is resolved: a positive gap is free motion and the next step locates its contact.
          // On the very first step the radius-proportional touching band also catches a pair already
          // touching (an impact at t = 0).
          // Impulse authorization: a start-of-step overlap (cleanup) or a meaningful post-step overlap.
          // Fresh chord contacts are applied by the split loop before this resolver runs.
          const bool overlap = atStart ? (len < contact) : (len < contact - eps);
          if (!overlap && !(first && len <= contact + contactSlack())) continue;
          const Vec3 nrm = len > 0 ? d / len : Vec3(1, 0, 0);
          const double wa = m_invMass[i], wb = m_invMass[j];
          if (len < contact) {
            const double gap = contact - len;
            const double share = wa / (wa + wb);
            const Vec3 pa = a.position3() + nrm * (gap * share);
            a.position = Vec2(pa.X, pa.Y);
            a.z = pa.Z;
            const Vec3 pb = b.position3() - nrm * (gap * (1. - share));
            b.position = Vec2(pb.X, pb.Y);
            b.z = pb.Z;
          }
          const double vn = (a.velocity - b.velocity) * nrm;
          if (vn < 0) {
            const bool resting = !bounced[i] && !bounced[j] && restingContact(*state, i, j);
            if (resting) {
              const double share = wa / (wa + wb);
              a.velocity -= nrm * (vn * share);
              b.velocity += nrm * (vn * (1. - share));
            } else {
              const double impulse = -2. * vn / (wa + wb);
              a.velocity += nrm * (impulse * wa);
              b.velocity -= nrm * (impulse * wb);
              bounced[i] = bounced[j] = 1;
            }
          }
        }
      }
      if (contactsResolved()) return true;
    }
    return contactsResolved();
  }

  bool stepUpTo(double limit) {
    const bool bounce = m_set.contact == ContactRule::Bounce;
    if (bounce) maybeRebase();  // PassThrough keeps the caller's frame bit for bit
    // A failed step must leave the caller's system exactly as it was, including any change an initial
    // contact resolution would make. Keep the caller's state for every failure path below.
    const MotionVec original = bounce ? pack() : MotionVec();
    if (bounce && needsInitialResolution() && !resolveContacts(&original, true)) {
      unpack(original);  // the initial resolution itself could not be settled
      m_unresolved = true;
      return false;
    }
    const MotionVec y = pack();
    double cap = std::numeric_limits<double>::infinity();
    double taken = 0;
    MotionVec next;
    for (std::size_t attempt = 0;; ++attempt) {
      const double room = std::min(limit, cap);
      next = withSolverFor<MotionVec>(m_set.method, [&](auto& solver) { return stepWith(solver, y, room, taken); });
      if (!(taken > 0)) {
        if (bounce) unpack(original);
        m_unresolved = true;
        return false;
      }
      if (!bounce) break;
      const StepContact touch = contactInStep(y, next);
      if (touch.unrepresentable) {
        // The pair entered contact within this step, but too close to the end for the entry time to be
        // represented. Committing would silently pass the balls through each other.
        unpack(original);
        m_unresolved = true;
        return false;
      }
      if (!touch.inside) break;  // no pair enters a contact during this step
      if (attempt + 1 >= kContactAttempts) {
        // No step small enough to be certified contact-free was found. Never step through a pair:
        // report the failure and leave the state where it was.
        unpack(original);
        m_unresolved = true;
        return false;
      }
      // Land on the contact instead of stepping through it, so the collision happens where the potential
      // is continuous and the bounce itself keeps the energy exactly.
      double smaller = std::min(cap, std::max(touch.fraction, 1e-9) * taken);
      if (!(smaller < cap)) smaller = 0.5 * cap;  // the estimate made no progress; halve
      cap = smaller;
    }
    if (!bounce) {
      unpack(next);
      syncView();
      m_time += taken;
      m_last = taken;
      ++m_steps;
      return true;
    }
    // Fresh contact detection and split on the accepted chord. Nothing is carried from a trial.
    // The landing tolerance follows advance(): relative to the absolute target/current time. A
    // representable remainder below `tiny` is snapped away (the clock still reaches the requested time);
    // this is the documented limit of the relative-time policy for motion far from the internal origin.
    const double timeScale = std::max(std::abs(m_time), std::abs(m_time + taken));
    const double tiny = 4. * std::numeric_limits<double>::epsilon() * timeScale;
    // A dense contact cluster may need one extra tiny step to settle; exhausting the bound reports
    // Unresolved rather than committing a half-resolved state.
    const std::size_t maxSplits = m_sys.charges.size() * m_sys.charges.size() + 1;
    const std::size_t n = m_sys.charges.size();
    MotionVec state = y;
    double remaining = taken;
    std::size_t splits = 0, chunks = 0;
    // Balls that received a genuine impulse from the chord split, and the pairs already resolved there;
    // carried into the resolver below so it neither absorbs a transmitted collision as rest nor bounces
    // an already-resolved pair a second time.
    std::vector<char> bounced(n, 0);
    std::vector<char> chordDone(n * n, 0);
    while (remaining > tiny) {
      if (++chunks > 1000) {
        unpack(original);
        m_unresolved = true;
        return false;
      }
      double chunk = 0;
      MotionVec chunkNext = withSolverFor<MotionVec>(m_set.method, [&](auto& solver) { return stepWith(solver, state, remaining, chunk); });
      if (!(chunk > 0)) {
        unpack(original);
        m_unresolved = true;
        return false;
      }
      const ChordContact cc = chordContact(state, chunkNext);
      if (cc.unrepresentable) {
        unpack(original);
        m_unresolved = true;
        return false;
      }
      if (!cc.any) {
        state = chunkNext;
        remaining -= chunk;
        continue;
      }
      if (++splits > maxSplits) {
        unpack(original);
        m_unresolved = true;
        return false;
      }
      // Integrate exactly to the contact, then apply the impulse there.
      const double contactTime = cc.fraction * chunk;
      MotionVec contactState = state;
      double rem = contactTime;
      std::size_t subs = 0;
      while (rem > tiny) {
        if (++subs > 1000) {
          unpack(original);
          m_unresolved = true;
          return false;
        }
        double t = 0;
        contactState = withSolverFor<MotionVec>(m_set.method, [&](auto& solver) { return stepWith(solver, contactState, rem, t); });
        if (!(t > 0)) {
          unpack(original);
          m_unresolved = true;
          return false;
        }
        rem -= t;
      }
      unpack(contactState);
      for (const std::size_t idx : cc.pairs) {
        const std::size_t i = idx / n, j = idx % n;
        applyImpulse(i, j, state);
        bounced[i] = bounced[j] = 1;
        chordDone[idx] = 1;
      }
      state = pack();
      remaining -= contactTime;
    }
    unpack(state);
    if (!resolveContacts(&y, false, &bounced, &chordDone)) {
      unpack(original);  // no half-resolved state is committed
      m_unresolved = true;
      return false;
    }
    syncView();
    m_time += taken;
    m_last = taken;
    ++m_steps;
    return true;
  }

  ChargeSystem m_sys;   // the state, in the internal (offset-relative) frame
  ChargeSystem m_view;  // the same state in the caller's original frame (positions + m_offset)
  ChargeSystem m_work;  // the copy the forces are evaluated on
  Vec3 m_offset;        // original frame position of the internal origin
  std::vector<double> m_invMass;
  MotionSettings m_set;
  double m_time = 0;
  double m_h = 0;  // adaptive: the step to try next
  double m_last = 0;
  std::size_t m_steps = 0;
  std::size_t m_rejected = 0;
  std::size_t m_rebases = 0;
  bool m_unresolved = false;
};

}  // namespace ef
