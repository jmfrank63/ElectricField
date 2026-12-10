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
//               the balls never overlap. This is what makes a pair of balls stay separate.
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
    m_work = m_sys;
    m_h = m_set.maxStep > 0 ? std::min(m_set.step, m_set.maxStep) : m_set.step;
  }

  const ChargeSystem& system() const { return m_sys; }
  const MotionSettings& settings() const { return m_set; }
  double time() const { return m_time; }
  double lastStep() const { return m_last; }          // the size of the step taken last
  std::size_t steps() const { return m_steps; }       // steps taken
  std::size_t rejected() const { return m_rejected; } // adaptive: trial steps that were too inaccurate and repeated smaller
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
  // A pair counts as touching slightly before the mathematical 2R: a step is found to reach contact by
  // its two ends, so it can land a hair inside. The margin bounds what putting the balls back to 2R
  // costs; the potential and force join Coulomb smoothly at 2R, so this costs a fraction of the energy.
  static constexpr double kContactSlack = 1e-10;  // of the ball radius
  // Shrinking the step onto a contact needs two or three tries. This cap only keeps a pathological
  // pile of balls from hanging the run; an overlap that survives it is put back to 2R as it is.
  static constexpr std::size_t kContactAttempts = 64;

  double contactDistance() const { return 2. * m_sys.radius; }
  double contactSlack() const { return kContactSlack * m_sys.radius; }

  static Vec3 positionOf(const MotionVec& y, std::size_t i) {
    const double* p = &y.v[kPerCharge * i];
    return Vec3(p[0], p[1], p[2]);
  }

  // The earliest moment in a step at which a pair comes closer than contact, as a fraction of the step.
  // The relative path between the step's two ends is taken as straight, which is what the solvers' step
  // size keeps it; the step is shortened to that fraction and tested again. This finds the contact even
  // when a single large step would jump straight through a pair.
  bool contactInStep(const MotionVec& from, const MotionVec& to, double& fraction) const {
    const std::size_t n = m_sys.charges.size();
    fraction = 1.;
    if (n < 2) return false;
    const double reach = contactDistance() - contactSlack();
    const double reach2 = reach * reach;
    bool found = false;
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 r0 = positionOf(from, i) - positionOf(from, j);
        const Vec3 r1 = positionOf(to, i) - positionOf(to, j);
        const Vec3 dr = r1 - r0;
        const double a = dr * dr;
        const double b = r0 * dr;
        // Closest point of the relative segment r0 + s dr, s in [0, 1].
        const double sClosest = a > 0 ? std::clamp(-b / a, 0., 1.) : 0.;
        const Vec3 closest = r0 + dr * sClosest;
        if (closest * closest >= reach2) continue;
        // First crossing of |r| = reach, from the outside.
        double s = 0.;
        if (a > 0) {
          const double disc = b * b - a * (r0 * r0 - reach2);
          if (disc >= 0) s = std::clamp((-b - std::sqrt(disc)) / a, 0., 1.);
        }
        fraction = std::min(fraction, s);
        found = true;
      }
    }
    return found;
  }

  // True while any pair is meaningfully overlapped, or touches while still approaching: the resolution
  // below repeats until this is false (or the caller's n^2 cap stops a pathological pile).
  bool needsResolution() const {
    const std::size_t n = m_sys.charges.size();
    const double contact = contactDistance();
    const double slack = contactSlack();
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        const Vec3 d = m_sys.charges[i].position3() - m_sys.charges[j].position3();
        const double len = d.Length();
        if (len < contact - slack) return true;
        if (len <= contact + slack) {
          const Vec3 nrm = len > 0 ? d / len : Vec3(1, 0, 0);
          if ((m_sys.charges[i].velocity - m_sys.charges[j].velocity) * nrm < 0) return true;
        }
      }
    }
    return false;
  }

  // Hard balls never overlap, and where they meet they collide elastically and without friction (EMF-11):
  //  (a) put the two centres exactly 2R apart along the line of centres, each ball moving in inverse
  //      proportion to its mass, so their centre of mass stays where the integration put it;
  //  (b) if the pair still approaches, reverse the normal part of its relative velocity. The impulse
  //      J = -2 vn / (1/m1 + 1/m2) along the line of centres keeps momentum and kinetic energy exactly
  //      (restitution 1) and leaves the tangential parts alone.
  // The position correction of (a) is what changes the angular momentum about the origin, and only by
  // the tiny penetration the step overshot with, which shrinks with the step onto the contact.
  void resolveContacts() {
    const std::size_t n = m_sys.charges.size();
    if (n < 2 || !needsResolution()) return;
    const double contact = contactDistance();
    const double slack = contactSlack();
    const std::size_t passes = n * n + 1;
    for (std::size_t pass = 0; pass < passes; ++pass) {
      for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
          Charge& a = m_sys.charges[i];
          Charge& b = m_sys.charges[j];
          const Vec3 d = a.position3() - b.position3();
          const double len = d.Length();
          if (len > contact + slack) continue;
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
            const double impulse = -2. * vn / (wa + wb);
            a.velocity += nrm * (impulse * wa);
            b.velocity -= nrm * (impulse * wb);
          }
        }
      }
      if (!needsResolution()) break;
    }
  }

  bool stepUpTo(double limit) {
    const bool bounce = m_set.contact == ContactRule::Bounce;
    if (bounce) resolveContacts();  // a pair that already touches (an initial state) meets before the step
    const MotionVec y = pack();
    double cap = std::numeric_limits<double>::infinity();
    double taken = 0;
    MotionVec next;
    for (std::size_t attempt = 0;; ++attempt) {
      const double room = std::min(limit, cap);
      next = withSolverFor<MotionVec>(m_set.method, [&](auto& solver) { return stepWith(solver, y, room, taken); });
      if (!(taken > 0)) return false;
      if (!bounce) break;
      double fraction = 1.;
      if (!contactInStep(y, next, fraction)) break;  // no pair comes within contact during this step
      if (attempt + 1 >= kContactAttempts) break;    // stop shrinking; the resolution below still separates
      // Land on the contact instead of stepping through it, so the collision happens where the potential
      // is continuous and the bounce itself keeps the energy exactly.
      cap = std::min(cap, std::max(fraction, 1e-9) * taken);
    }
    unpack(next);
    m_time += taken;
    m_last = taken;
    ++m_steps;
    if (bounce) resolveContacts();  // the step lands on (or a hair inside) the contact
    return true;
  }

  ChargeSystem m_sys;   // the state
  ChargeSystem m_work;  // the copy the forces are evaluated on
  std::vector<double> m_invMass;
  MotionSettings m_set;
  double m_time = 0;
  double m_h = 0;  // adaptive: the step to try next
  double m_last = 0;
  std::size_t m_steps = 0;
  std::size_t m_rejected = 0;
  bool m_unresolved = false;
};

}  // namespace ef
