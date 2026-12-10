// Motion of charges under their electric forces (ef/motion.hpp, tracker EMF-10).
#include "doctest/doctest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include "ef/charge_system.hpp"
#include "ef/forces.hpp"
#include "ef/math.hpp"
#include "ef/method.hpp"
#include "ef/motion.hpp"

using namespace ef;

namespace {

Charge body(int q, const Vec3& at, const Vec3& v, double mass = 1) {
  Charge c;
  c.charge = q;
  c.position = Vec2(at.X, at.Y);
  c.z = at.Z;
  c.velocity = v;
  c.mass = mass;
  return c;
}

// Two opposite unit charges of mass 1, a distance 2 apart, circling the point between them. The force
// on each is 1/4, so each needs the speed 1/2 on its circle of radius 1. One turn takes 4 pi. They are
// balls of radius 0.25 that never touch on this path, so the force is exactly Coulomb's and the textbook
// numbers apply.
const double kTurn = 4. * kPi;
ChargeSystem circlingPair() {
  ChargeSystem s;
  s.radius = 0.25;
  s.charges.push_back(body(+1, Vec3(1, 0, 0), Vec3(0, 0.5, 0)));
  s.charges.push_back(body(-1, Vec3(-1, 0, 0), Vec3(0, -0.5, 0)));
  return s;
}

double distance(const ChargeSystem& s, std::size_t i, std::size_t j) {
  return (s.charges[i].position3() - s.charges[j].position3()).Length();
}

// Step until the pair's normal relative velocity turns from approaching to separating: the step in which
// the two balls met. Reports the velocities on either side of that step and the normal of the contact.
struct Bounce {
  bool found = false;
  Vec3 normal;
  Vec3 before[2];
  Vec3 after[2];
};

Bounce stepToBounce(Motion& m, std::size_t maxSteps = 100000) {
  Bounce b;
  for (std::size_t i = 0; i < maxSteps; ++i) {
    const Vec3 x0 = m.system().charges[0].position3();
    const Vec3 x1 = m.system().charges[1].position3();
    if (x0 == x1) return b;
    const Vec3 n = (x0 - x1).Normalize();
    const Vec3 before[2] = {m.system().charges[0].velocity, m.system().charges[1].velocity};
    if ((before[0] - before[1]) * n >= 0) return b;  // not approaching
    if (!m.step()) return b;
    const Vec3 y0 = m.system().charges[0].position3();
    const Vec3 y1 = m.system().charges[1].position3();
    if (y0 == y1) return b;
    const Vec3 after[2] = {m.system().charges[0].velocity, m.system().charges[1].velocity};
    const Vec3 nAfter = (y0 - y1).Normalize();
    if ((after[0] - after[1]) * nAfter > 0) {
      b.found = true;
      b.normal = nAfter;
      b.before[0] = before[0];
      b.before[1] = before[1];
      b.after[0] = after[0];
      b.after[1] = after[1];
      return b;
    }
  }
  return b;
}
}  // namespace

TEST_CASE("motion: the state value treats an empty value as zero") {
  MotionVec a = MotionVec::zeros(3);
  a.v = {1, 2, 3};
  const MotionVec zero(0.0);
  CHECK((a + zero).v == a.v);
  CHECK((zero + a).v == a.v);
  CHECK((a - zero).v == a.v);
  CHECK((zero - a).v == std::vector<double>{-1, -2, -3});
  CHECK((2. * a).v == std::vector<double>{2, 4, 6});
  CHECK((a * 0.5).v == std::vector<double>{0.5, 1, 1.5});
  CHECK((zero * 3.).v.empty());
  CHECK(magnitude(a) == 3.);
  CHECK(magnitude(zero) == 0.);
}

TEST_CASE("motion: a single charge moves in a straight line at constant speed, with every method") {
  for (const MethodInfo& mi : kMethods) {
    CAPTURE(mi.name);
    ChargeSystem s;
    s.charges.push_back(body(1, Vec3(1, 2, 3), Vec3(0.5, -0.25, 2)));
    MotionSettings set;
    set.method = mi.method;
    set.step = 0.01;
    Motion m(s, set);
    CHECK(m.advance(3.) == MotionStop::Reached);
    CHECK(m.time() == 3.);
    const Charge& c = m.system().charges[0];
    CHECK(c.position.X == doctest::Approx(2.5).epsilon(1e-12));
    CHECK(c.position.Y == doctest::Approx(1.25).epsilon(1e-12));
    CHECK(c.z == doctest::Approx(9.).epsilon(1e-12));
    CHECK(c.velocity == Vec3(0.5, -0.25, 2));
  }
}

TEST_CASE("motion: an empty system and a system at rest with one charge stay as they are") {
  Motion empty{ChargeSystem()};
  CHECK(empty.advance(1.) == MotionStop::Reached);
  CHECK(empty.time() == 1.);

  ChargeSystem s;
  s.charges.push_back(body(-2, Vec3(1, 1, 0), Vec3()));
  Motion one(s);
  CHECK(one.advance(5.) == MotionStop::Reached);
  CHECK(one.system().charges[0].position3() == Vec3(1, 1, 0));
}

TEST_CASE("motion: two opposite charges circle each other on a closed path for 1,000 turns without drifting") {
  MotionSettings set;
  set.method = Method::AdaptiveCashKarp;
  set.tolerance = 1e-12;
  Motion m(circlingPair(), set);
  const MotionTotals start = totals(m.system());
  CHECK(start.energy() == doctest::Approx(-0.25));  // kinetic 1/4, potential -1/2
  CHECK(start.angularMomentum.Z == doctest::Approx(1.));

  double worstClosure = 0, worstRadius = 0;
  for (int turn = 1; turn <= 1000; ++turn) {
    REQUIRE(m.advance(kTurn) == MotionStop::Reached);
    const Vec3 a = m.system().charges[0].position3();
    worstClosure = std::max(worstClosure, (a - Vec3(1, 0, 0)).Length());
    worstRadius = std::max(worstRadius, std::abs(a.Length() - 1.));
  }
  const MotionTotals end = totals(m.system());
  const double energyDrift = std::abs(end.energy() - start.energy()) / std::abs(start.energy());
  MESSAGE("1,000 turns, " << m.steps() << " steps (" << m.rejected() << " repeated): worst distance from the start point after a whole turn "
                          << worstClosure << ", worst radius error " << worstRadius << ", energy drift " << energyDrift);
  CHECK(m.time() == doctest::Approx(1000. * kTurn).epsilon(1e-14));
  CHECK(worstRadius < 1e-6);    // the circle keeps its size
  CHECK(worstClosure < 1e-3);   // and after every whole turn the charge is back where it started
  CHECK(energyDrift < 1e-7);
  CHECK(end.momentum.Length() < 1e-12);
  CHECK(end.angularMomentum.Z == doctest::Approx(1.).epsilon(1e-7));
  CHECK(end.centreOfMass.Length() < 1e-9);
  // The motion stays in its plane exactly.
  CHECK(m.system().charges[0].z == 0.);
  CHECK(m.system().charges[1].velocity.Z == 0.);
}

TEST_CASE("motion: energy, momentum and angular momentum stay constant for three balls that pass through each other") {
  ChargeSystem s;
  s.radius = 0.6;
  s.charges.push_back(body(+1, Vec3(-2, 0.3, 0), Vec3(0.4, 0, 0.1), 1));
  s.charges.push_back(body(-1, Vec3(2, -0.2, 0.5), Vec3(-0.3, 0.1, 0), 2));
  s.charges.push_back(body(+1, Vec3(0, 1.5, -0.4), Vec3(0, -0.2, 0), 3));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.contact = ContactRule::PassThrough;  // the overlap force lets them through (the older behaviour)
  Motion m(s, set);
  const MotionTotals start = totals(m.system());

  double closest = 1e9, worstEnergy = 0, worstMomentum = 0, worstAngular = 0;
  for (int i = 0; i < 400; ++i) {
    REQUIRE(m.advance(0.1) == MotionStop::Reached);
    const MotionTotals t = totals(m.system());
    worstEnergy = std::max(worstEnergy, std::abs(t.energy() - start.energy()));
    worstMomentum = std::max(worstMomentum, (t.momentum - start.momentum).Length());
    worstAngular = std::max(worstAngular, (t.angularMomentum - start.angularMomentum).Length());
    for (std::size_t a = 0; a < 3; ++a)
      for (std::size_t b = a + 1; b < 3; ++b) closest = std::min(closest, distance(m.system(), a, b));
  }
  MESSAGE("three balls for 40 time units, " << m.steps() << " steps: closest centres " << closest << " (balls touch at " << 2 * s.radius
                                            << "), energy error " << worstEnergy << ", momentum error " << worstMomentum
                                            << ", angular momentum error " << worstAngular);
  CHECK(closest < 2 * s.radius);  // the overlap force was really in play
  CHECK(worstEnergy < 1e-7);
  CHECK(worstMomentum < 1e-10);
  CHECK(worstAngular < 1e-7);
  // The centre of mass moves in a straight line at momentum / mass.
  const MotionTotals end = totals(m.system());
  const Vec3 expected = start.centreOfMass + start.momentum * (m.time() / start.mass);
  CHECK((end.centreOfMass - expected).Length() < 1e-9);
}

TEST_CASE("motion: the step shrinks when two charges come close") {
  // The circling pair with a fifth of the speed: a long narrow path that takes the two from a distance
  // of 2 down to 0.0408 and back (energy -0.49 and angular momentum 0.2 for the pair). The balls are small
  // enough (radius 0.01) not to touch even there.
  ChargeSystem s;
  s.radius = 0.01;
  s.charges.push_back(body(+1, Vec3(1, 0, 0), Vec3(0, 0.1, 0)));
  s.charges.push_back(body(-1, Vec3(-1, 0, 0), Vec3(0, -0.1, 0)));
  MotionSettings set;
  set.tolerance = 1e-10;
  Motion m(s, set);
  const double energy = totals(m.system()).energy();

  double closest = 1e9, stepAtClosest = 0, farthest = 0, stepAtFarthest = 0;
  while (m.time() < 20.) {  // more than three round trips
    m.step();
    const double d = distance(m.system(), 0, 1);
    if (d < closest) closest = d, stepAtClosest = m.lastStep();
    if (m.time() > 1. && d > farthest) farthest = d, stepAtFarthest = m.lastStep();
  }
  MESSAGE("narrow path: closest " << closest << " with step " << stepAtClosest << ", farthest " << farthest << " with step "
                                  << stepAtFarthest << ", " << m.steps() << " steps, " << m.rejected() << " repeated");
  CHECK(closest == doctest::Approx(0.0408).epsilon(0.02));
  CHECK(farthest == doctest::Approx(2.).epsilon(1e-3));
  CHECK(stepAtClosest < 0.01 * stepAtFarthest);
  CHECK(std::abs(totals(m.system()).energy() - energy) < 1e-7);
}

TEST_CASE("motion: balls bounce elastically, head-on equal masses exchange their velocities") {
  CHECK(MotionSettings{}.contact == ContactRule::Bounce);  // the decided default (EMF-11)
  for (const MethodInfo& mi : kMethods) {
    CAPTURE(mi.name);
    // No charge: the smooth force is off, so the exchange at the contact can be checked without the
    // impulse the electric field adds over the step. The charged case is the attracting pair below.
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(-4, 0, 0), Vec3(1, 0, 0)));
    s.charges.push_back(body(0, Vec3(4, 0, 0), Vec3(-1, 0, 0)));
    MotionSettings set;
    set.method = mi.method;
    set.step = 0.02;
    set.tolerance = 1e-8;
    set.maxStep = 0.05;
    Motion m(s, set);
    const MotionTotals start = totals(m.system());

    const Bounce b = stepToBounce(m);
    REQUIRE(b.found);
    // Head-on and equal masses: the normal velocities are exchanged, everything else stays.
    CHECK(b.after[0].X == doctest::Approx(b.before[1].X).epsilon(1e-12));
    CHECK(b.after[1].X == doctest::Approx(b.before[0].X).epsilon(1e-12));
    CHECK(b.after[0].Y == 0.);
    CHECK(b.after[1].Z == 0.);
    CHECK(distance(m.system(), 0, 1) >= 2. - 1e-8);  // hard balls, never closer than contact
    const MotionTotals end = totals(m.system());
    CHECK((end.momentum - start.momentum).Length() < 1e-12);
    CHECK(std::abs(end.energy() - start.energy()) < 1e-12);
  }
}

TEST_CASE("motion: unequal masses follow the 1-D elastic collision formulas") {
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-4, 0, 0), Vec3(1, 0, 0), 1));
  s.charges.push_back(body(0, Vec3(4, 0, 0), Vec3(-1, 0, 0), 3));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.05;
  Motion m(s, set);
  const MotionTotals start = totals(m.system());

  const Bounce b = stepToBounce(m);
  REQUIRE(b.found);
  const double u1 = b.before[0].X, u2 = b.before[1].X;
  const double m1 = 1., m2 = 3.;
  const double v1 = ((m1 - m2) * u1 + 2. * m2 * u2) / (m1 + m2);
  const double v2 = ((m2 - m1) * u2 + 2. * m1 * u1) / (m1 + m2);
  MESSAGE("before " << u1 << ", " << u2 << "; after " << b.after[0].X << ", " << b.after[1].X << " (formulas "
                    << v1 << ", " << v2 << ")");
  CHECK(b.after[0].X == doctest::Approx(v1).epsilon(1e-12));
  CHECK(b.after[1].X == doctest::Approx(v2).epsilon(1e-12));
  const MotionTotals end = totals(m.system());
  CHECK((end.momentum - start.momentum).Length() < 1e-12);
  CHECK(std::abs(end.energy() - start.energy()) < 1e-12);
}

TEST_CASE("motion: a glancing bounce keeps the tangential velocity and the angular momentum") {
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-4, 1, 0), Vec3(1, 0, 0)));  // passes at distance 1 from the other
  s.charges.push_back(body(0, Vec3(4, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.02;
  Motion m(s, set);
  const MotionTotals start = totals(m.system());

  const Bounce b = stepToBounce(m);
  REQUIRE(b.found);
  const Vec3 n = b.normal;
  // Every velocity changed only along the line of centres...
  for (int i = 0; i < 2; ++i) CHECK(cross(b.after[i] - b.before[i], n).Length() < 1e-10);
  // ...so the tangential part of the relative velocity is untouched.
  const Vec3 relBefore = b.before[0] - b.before[1];
  const Vec3 relAfter = b.after[0] - b.after[1];
  CHECK(((relAfter - n * (relAfter * n)) - (relBefore - n * (relBefore * n))).Length() < 1e-10);
  // The impulse is central, so the angular momentum about the origin is kept.
  const MotionTotals end = totals(m.system());
  CHECK((end.angularMomentum - start.angularMomentum).Length() < 1e-8);
  CHECK((end.momentum - start.momentum).Length() < 1e-12);
  CHECK(std::abs(end.energy() - start.energy()) < 1e-12);
  CHECK(distance(m.system(), 0, 1) >= 2. - 1e-8);
}

TEST_CASE("motion: an attracting pair bounces at contact and keeps its energy") {
  // Two opposite unit charges released at rest 4 apart: potential -1/4. They fall together, meet at
  // distance 2 (potential -1/2, so 1/4 of energy of motion), bounce and return to rest 4 apart.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-2, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(2, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.02;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  CHECK(energy0 == doctest::Approx(-0.25));

  double worstEnergy = 0, closest = 1e9;
  int bounces = 0;
  bool approaching = true;
  while (bounces < 3 && m.steps() < 200000) {
    REQUIRE(m.step());
    closest = std::min(closest, distance(m.system(), 0, 1));
    worstEnergy = std::max(worstEnergy, std::abs(totals(m.system()).energy() - energy0));
    // The centres stay in x order, so v0.X > v1.X means the pair is closing in.
    const bool nowApproaching = (m.system().charges[0].velocity - m.system().charges[1].velocity).X > 0;
    if (approaching && !nowApproaching) ++bounces;
    approaching = nowApproaching;
  }
  MESSAGE("attracting pair: " << bounces << " bounces in " << m.time() << " time units (" << m.steps()
                              << " steps), closest centres " << closest << ", energy error " << worstEnergy);
  CHECK(bounces == 3);
  CHECK(closest >= 2. - 1e-8);  // the balls never rest below contact
  CHECK(worstEnergy < 1e-8);
  CHECK(m.steps() < 200000);    // and the contact resolution does not hang
}

TEST_CASE("motion: PassThrough keeps the old overlap behaviour, Bounce does not") {
  const double duration = 10.;
  const auto run = [&](ContactRule rule) {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(+1, Vec3(-2, 0, 0), Vec3()));
    s.charges.push_back(body(-1, Vec3(2, 0, 0), Vec3()));
    MotionSettings set;
    set.tolerance = 1e-10;
    set.maxStep = 0.02;
    set.contact = rule;
    Motion m(s, set);
    double closest = 1e9;
    bool ok = true;
    while (ok && m.time() < duration) {
      ok = m.step();
      if (ok) closest = std::min(closest, distance(m.system(), 0, 1));
    }
    return std::array<double, 3>{ok ? 1. : 0., closest, m.system().charges[0].position.X};
  };
  const std::array<double, 3> through = run(ContactRule::PassThrough);
  const std::array<double, 3> bounce = run(ContactRule::Bounce);
  MESSAGE("PassThrough: closest " << through[1] << ", x0 " << through[2] << "; Bounce: closest " << bounce[1]
                                  << ", x0 " << bounce[2]);
  CHECK(through[0] == 1.);
  CHECK(bounce[0] == 1.);
  CHECK(through[1] < 0.5);            // they fall through each other and overlap deeply
  CHECK(bounce[1] >= 2. - 1e-8);      // hard balls never come closer than contact
  CHECK(std::abs(through[2] - bounce[2]) > 1e-3);  // the two rules follow different paths
}

TEST_CASE("motion: a three-ball cascade resolves and keeps momentum and energy") {
  // A hits B while B and C already touch. All three are neutral, so the cascade is exact: A stops, B
  // passes the blow on to C, and the energy of motion (1/2) and momentum (1) travel with C.
  ChargeSystem s;
  s.radius = 0.5;
  s.charges.push_back(body(0, Vec3(-2, 0, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(0, Vec3(0, 0, 0), Vec3()));
  s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3()));  // touches the middle ball: centres 1 apart, 2R = 1
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.02;
  Motion m(s, set);
  const MotionTotals start = totals(m.system());
  CHECK(start.momentum.X == 1.);
  CHECK(start.energy() == doctest::Approx(0.5));

  double closest = 1e9, worstEnergy = 0;
  while (m.time() < 8.) {
    REQUIRE(m.step());
    for (std::size_t a = 0; a < 3; ++a)
      for (std::size_t b = a + 1; b < 3; ++b) closest = std::min(closest, distance(m.system(), a, b));
    worstEnergy = std::max(worstEnergy, std::abs(totals(m.system()).energy() - start.energy()));
  }
  const MotionTotals end = totals(m.system());
  MESSAGE("cascade: " << m.steps() << " steps, closest centres " << closest << ", energy error " << worstEnergy
                      << ", velocities " << m.system().charges[0].velocity.X << ", " << m.system().charges[1].velocity.X
                      << ", " << m.system().charges[2].velocity.X);
  CHECK(m.steps() < 200000);
  CHECK((end.momentum - start.momentum).Length() < 1e-12);
  CHECK(worstEnergy < 1e-12);
  CHECK(closest >= 2. * s.radius - 1e-8);
  CHECK(m.system().charges[2].velocity.X == doctest::Approx(1.).epsilon(1e-12));
  CHECK(m.system().charges[0].velocity.X == doctest::Approx(0.).epsilon(1e-12));
  CHECK(m.system().charges[1].velocity.X == doctest::Approx(0.).epsilon(1e-12));
}

TEST_CASE("motion: contact is found at first touch when the balls are tiny compared with the step") {
  // The relative chord of one step is 2 long while the balls are 1e-9. A quadratic written as
  // b^2 - a (r^2 - R^2) loses the contact term there and would put the contact at coincidence, so the
  // pair would end up on the other side without ever bouncing.
  ChargeSystem s;
  s.radius = 1e-9;
  s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(-1, 0, 0)));
  MotionSettings set;
  set.step = 1.;
  set.maxStep = 1.;
  set.tolerance = 1e-9;
  Motion m(s, set);
  REQUIRE(m.step());
  MESSAGE("tiny balls after one step: x = " << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X
                                           << ", v = " << m.system().charges[0].velocity.X << ", "
                                           << m.system().charges[1].velocity.X);
  CHECK(m.system().charges[0].position.X < 0.);  // still on their own sides: not passed through
  CHECK(m.system().charges[1].position.X > 0.);
  CHECK(m.system().charges[0].velocity.X == doctest::Approx(-1.).epsilon(1e-12));  // and bounced
  CHECK(m.system().charges[1].velocity.X == doctest::Approx(1.).epsilon(1e-12));
  CHECK(distance(m.system(), 0, 1) >= 2e-9 * (1. - 1e-9));
}

TEST_CASE("motion: a pair pressed together rests at contact instead of micro-bouncing") {
  // Two opposite unit charges just touching and at rest: the electric force keeps pressing them together,
  // but hard balls cannot move in. Resting-contact handling holds them at 2R instead of turning every
  // step's tiny forced approach into an elastic micro-impact (which used to hit the step limit almost at
  // once). The energy removed by the projection is bounded and small.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.02;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  CHECK(energy0 == doctest::Approx(-0.5));
  REQUIRE(m.advance(1., 100000) == MotionStop::Reached);
  const double drift = std::abs(totals(m.system()).energy() - energy0);
  MESSAGE("resting pair for 1 time unit: " << m.steps() << " steps, distance " << distance(m.system(), 0, 1)
                                           << ", energy drift " << drift);
  CHECK(m.steps() < 1000);                                          // bounded progress, no micro-impacts
  CHECK(distance(m.system(), 0, 1) >= 2. - 1e-9);                   // held at contact
  CHECK(m.system().charges[0].velocity.Length() < 1e-9);            // and at rest
  CHECK(m.system().charges[1].velocity.Length() < 1e-9);
  CHECK(drift < 1e-6);                                              // bounded energy loss
}

TEST_CASE("motion: a slightly overlapped stationary pair is pushed back out to contact") {
  // Nothing approaches this neutral pair and the overlap is only 5e-11, but hard balls may not rest
  // inside each other: separation is a position correction, independent of impulse eligibility.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-1. + 2.5e-11, 0, 0), Vec3()));
  s.charges.push_back(body(0, Vec3(1. - 2.5e-11, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  Motion m(s, set);
  const double com = totals(m.system()).centreOfMass.X;
  REQUIRE(m.step());
  CHECK(distance(m.system(), 0, 1) == doctest::Approx(2.).epsilon(1e-12));
  CHECK(totals(m.system()).centreOfMass.X == doctest::Approx(com).epsilon(1e-12));
}

TEST_CASE("motion: separating overlapped balls share the correction by inverse mass") {
  // Balls of mass 1 and 4 overlap by 1: the light one must move 4/5 of the gap and the heavy one 1/5,
  // so the centre of mass stays put.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-0.5, 0, 0), Vec3(), 1));
  s.charges.push_back(body(0, Vec3(0.5, 0, 0), Vec3(), 4));
  MotionSettings set;
  set.tolerance = 1e-10;
  Motion m(s, set);
  const double com = totals(m.system()).centreOfMass.X;
  REQUIRE(m.step());
  MESSAGE("position correction shares: x = " << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
  CHECK(m.system().charges[0].position.X == doctest::Approx(-1.3).epsilon(1e-12));
  CHECK(m.system().charges[1].position.X == doctest::Approx(0.7).epsilon(1e-12));
  CHECK(totals(m.system()).centreOfMass.X == doctest::Approx(com).epsilon(1e-12));
}

TEST_CASE("motion: an unresolved unequal-mass pile is reported, never silently committed") {
  // Two heavy balls close in on a light one that is already touching both. Pairwise resolution can rattle
  // this pile; if it cannot establish its postconditions, the step must fail honestly instead of
  // advancing with a contact still rapidly approaching (the old code returned with min distance
  // 1.999999999995268 and the light ball at about -76).
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-2, 0, 0), Vec3(1, 0, 0), 10000));
  s.charges.push_back(body(0, Vec3(0, 0, 0), Vec3(), 1));
  s.charges.push_back(body(0, Vec3(2, 0, 0), Vec3(-1, 0, 0), 10000));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.step = 1e-3;
  set.maxStep = 0.02;
  Motion m(s, set);
  const bool stepped = m.step();
  const MotionTotals after = totals(m.system());
  MESSAGE("unequal-mass pile: stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time()
                                        << ", velocities " << m.system().charges[0].velocity.X << ", "
                                        << m.system().charges[1].velocity.X << ", " << m.system().charges[2].velocity.X
                                        << ", momentum " << after.momentum.X << ", energy " << after.energy());
  const bool honest = stepped || m.unresolved();
  CHECK(honest);  // one or the other, never a silent success
  if (!stepped) {
    CHECK(m.unresolved());
    CHECK(m.time() == 0.);
  } else {
    // A committed step must satisfy the resolver's postconditions and keep the totals.
    CHECK(after.energy() == doctest::Approx(10000.).epsilon(1e-12));
    CHECK(std::abs(after.momentum.X) < 1e-6);
    for (std::size_t a = 0; a < 3; ++a)
      for (std::size_t b = a + 1; b < 3; ++b) {
        const Vec3 d = m.system().charges[a].position3() - m.system().charges[b].position3();
        const double len = d.Length();
        CHECK(len >= 2. - 1e-8);
        if (len <= 2. + 1e-6) {
          const Vec3 nrm = d / len;
          const double vn = (m.system().charges[a].velocity - m.system().charges[b].velocity) * nrm;
          CHECK(vn >= -1e-6 * (1. + m.system().charges[a].velocity.Length() + m.system().charges[b].velocity.Length()));
        }
      }
  }
}

TEST_CASE("motion: an entry time below double precision is reported, not stepped through") {
  // Radius 1e-20: the balls meet within the step, but the entry time (1 - 1e-20 of the step) is not
  // representable: it rounds to the step's end. Committing would leave them on the other side without a
  // bounce, so the step must report Unresolved and change nothing.
  ChargeSystem s;
  s.radius = 1e-20;
  s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(-1, 0, 0)));
  MotionSettings set;
  set.step = 1.;
  set.maxStep = 1.;
  Motion m(s, set);
  const bool stepped = m.step();
  MESSAGE("1e-20 contact: stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time() << ", x = "
                                     << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
  CHECK_FALSE(stepped);
  CHECK(m.unresolved());
  CHECK(m.time() == 0.);
  CHECK(m.system().charges[0].position.X == -1.);
  CHECK(m.system().charges[1].position.X == 1.);
}

TEST_CASE("motion: a separating pair that re-impacts within a step keeps its collision energy") {
  // Touching balls moving apart at 0.001 each are pulled back by their attraction and genuinely hit
  // again inside the same step. That is an impact with 1e-6 of collision energy, not resting contact:
  // its energy must survive (the old sustained-contact path zeroed both velocities).
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3(-0.001, 0, 0)));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3(0.001, 0, 0)));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.step = 0.02;
  set.maxStep = 0.02;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  CHECK(energy0 == doctest::Approx(-0.5 + 1e-6).epsilon(1e-12));
  double fastestSeen = 0;
  while (m.time() < 0.02) {
    REQUIRE(m.step());
    fastestSeen = std::max(fastestSeen, fastest(m.system()));
  }
  const double energy = totals(m.system()).energy();
  MESSAGE("re-impacting pair: " << m.steps() << " steps, energy " << energy << " (was " << energy0 << "), fastest "
                                << fastestSeen << ", velocities " << m.system().charges[0].velocity.X << ", "
                                << m.system().charges[1].velocity.X);
  CHECK(std::abs(energy - energy0) < 1e-9);  // the 1e-6 collision energy is still there
  CHECK(fastestSeen > 5e-4);                // and the pair is not permanently captured at rest
}

TEST_CASE("motion: a failed step leaves the caller's system exactly as it was") {
  // The initial overlap is resolved before the step; the step itself then fails (the tolerance is far
  // below what any step can reach). The failed step must roll back that initial resolution too, not leave
  // the separated centres behind.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-0.5, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(0.5, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-30;
  set.minStep = 0.001;
  Motion m(s, set);
  const bool stepped = m.step();
  MESSAGE("failed step: stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time() << ", x = "
                                  << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
  CHECK_FALSE(stepped);
  CHECK(m.unresolved());
  CHECK(m.time() == 0.);
  CHECK(m.system().charges[0].position3() == Vec3(-0.5, 0, 0));
  CHECK(m.system().charges[1].position3() == Vec3(0.5, 0, 0));
}

TEST_CASE("motion: steps that do not reach contact are never failed by the contact guards") {
  // (a) Tiny balls receding: master steps them; the coordinate-resolution guard must not fire on a
  //     contact the step never reaches.
  {
    ChargeSystem s;
    s.radius = 1e-20;
    s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(-1, 0, 0)));
    s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(1, 0, 0)));
    MotionSettings set;
    set.step = 1.;
    set.maxStep = 1.;
    Motion m(s, set);
    REQUIRE(m.step());
    CHECK(m.time() == 1.);
    CHECK(m.system().charges[0].position.X == doctest::Approx(-2.).epsilon(1e-12));
    CHECK(m.system().charges[1].position.X == doctest::Approx(2.).epsilon(1e-12));
    MESSAGE("tiny receding: time " << m.time() << ", x = " << m.system().charges[0].position.X << ", "
                                   << m.system().charges[1].position.X);
  }
  // (b) Tiny balls approaching, but still almost two units apart when the step ends: no contact yet.
  {
    ChargeSystem s;
    s.radius = 1e-20;
    s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(0.01, 0, 0)));
    s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(-0.01, 0, 0)));
    MotionSettings set;
    set.step = 1.;
    set.maxStep = 1.;
    Motion m(s, set);
    REQUIRE(m.step());
    CHECK(distance(m.system(), 0, 1) == doctest::Approx(1.98).epsilon(1e-12));
    MESSAGE("tiny approaching, no contact yet: distance " << distance(m.system(), 0, 1));
  }
  // (c) Ordinary balls translated far from the origin and moving apart: a contact distance of 2 is far
  //     below the coordinate ulp there, but this step does not reach contact, so it must succeed.
  {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(1e15 - 10, 0, 0), Vec3(-1, 0, 0)));
    s.charges.push_back(body(0, Vec3(1e15 + 10, 0, 0), Vec3(1, 0, 0)));
    MotionSettings set;
    set.step = 1.;
    set.maxStep = 1.;
    Motion m(s, set);
    REQUIRE(m.step());
    CHECK(m.time() == 1.);
    CHECK(distance(m.system(), 0, 1) == doctest::Approx(22.).epsilon(1e-12));
    MESSAGE("translated receding: time " << m.time() << ", distance " << distance(m.system(), 0, 1));
  }
}

TEST_CASE("motion: a sub-resolution receding contact rests instead of thrashing") {
  // Just above the old velocity threshold the pair cannot leave contact by a representable amount: the
  // attraction turns it around inside the resolution. That is resting contact, not an impact to locate,
  // and must make normal-sized progress (the old path hit the step limit).
  const double speeds[] = {5.01e-13, 1e-11};
  for (const double v : speeds) {
    CAPTURE(v);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3(-v, 0, 0)));
    s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3(v, 0, 0)));
    MotionSettings set;
    set.tolerance = 1e-10;
    set.step = 0.02;
    set.maxStep = 0.02;
    Motion m(s, set);
    const MotionStop stop = m.advance(0.02, 100000);
    MESSAGE("outward " << v << ": stop " << static_cast<int>(stop) << ", steps " << m.steps() << ", time " << m.time()
                       << ", distance " << distance(m.system(), 0, 1));
    CHECK(stop != MotionStop::StepLimit);  // never 100,000 micro-steps of thrash
    CHECK(m.steps() < 1000);
    if (stop == MotionStop::Reached) CHECK(m.time() == doctest::Approx(0.02).epsilon(1e-12));
  }
}

TEST_CASE("motion: a near-end in-and-out crossing is reported, never tunnelled") {
  // A step just over the contact time lets the pair enter and leave contact within the last few ulps of
  // the step. The endpoint is then outside contact again, but that alone cannot certify "no contact":
  // the chord's closest approach is still inside the step, so the entry time is not representable.
  const double steps[] = {1., std::nextafter(1., 2.), 1. + 1e-15, 1. + 1e-14};
  for (const double h : steps) {
    CAPTURE(h);
    ChargeSystem s;
    s.radius = 1e-20;
    s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(1, 0, 0)));
    s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(-1, 0, 0)));
    MotionSettings set;
    set.step = h;
    set.maxStep = h;
    Motion m(s, set);
    const bool stepped = m.step();
    MESSAGE("step " << h << ": stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time()
                    << ", x = " << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
    CHECK_FALSE(stepped);
    CHECK(m.unresolved());
    CHECK(m.time() == 0.);
    CHECK(m.system().charges[0].position.X == -1.);
    CHECK(m.system().charges[1].position.X == 1.);
    CHECK(m.system().charges[0].velocity.X == 1.);
    CHECK(m.system().charges[1].velocity.X == -1.);
  }
}

TEST_CASE("motion: a resolvable separating excursion is not absorbed at its turning point") {
  // Outward at 1e-6 (and 5e-6) each, the pair climbs a real gap above contact (4v^2), turns around and
  // comes back. Near the turning point the remaining velocity is tiny, but the gap already reached is
  // resolvable: the pair must not be classified as resting and captured there.
  const double speeds[] = {1e-7, 1e-6, 5e-6};
  for (const double v : speeds) {
    CAPTURE(v);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3(-v, 0, 0)));
    s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3(v, 0, 0)));
    MotionSettings set;
    set.tolerance = 1e-10;
    set.step = 0.02;
    set.maxStep = 0.02;
    Motion m(s, set);
    const double energy0 = totals(m.system()).energy();
    double maxGap = 0, worstEnergy = 0, previousGap = 0;
    bool turned = false;
    for (int k = 0; k < 200000; ++k) {
      REQUIRE(m.step());
      const double gap = distance(m.system(), 0, 1) - 2.;
      maxGap = std::max(maxGap, gap);
      worstEnergy = std::max(worstEnergy, std::abs(totals(m.system()).energy() - energy0));
      if (gap > 0. && gap < previousGap) {
        turned = true;
        break;
      }
      previousGap = gap;
    }
    MESSAGE("outward " << v << ": " << m.steps() << " steps, turned " << turned << ", max gap " << maxGap
                       << ", energy error " << worstEnergy);
    CHECK(turned);
    CHECK(maxGap > 2. * v * v);  // the resolvable excursion (about 4 v^2) is really there
    CHECK(worstEnergy < 1e-14);
  }
}

TEST_CASE("motion: a near-end closest-approach tie is reported, never tunnelled") {
  // The step ends just after contact, but dr rounds to exactly 2, so both the entry fraction and the
  // closest-approach fraction round to 1. An outside endpoint must not certify "no contact" there.
  ChargeSystem s;
  s.radius = 1e-20;
  s.charges.push_back(body(0, Vec3(-1, 0, 0), Vec3(std::nextafter(1., 2.), 0, 0)));
  s.charges.push_back(body(0, Vec3(1, 0, 0), Vec3(-1, 0, 0)));
  MotionSettings set;
  set.step = 1.;
  set.maxStep = 1.;
  Motion m(s, set);
  const bool stepped = m.step();
  MESSAGE("tie: stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time() << ", x = "
                          << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
  CHECK_FALSE(stepped);
  CHECK(m.unresolved());
  CHECK(m.time() == 0.);
  CHECK(m.system().charges[0].position.X == -1.);
  CHECK(m.system().charges[1].position.X == 1.);
  CHECK(m.system().charges[0].velocity.X == std::nextafter(1., 2.));
  CHECK(m.system().charges[1].velocity.X == -1.);
}

TEST_CASE("motion: translated balls that are not touching are not bounced") {
  // Two ordinary balls 10 apart, translated far from the origin and approaching: one step must close to
  // 8 with unchanged velocities. The coordinate rounding there is far above the contact distance, but it
  // belongs only to representability, never to an impulse decision.
  const double bases[] = {1e15, 1e12};
  for (const double base : bases) {
    CAPTURE(base);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(base - 5, 0, 0), Vec3(1, 0, 0)));
    s.charges.push_back(body(0, Vec3(base + 5, 0, 0), Vec3(-1, 0, 0)));
    MotionSettings set;
    set.step = 1.;
    set.maxStep = 1.;
    Motion m(s, set);
    REQUIRE(m.step());
    MESSAGE("translated approach " << base << ": distance " << distance(m.system(), 0, 1) << ", velocities "
                                   << m.system().charges[0].velocity.X << ", " << m.system().charges[1].velocity.X);
    CHECK(m.time() == 1.);
    CHECK(distance(m.system(), 0, 1) == doctest::Approx(8.).epsilon(1e-12));
    CHECK(m.system().charges[0].velocity.X == 1.);
    CHECK(m.system().charges[1].velocity.X == -1.);
  }
}

TEST_CASE("motion: the 1e-7 separating contact turns and returns through a resolved impact") {
  // The excursion here (4e-14) is only just above the coordinate resolution. It must turn and then
  // actually reverse its normal velocity at contact - a gap threshold alone would pass without any
  // impact ever happening.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3(-1e-7, 0, 0)));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3(1e-7, 0, 0)));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.step = 0.02;
  set.maxStep = 0.02;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  bool turned = false, approached = false, reversed = false;
  double previousGap = 0, maxGap = 0, worstEnergy = 0;
  for (int k = 0; k < 20000 && !reversed; ++k) {
    REQUIRE(m.step());
    const double gap = distance(m.system(), 0, 1) - 2.;
    const double vrel = m.system().charges[0].velocity.X - m.system().charges[1].velocity.X;
    maxGap = std::max(maxGap, gap);
    worstEnergy = std::max(worstEnergy, std::abs(totals(m.system()).energy() - energy0));
    if (gap > 0. && gap < previousGap) turned = true;
    if (turned && vrel > 0.) approached = true;
    if (approached && vrel < 0.) reversed = true;
    previousGap = gap;
  }
  MESSAGE("1e-7 turn/return: " << m.steps() << " steps, turned " << turned << ", approached " << approached
                               << ", reversed " << reversed << ", max gap " << maxGap << ", energy error "
                               << worstEnergy);
  CHECK(turned);
  CHECK(approached);
  CHECK(reversed);
  CHECK(m.steps() < 20000);
  CHECK(worstEnergy < 1e-12);
}

TEST_CASE("motion: an entry demonstrably after the step is free motion, never a masked bounce") {
  // Reviewer's asymmetric reproductions: contact at t=8, the step ends just before it (entry fraction
  // 1.000015 / 1.00196). The endpoint gap is a few coordinate ulps, but the entry is demonstrably after
  // the step end: no impulse. The next step locates the contact and bounces.
  struct Case {
    double base;
    double stepLength;
    double separation;
  };
  const Case cases[] = {{1e12, 7.9998779296875, 2.0001220703125}, {1e14, 7.984375, 2.015625}};
  for (const Case& c : cases) {
    CAPTURE(c.base);
    CAPTURE(c.stepLength);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(c.base - 5, 0, 0), Vec3(1, 0, 0)));
    s.charges.push_back(body(0, Vec3(c.base + 5, 0, 0), Vec3()));
    MotionSettings set;
    set.step = c.stepLength;
    set.maxStep = c.stepLength;
    Motion m(s, set);
    REQUIRE(m.step());
    MESSAGE("free step at " << c.base << ": t " << m.time() << ", separation " << distance(m.system(), 0, 1)
                            << ", velocities " << m.system().charges[0].velocity.X << ", "
                            << m.system().charges[1].velocity.X);
    CHECK(m.system().charges[0].velocity.X == 1.);
    CHECK(m.system().charges[1].velocity.X == 0.);
    CHECK(distance(m.system(), 0, 1) == doctest::Approx(c.separation).epsilon(1e-9));
    bool bounced = false;
    for (int k = 0; k < 100 && !bounced; ++k) {
      REQUIRE(m.step());
      bounced = m.system().charges[1].velocity.X > 0.5;  // the moving ball passes its velocity on
      if (bounced) {
        MESSAGE("  contact at t " << m.time() << ", separation " << distance(m.system(), 0, 1) << ", velocities "
                                  << m.system().charges[0].velocity.X << ", " << m.system().charges[1].velocity.X);
        CHECK(m.time() == doctest::Approx(8.).epsilon(1e-3));       // within the accepted step of t=8
        CHECK(distance(m.system(), 0, 1) == doctest::Approx(2.).epsilon(1e-2));
        CHECK(m.system().charges[0].velocity.X == doctest::Approx(0.).epsilon(1e-9));
        CHECK(m.system().charges[1].velocity.X == doctest::Approx(1.).epsilon(1e-9));
      }
    }
    CHECK(bounced);
  }
}

TEST_CASE("motion: shallow and translated glancing contacts bounce at the analytic time") {
  // Impact parameters a hair below the contact radius: the overlap at first touch is tiny, but the
  // collision is real and must bounce in the step containing the analytic contact (t = 0.5), not later.
  struct Case {
    double base;
    double impact;
  };
  const Case cases[] = {{0., 2. - 1e-10}, {1e12, 1.99999999}, {1e14, 1.9999}};
  for (const Case& c : cases) {
    CAPTURE(c.base);
    CAPTURE(c.impact);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(c.base - 5, c.impact, 0), Vec3(10, 0, 0)));
    s.charges.push_back(body(0, Vec3(c.base + 5, 0, 0), Vec3(-10, 0, 0)));
    MotionSettings set;
    set.step = 1.;
    set.maxStep = 1.;
    Motion m(s, set);
    const bool ok = m.step();
    MESSAGE("shallow glance base " << c.base << ": ok " << ok << ", t " << m.time() << ", v = "
                                   << m.system().charges[0].velocity.X << ", "
                                   << m.system().charges[0].velocity.Y);
    REQUIRE(ok);
    CHECK(m.time() == doctest::Approx(0.49).epsilon(0.03));  // the first step contains the contact
    CHECK(m.system().charges[0].velocity.Y > 0.);             // and the impulse happened there
  }
}

TEST_CASE("motion: a near-end entry bounces at the accepted contact within the step") {
  // The step ends within 1e-13/1e-12/1e-14 of the physical entry: the pair must bounce at the endpoint
  // contact in this step, not silently pass through.
  const double impact = 2. - 1e-10;
  const double entry = (10. - std::sqrt(4. - impact * impact)) / 20.;
  const double deltas[] = {1e-13, 1e-12, 1e-14};
  for (const double delta : deltas) {
    CAPTURE(delta);
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(-5, impact, 0), Vec3(10, 0, 0)));
    s.charges.push_back(body(0, Vec3(5, 0, 0), Vec3(-10, 0, 0)));
    MotionSettings set;
    set.step = entry + delta;
    set.maxStep = entry + delta;
    Motion m(s, set);
    const bool ok = m.step();
    MESSAGE("near-end entry " << entry << " + " << delta << ": ok " << ok << ", t " << m.time() << ", vy "
                              << m.system().charges[0].velocity.Y);
    REQUIRE(ok);
    CHECK(m.time() == doctest::Approx(entry).epsilon(1e-6));
    CHECK(m.system().charges[0].velocity.Y > 0.);
  }
}

TEST_CASE("motion: a shortened trial that ends before contact is free motion") {
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(1e12 - 1.0625, 0, 0), Vec3(0.5, 0, 0)));
  s.charges.push_back(body(-1, Vec3(1e12 + 1.0625, 0, 0), Vec3(-0.5, 0, 0)));
  MotionSettings set;
  set.method = Method::RK4;
  set.step = 0.5;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  REQUIRE(m.step());
  MESSAGE("stale: t " << m.time() << ", separation " << distance(m.system(), 0, 1) << ", velocities "
                      << m.system().charges[0].velocity.X << ", " << m.system().charges[1].velocity.X
                      << ", energy error " << (totals(m.system()).energy() - energy0));
  CHECK(m.system().charges[0].velocity.X > 0.);   // free motion, not reversed by a stale certificate
  CHECK(m.system().charges[1].velocity.X < 0.);
  CHECK(distance(m.system(), 0, 1) > 2.);
  bool bounced = false;
  double worst = 0;
  for (int k = 0; k < 100 && !bounced; ++k) {
    REQUIRE(m.step());
    bounced = m.system().charges[0].velocity.X < 0.;
    worst = std::max(worst, std::abs(totals(m.system()).energy() - energy0));
  }
  MESSAGE("  then contact at t " << m.time() << ", bounced " << bounced << ", energy error " << worst);
  CHECK(bounced);
  CHECK(worst < 1e-3);  // free-motion integration; no -0.003 projection excursion
}

TEST_CASE("motion: the gate outcome is coordinate independent") {
  double sep[2] = {0, 0}, v0x[2] = {0, 0};
  const double bases[] = {1e12, 1e14};
  for (int k = 0; k < 2; ++k) {
    const double base = bases[k];
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(base - 1.5, 0, 0), Vec3(0.1, 0, 0)));
    s.charges.push_back(body(0, Vec3(base + 1.5, 0, 0), Vec3(-0.1, 0, 0)));
    MotionSettings set;
    set.step = 5.;
    set.maxStep = 5.;
    Motion m(s, set);
    REQUIRE(m.step());
    sep[k] = distance(m.system(), 0, 1);
    v0x[k] = m.system().charges[0].velocity.X;
    MESSAGE("gate base " << base << ": t " << m.time() << ", separation " << sep[k] << ", v0 " << v0x[k]);
  }
  CHECK(sep[0] == doctest::Approx(sep[1]).epsilon(1e-6));
  CHECK(v0x[0] == doctest::Approx(v0x[1]).epsilon(1e-6));
}

TEST_CASE("motion: independent pairs bounce at their own contact times, not early") {
  // Two independent pairs: (A,B) touches at t=8, (C,D) at t=6. A shortened step for the earlier pair
  // must not authorize an impulse for the later one, whatever the coordinate scale or charge order.
  const double B = 1e14, T = 1e12;
  struct Run {
    double tBounce1, tBounce2, bLate, dEarly;
  };
  const auto run = [&](bool reorder) {
    ChargeSystem s;
    s.radius = 1;
    const auto a = body(0, Vec3(B - 5, 0, 0), Vec3(1, 0, 0));
    const auto b = body(0, Vec3(B + 5, 0, 0), Vec3());
    const auto c = body(0, Vec3(B - 4, T, 0), Vec3(1, 0, 0));
    const auto d = body(0, Vec3(B + 4, T, 0), Vec3());
    if (!reorder) {
      s.charges = {a, b, c, d};
    } else {
      s.charges = {c, d, a, b};
    }
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 2.;
    set.maxStep = 2.;
    Motion m(s, set);
    const std::size_t ib = reorder ? 3 : 1, id = reorder ? 1 : 3;
    double t1 = -1, t2 = -1, bLate = 0, dEarly = 0;
    for (int k = 0; k < 40; ++k) {
      REQUIRE(m.step());
      if (t1 < 0 && m.system().charges[id].velocity.X > 0.) t1 = m.time();
      if (t2 < 0 && m.system().charges[ib].velocity.X > 0.) t2 = m.time();
      if (t1 < 0) dEarly = std::max(dEarly, std::abs(m.system().charges[id].velocity.X));
      if (t2 < 0) bLate = std::max(bLate, std::abs(m.system().charges[ib].velocity.X));
    }
    return Run{t1, t2, bLate, dEarly};
  };
  for (const bool reorder : {false, true}) {
    CAPTURE(reorder);
    const Run r = run(reorder);
    MESSAGE("independent pairs reorder " << reorder << ": early held " << r.dEarly << ", late held " << r.bLate
                                         << ", C/D bounce t " << r.tBounce1 << ", A/B bounce t " << r.tBounce2);
    CHECK(r.dEarly == 0.);  // D does not move before its own pair touches
    CHECK(r.bLate == 0.);   // B does not move before its own pair touches
    CHECK(r.tBounce1 == doctest::Approx(6.).epsilon(1e-6));
    CHECK(r.tBounce2 == doctest::Approx(8.).epsilon(1e-6));
  }
}

TEST_CASE("motion: a short chord whose entry is far beyond the end is free motion") {
  // At base 1e14 the chord is short. The entry lies far beyond the step end: no impulse now, and the
  // contact is resolved on a later step when its own fraction comes due.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(1e14 - 1, 0, 0), Vec3(0.001, 0, 0)));
  s.charges.push_back(body(0, Vec3(1e14 + 1.046875, 0, 0), Vec3(-0.001, 0, 0)));
  MotionSettings set;
  set.method = Method::RK4;
  set.step = 0.5;
  set.maxStep = 0.5;
  Motion m(s, set);
  REQUIRE(m.step());
  MESSAGE("short chord: t " << m.time() << ", separation " << distance(m.system(), 0, 1) << ", velocities "
                            << m.system().charges[0].velocity.X << ", " << m.system().charges[1].velocity.X);
  CHECK(m.system().charges[0].velocity.X == 0.001);
  CHECK(m.system().charges[1].velocity.X == -0.001);
  CHECK(distance(m.system(), 0, 1) > 2.);
  bool bounced = false;
  for (int k = 0; k < 100000 && !bounced; ++k) {
    REQUIRE(m.step());
    bounced = m.system().charges[0].velocity.X < 0.;
    CHECK(m.steps() < 100000);
  }
  MESSAGE("  then contact at t " << m.time() << ", separation " << distance(m.system(), 0, 1));
  CHECK(bounced);
}

TEST_CASE("motion: a Newton's cradle transmits the collision without absorbing it") {
  // Ball 0 (neutral) hits ball 1, which is resting against ball 2 (attracting). The collision must pass
  // through the resting pair as motion, not be absorbed as a resting contact.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(-2.001, 0, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(+1, Vec3(0, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(2, 0, 0), Vec3()));
  MotionSettings set;
  set.method = Method::RK4;
  set.step = 0.02;  // resolve the close-pair attraction, so any energy change is the collision, not h^4
  set.maxStep = 0.02;
  Motion m(s, set);
  const double energy0 = totals(m.system()).energy();
  double worst = 0;
  for (int k = 0; k < 60; ++k) {
    REQUIRE(m.step());
    worst = std::max(worst, std::abs(totals(m.system()).energy() - energy0));
  }
  MESSAGE("Newton's cradle: t " << m.time() << ", velocities " << m.system().charges[0].velocity.X << ", "
                                << m.system().charges[1].velocity.X << ", " << m.system().charges[2].velocity.X
                                << ", energy change " << (totals(m.system()).energy() - energy0) << ", worst " << worst);
  CHECK(worst < 1e-6);                            // no -0.25 resting absorption
  CHECK(m.system().charges[2].velocity.X > 0.);   // the collision reached the far ball
  CHECK(std::abs(m.system().charges[0].velocity.X) < 1e-3);  // the first ball gave up its motion
}

TEST_CASE("motion: rebasing makes a head-on bounce at 1e15 as exact as at the origin") {
  // The internal origin follows the centre of mass, so a pair at 1e15 is ordinary geometry: the contact
  // is representable and the bounce keeps the energy exactly, like the same pair at the origin.
  const double bases[] = {0., 1e15};
  double after[2] = {0, 0}, energyError[2] = {0, 0};
  std::size_t rebases[2] = {0, 0};
  for (int k = 0; k < 2; ++k) {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(bases[k] - 5, 0, 0), Vec3(10, 0, 0)));
    s.charges.push_back(body(0, Vec3(bases[k] + 5, 0, 0), Vec3(-10, 0, 0)));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 0.05;
    set.maxStep = 0.05;
    Motion m(s, set);
    rebases[k] = m.rebases();
    const double e0 = totals(m.system()).energy();
    bool hit = false;
    for (int i = 0; i < 20 && !hit; ++i) {
      REQUIRE(m.step());
      if (m.system().charges[0].velocity.X < 0.) {
        hit = true;
        after[k] = m.system().charges[0].velocity.X;
        energyError[k] = std::abs(totals(m.system()).energy() - e0);
      }
    }
    MESSAGE("rebased head-on base " << bases[k] << ": rebases " << rebases[k] << ", hit " << hit << ", v0 " << after[k]
                                    << ", energy error " << energyError[k]);
    REQUIRE(hit);
  }
  CHECK(rebases[0] == 0);   // origin: no shift needed
  CHECK(rebases[1] == 1);   // 1e15: the safe x component is removed once
  CHECK(after[0] == -10.);
  CHECK(after[1] == doctest::Approx(after[0]).epsilon(1e-12));
  CHECK(energyError[1] <= energyError[0] + 1e-12);
}

TEST_CASE("motion: rebasing triggers on internal coordinates, rarely, without distorting geometry") {
  // (a) A system already far from the origin rebases once at construction. The reconstructed-absolute
  //     trigger used to re-fire every step (small internal + large offset), rounding the offset away;
  //     the internal trigger must not fire again while the state stays put.
  {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(1e14 - 2, 0, 0), Vec3()));
    s.charges.push_back(body(0, Vec3(1e14 + 2, 0, 0), Vec3()));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 0.5;
    set.maxStep = 0.5;
    Motion m(s, set);
    const std::size_t atStart = m.rebases();
    const double energy0 = totals(m.system()).energy();
    for (int k = 0; k < 200; ++k) {
      REQUIRE(m.step());
      CHECK(m.rebases() == atStart);  // never a per-step re-fire
    }
    MESSAGE("far at rest: rebases " << m.rebases() << ", separation " << distance(m.system(), 0, 1)
                                    << ", energy change " << (totals(m.system()).energy() - energy0));
    CHECK(atStart == 1);
    CHECK(distance(m.system(), 0, 1) == doctest::Approx(4.).epsilon(1e-12));
    CHECK(std::abs(totals(m.system()).energy() - energy0) < 1e-9);
  }
  // (b) A pair drifting at 1e7 crosses the internal threshold exactly once over the run (total drift
  //     5e6 against threshold 4e6), then stays under it. Reported positions/separations/energy stay as
  //     exact as the caller's 1e7 frame allows across that rebase.
  {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(-2, 0, 0), Vec3(1e7, 0, 0)));
    s.charges.push_back(body(0, Vec3(2, 0, 0), Vec3(1e7, 0, 0)));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 0.001;
    set.maxStep = 0.001;
    Motion m(s, set);
    const double energy0 = totals(m.system()).energy();
    for (int k = 0; k < 500; ++k) {
      REQUIRE(m.step());
      CHECK(std::abs(distance(m.system(), 0, 1) - 4.) < 1e-6);
      CHECK(totals(m.system()).energy() == energy0);  // neutral pair: exact kinetic energy
    }
    MESSAGE("drifting 1e7: rebases " << m.rebases() << ", t " << m.time() << ", x0 "
                                     << m.system().charges[0].position.X << " expected " << 1e7 * m.time() - 2.);
    CHECK(m.rebases() == 1);
    CHECK(m.system().charges[0].position.X == doctest::Approx(1e7 * m.time() - 2.).epsilon(1e-12));
  }
  // (c) One uniform offset vector for all axes: an x-offset of 1e14 and a y-offset of 0 must not
  //     disturb the small y separation (a cross-axis offset would).
  {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(1e14, 1e-3, 0), Vec3()));
    s.charges.push_back(body(0, Vec3(1e14 + 2, -1e-3, 0), Vec3()));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 0.5;
    set.maxStep = 0.5;
    Motion m(s, set);
    REQUIRE(m.step());
    const Vec3 d = m.system().charges[0].position3() - m.system().charges[1].position3();
    MESSAGE("mixed-axis offset: rebases " << m.rebases() << ", dx " << d.X << ", dy " << d.Y
                                          << ", separation " << d.Length());
    CHECK(d.X == doctest::Approx(-2.).epsilon(1e-12));
    CHECK(d.Y == doctest::Approx(2e-3).epsilon(1e-9));
  }
}

TEST_CASE("motion: a huge translation does not round away a small representable gap") {
  // Reviewer reproduction: three neutral balls at (B,0), (B,2.0001), (B,1e13); the first pair has a
  // 1e-4 contact gap. At B=1e20 the huge x translation is safe to remove (all x equal), but the huge
  // y-centre (~3.33e12) is not: subtracting it would round the 1e-4 gap to 0 and manufacture a collision.
  // The x axis is rebased and the y axis is left alone, so the y trajectory is exactly the origin's.
  const auto make = [](double B) {
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(B, 0, 0), Vec3(0, 1, 0)));
    s.charges.push_back(body(0, Vec3(B, 2.0001, 0), Vec3()));
    s.charges.push_back(body(0, Vec3(B, 1e13, 0), Vec3()));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 1e-5;
    set.maxStep = 1e-5;
    return Motion(s, set);
  };
  Motion origin = make(0.);
  Motion far = make(1e20);
  const double gapOrigin =
      (origin.system().charges[0].position3() - origin.system().charges[1].position3()).Length() - 2.;
  const double gapFar = (far.system().charges[0].position3() - far.system().charges[1].position3()).Length() - 2.;
  MESSAGE("huge translation: rebases " << far.rebases() << ", gap at origin " << gapOrigin << ", gap at 1e20 " << gapFar);
  CHECK(far.rebases() == 1);              // the safe x component was removed, once
  CHECK(gapOrigin == doctest::Approx(1e-4).epsilon(1e-9));
  CHECK(gapFar == doctest::Approx(gapOrigin).epsilon(1e-12));  // constructor did not alter geometry
  CHECK(gapFar > 0.);                                          // no manufactured collision
  for (int k = 0; k < 40; ++k) {
    REQUIRE(origin.step());
    REQUIRE(far.step());
    // An x-only shift leaves the y dynamics bit-identical: the first pair approaches and bounces alike.
    CHECK(far.system().charges[0].position.Y == origin.system().charges[0].position.Y);
    CHECK(far.system().charges[1].position.Y == origin.system().charges[1].position.Y);
    CHECK(far.system().charges[0].velocity.Y == origin.system().charges[0].velocity.Y);
    CHECK(far.system().charges[1].velocity.Y == origin.system().charges[1].velocity.Y);
  }
}

TEST_CASE("motion: a huge x translation with safe large-y geometry rebases exactly") {
  // The x coordinates share one huge value (safe to remove), and y is a well-separated pair (safe too):
  // both axes rebase and the 8-unit separation survives exactly.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(1e20, 0, 0), Vec3()));
  s.charges.push_back(body(0, Vec3(1e20, 8, 0), Vec3()));
  MotionSettings set;
  set.method = Method::RK4;
  set.step = 0.5;
  set.maxStep = 0.5;
  Motion m(s, set);
  MESSAGE("mixed safe: rebases " << m.rebases() << ", separation " << distance(m.system(), 0, 1));
  CHECK(m.rebases() == 1);
  CHECK(distance(m.system(), 0, 1) == doctest::Approx(8.).epsilon(1e-12));
  REQUIRE(m.step());
  CHECK(distance(m.system(), 0, 1) == doctest::Approx(8.).epsilon(1e-12));
}

TEST_CASE("motion: a shortened step does not widen the endpoint tolerance for other pairs") {
  // Pair (a,b) contacts at t=1.015625; pair (c,d) at t=1 shortens the step. (a,b) must stay free.
  const double B = 1e14;
  const auto run = [&](bool reorder) {
    ChargeSystem s;
    s.radius = 1;
    const auto pa = body(0, Vec3(B - 1.5, 0, 0), Vec3(1, 0, 0));
    const auto pb = body(0, Vec3(B + 1.515625, 0, 0), Vec3());
    const auto pc = body(0, Vec3(B - 2, 20, 0), Vec3(1, 0, 0));
    const auto pd = body(0, Vec3(B + 2, 20, 0), Vec3(-1, 0, 0));
    if (!reorder) {
      s.charges = {pa, pb, pc, pd};
    } else {
      s.charges = {pc, pd, pa, pb};
    }
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 2.;
    set.maxStep = 2.;
    Motion m(s, set);
    REQUIRE(m.step());
    std::array<double, 4> v{};
    for (std::size_t k = 0; k < 4; ++k) v[k] = m.system().charges[k].velocity.X;
    const std::size_t ia = reorder ? 2 : 0, ib = reorder ? 3 : 1;
    const std::size_t ic = reorder ? 0 : 2, id = reorder ? 1 : 3;
    const double sepFree = (m.system().charges[ia].position3() - m.system().charges[ib].position3()).Length();
    const double sepHit = (m.system().charges[ic].position3() - m.system().charges[id].position3()).Length();
    return std::array<double, 7>{m.time(), v[0], v[1], v[2], v[3], sepFree, sepHit};
  };
  for (const bool reorder : {false, true}) {
    CAPTURE(reorder);
    const auto r = run(reorder);
    MESSAGE("four-body reorder " << reorder << ": t " << r[0] << ", v " << r[1] << ", " << r[2] << ", " << r[3]
                                 << ", " << r[4]);
    const std::size_t a = reorder ? 2 : 0;
    const std::size_t b = reorder ? 3 : 1;
    const std::size_t c = reorder ? 0 : 2;
    const std::size_t d = reorder ? 1 : 3;
    CHECK(r[0] == doctest::Approx(1.).epsilon(1e-9));
    CHECK(r[a + 1] == 1.);  // free pair
    CHECK(r[b + 1] == 0.);
    CHECK(r[c + 1] == -1.);  // shortening pair bounced
    CHECK(r[d + 1] == 1.);
    CHECK(r[5] == doctest::Approx(2.015625).epsilon(1e-9));  // free pair at the shortened endpoint
    CHECK(r[6] == doctest::Approx(2.).epsilon(1e-9));
  }
}

TEST_CASE("motion: a representable sub-ulp-sized step is integrated, not discarded") {
  {
    ChargeSystem s;
    s.charges.push_back(body(0, Vec3(0, 0, 0), Vec3(1, 0, 0)));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 1e-16;
    set.maxStep = 1e-16;
    Motion m(s, set);
    REQUIRE(m.step());
    MESSAGE("tiny vx=1: t " << m.time() << ", x " << m.system().charges[0].position.X);
    CHECK(m.time() == doctest::Approx(1e-16).epsilon(1e-12));
    CHECK(m.system().charges[0].position.X == doctest::Approx(1e-16).epsilon(1e-12));
  }
  {
    ChargeSystem s;
    s.charges.push_back(body(0, Vec3(0, 0, 0), Vec3(1e16, 0, 0)));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 1e-16;
    set.maxStep = 1e-16;
    Motion m(s, set);
    REQUIRE(m.step());
    MESSAGE("tiny vx=1e16: t " << m.time() << ", x " << m.system().charges[0].position.X);
    CHECK(m.system().charges[0].position.X == doctest::Approx(1.).epsilon(1e-12));
  }
  {
    // A contact pair with a ~4e-16 accepted step must evolve or report Unresolved, never advance silently.
    ChargeSystem s;
    s.radius = 1;
    s.charges.push_back(body(0, Vec3(-1.0000001, 0, 0), Vec3(1, 0, 0)));
    s.charges.push_back(body(0, Vec3(1.0000001, 0, 0), Vec3(-1, 0, 0)));
    MotionSettings set;
    set.method = Method::RK4;
    set.step = 4e-16;
    set.maxStep = 4e-16;
    Motion m(s, set);
    const bool ok = m.step();
    const bool honest = ok || m.unresolved();
    MESSAGE("tiny contact: ok " << ok << ", t " << m.time() << ", x " << m.system().charges[0].position.X);
    CHECK(honest);
    if (ok) CHECK(m.system().charges[0].position.X != -1.0000001);
  }
}

TEST_CASE("motion: simultaneous contacts at the step end both bounce") {
  const double B = 0.;
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(B - 2, 0, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(0, Vec3(B + 2, 0, 0), Vec3(-1, 0, 0)));
  s.charges.push_back(body(0, Vec3(B - 2, 10, 0), Vec3(1, 0, 0)));
  s.charges.push_back(body(0, Vec3(B + 2, 10, 0), Vec3(-1, 0, 0)));
  MotionSettings set;
  set.method = Method::RK4;
  set.step = 2.;
  set.maxStep = 2.;
  Motion m(s, set);
  REQUIRE(m.step());
  MESSAGE("simultaneous: t " << m.time() << ", v " << m.system().charges[0].velocity.X << ", "
                             << m.system().charges[1].velocity.X << ", " << m.system().charges[2].velocity.X << ", "
                             << m.system().charges[3].velocity.X);
  CHECK(m.time() == doctest::Approx(1.).epsilon(1e-9));
  CHECK(m.system().charges[0].velocity.X == -1.);
  CHECK(m.system().charges[1].velocity.X == 1.);
  CHECK(m.system().charges[2].velocity.X == -1.);
  CHECK(m.system().charges[3].velocity.X == 1.);
}

TEST_CASE("motion: a glancing collision far from the origin is detected on the physical sphere") {
  // The impact parameter is 1.99 against the physical contact radius 2: the collision is real even
  // though it is shallower than the coordinate rounding at 1e12. Detection must not shrink the sphere.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(1e12 - 5, 1.99, 0), Vec3(10, 0, 0)));
  s.charges.push_back(body(0, Vec3(1e12 + 5, 0, 0), Vec3(-10, 0, 0)));
  MotionSettings set;
  set.step = 1.;
  set.maxStep = 1.;
  Motion m(s, set);
  bool bounced = false;
  double bounceTime = 0;
  for (int k = 0; k < 100 && !bounced; ++k) {
    REQUIRE(m.step());
    bounced = m.system().charges[0].velocity.Y > 0.;
    if (bounced) bounceTime = m.time();
  }
  MESSAGE("1e12 glancing: bounced " << bounced << " at t " << bounceTime << ", v = "
                                    << m.system().charges[0].velocity.X << ", " << m.system().charges[0].velocity.Y);
  CHECK(bounced);
  CHECK(bounceTime == doctest::Approx(0.49).epsilon(0.05));
}

TEST_CASE("motion: a head-on collision below the coordinate resolution fails honestly") {
  // At 1e15 the position rounding (~14) is larger than the ball, so the contact cannot be located. The
  // step must report Unresolved with the caller state intact, never silently pass the balls through.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(0, Vec3(1e15 - 5, 0, 0), Vec3(10, 0, 0)));
  s.charges.push_back(body(0, Vec3(1e15 + 5, 0, 0), Vec3(-10, 0, 0)));
  MotionSettings set;
  set.step = 1.;
  set.maxStep = 1.;
  Motion m(s, set);
  const bool stepped = m.step();
  MESSAGE("1e15 head-on: stepped " << stepped << ", unresolved " << m.unresolved() << ", time " << m.time() << ", x = "
                                   << m.system().charges[0].position.X << ", " << m.system().charges[1].position.X);
  if (!stepped) {
    CHECK(m.unresolved());
    CHECK(m.time() == 0.);
    CHECK(m.system().charges[0].position.X == 1e15 - 5);
    CHECK(m.system().charges[1].position.X == 1e15 + 5);
  } else {
    // A resolved bounce is also acceptable; what is forbidden is passing through unchanged.
    CHECK(m.system().charges[0].velocity.X != 10.);
  }
}

TEST_CASE("motion: two opposite balls released at rest fall through each other and come back") {
  // Radius 1, centres 4 apart. Between touching (2) and coinciding (0) the overlap force applies; at 0 the
  // pair energy is -6/5, so all of -1/4 - (-6/5) = 0.95 is energy of motion there. PassThrough keeps that
  // older behaviour (EMF-10) for comparison; under the default Bounce rule the balls meet at distance 2.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-2, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(2, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.005;
  set.contact = ContactRule::PassThrough;
  Motion m(s, set);

  double mostKinetic = 0;
  int crossings = 0;
  double side = -1;  // the first ball starts on the left
  while (crossings < 2) {
    m.step();
    REQUIRE(m.steps() < 200000);
    mostKinetic = std::max(mostKinetic, totals(m.system()).kinetic);
    const double x = m.system().charges[0].position.X;
    if (x * side < 0) ++crossings, side = -side;
  }
  // After the second crossing the balls are back on their own sides; run on until they stop.
  while (m.system().charges[0].velocity.X < 0) m.step();
  MESSAGE("falling through: most energy of motion " << mostKinetic << " (0.95 expected), back at distance " << distance(m.system(), 0, 1)
                                                    << " after " << m.time() << " time units");
  CHECK(mostKinetic == doctest::Approx(0.95).epsilon(1e-4));
  CHECK(distance(m.system(), 0, 1) == doctest::Approx(4.).epsilon(1e-4));
  CHECK(m.system().charges[0].position.Y == 0.);
}

TEST_CASE("motion: RK4 with a fixed step is of fourth order") {
  // A quarter turn of the circling pair; the exact end point of the first charge is (0, 1).
  const auto error = [](double step) {
    MotionSettings set;
    set.method = Method::RK4;
    set.step = step;
    Motion m(circlingPair(), set);
    REQUIRE(m.advance(kTurn / 4.) == MotionStop::Reached);
    return (m.system().charges[0].position3() - Vec3(0, 1, 0)).Length();
  };
  const double coarse = error(kTurn / 4. / 50.);
  const double fine = error(kTurn / 4. / 100.);
  MESSAGE("RK4 quarter turn: error " << coarse << " with 50 steps, " << fine << " with 100 steps, ratio " << coarse / fine);
  CHECK(coarse / fine > 12.);
  CHECK(coarse / fine < 20.);
}

TEST_CASE("motion: every method keeps the circling pair on its circle for a turn") {
  for (const MethodInfo& mi : kMethods) {
    CAPTURE(mi.name);
    MotionSettings set;
    set.method = mi.method;
    set.step = 0.005;
    set.tolerance = 1e-7;
    Motion m(circlingPair(), set);
    REQUIRE(m.advance(kTurn) == MotionStop::Reached);
    const double off = (m.system().charges[0].position3() - Vec3(1, 0, 0)).Length();
    MESSAGE(mi.name << ": " << m.steps() << " steps, " << off << " from the start point after one turn");
    // What the order of the method allows with this step or tolerance.
    const double allowed = mi.adaptive ? 1e-4 : mi.order == 1 ? 0.3 : mi.order == 2 ? 1e-3 : 1e-8;
    CHECK(off < allowed);
    if (mi.adaptive) {
      // The step is chosen by the error, so a method of higher order needs fewer steps for the same tolerance.
      CHECK(m.steps() < (mi.order == 5 ? 500u : mi.order == 3 ? 5000u : 50000u));
      CHECK_FALSE(m.unresolved());
    } else {
      CHECK(m.steps() == static_cast<std::size_t>(std::ceil(kTurn / set.step)));
      CHECK(m.rejected() == 0);
    }
  }
}

TEST_CASE("motion: the step limits of an adaptive method are kept") {
  MotionSettings set;
  set.tolerance = 1e-6;
  set.maxStep = 0.01;
  Motion m(circlingPair(), set);
  double largest = 0;
  for (int i = 0; i < 300; ++i) {
    m.step();
    largest = std::max(largest, m.lastStep());
  }
  CHECK(largest <= 0.01);
  // The error would allow much more: after the first step (0.001) and its fivefold growth (0.005) every
  // step is the limit.
  CHECK(m.lastStep() == 0.01);
  CHECK(m.time() == doctest::Approx(0.001 + 0.005 + 298 * 0.01).epsilon(1e-9));
}

TEST_CASE("motion: advance reports a step limit") {
  MotionSettings fixed;
  fixed.method = Method::RK4;
  fixed.step = 0.01;
  Motion limited(circlingPair(), fixed);
  CHECK(limited.advance(1., 10) == MotionStop::StepLimit);
  CHECK(limited.steps() == 10);
  CHECK(limited.time() == doctest::Approx(0.1));
  CHECK(limited.advance(0.9) == MotionStop::Reached);
  CHECK(limited.time() == doctest::Approx(1.));
}

TEST_CASE("motion: moving charges are never points: without a radius they are balls of the minimal radius 1") {
  // Two opposite charges released at rest, 2 apart, in a system without a ball radius. As points they would
  // fall into each other after pi / sqrt(2) = 2.2214 time units, where the force has no limit.
  ChargeSystem s;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3()));
  REQUIRE(s.radius == 0.);
  MotionSettings set;
  set.tolerance = 1e-10;
  set.contact = ContactRule::PassThrough;  // as balls they pass through each other (the older behaviour)
  Motion m(s, set);
  CHECK(m.system().radius == kMinMotionRadius);
  CHECK(kMinMotionRadius == 1.);
  const double energy = totals(m.system()).energy();
  CHECK(energy == doctest::Approx(-0.5));  // balls that just touch: still exactly Coulomb's -1/2

  // As balls they pass through each other again and again; the force stays finite and the energy is kept.
  double closest = 1e9, fastestSeen = 0, worstEnergy = 0;
  int crossings = 0;
  double side = -1;
  while (m.time() < 100.) {
    REQUIRE(m.step());
    closest = std::min(closest, distance(m.system(), 0, 1));
    fastestSeen = std::max(fastestSeen, fastest(m.system()));
    worstEnergy = std::max(worstEnergy, std::abs(totals(m.system()).energy() - energy));
    const double x = m.system().charges[0].position.X;
    if (x * side < 0) ++crossings, side = -side;
  }
  MESSAGE("balls of radius 1 for 100 time units: " << m.steps() << " steps, passed through each other " << crossings
                                                   << " times, closest centres " << closest << ", highest speed " << fastestSeen
                                                   << ", energy error " << worstEnergy);
  CHECK_FALSE(m.unresolved());
  CHECK(crossings >= 10);
  CHECK(closest < 0.05);
  // At the centre the pair energy is -6/5, so 0.7 is energy of motion there: 0.35 each, speed sqrt(0.7).
  CHECK(fastestSeen == doctest::Approx(std::sqrt(0.7)).epsilon(1e-3));
  CHECK(worstEnergy < 1e-7);
  // The caller's system is untouched.
  CHECK(s.radius == 0.);
  // A radius that was set is kept, whatever its size.
  s.radius = 0.25;
  CHECK(Motion(s).system().radius == 0.25);
}

TEST_CASE("motion: an extremely small radius is reported, not computed wrongly") {
  // Radius 1e-9: the force where the balls coincide is finite but far beyond what any step can follow.
  // PassThrough is the case that reaches coincidence; under Bounce the balls would meet at 2e-9 instead.
  ChargeSystem s;
  s.radius = 1e-9;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3()));
  MotionSettings set;
  set.contact = ContactRule::PassThrough;
  Motion m(s, set);
  const double energy = totals(m.system()).energy();
  CHECK(m.advance(100., 100000) == MotionStop::Unresolved);
  CHECK(m.unresolved());
  CHECK(m.time() == doctest::Approx(kPi / std::sqrt(2.)).epsilon(1e-6));
  // Up to that point the motion is still accurate: the energy is kept although both of its parts are huge.
  CHECK(std::abs(totals(m.system()).energy() - energy) < 1e-6 * totals(m.system()).kinetic);
  // It stays there: neither another step nor another advance moves it.
  const double stoppedAt = m.time();
  CHECK_FALSE(m.step());
  CHECK(m.advance(1.) == MotionStop::Unresolved);
  CHECK(m.time() == stoppedAt);
}

TEST_CASE("motion: systems and settings it cannot handle are refused") {
  const auto refused = [](const ChargeSystem& s, const MotionSettings& set = {}) {
    try {
      Motion m(s, set);
    } catch (const std::invalid_argument&) {
      return true;
    }
    return false;
  };
  CHECK_FALSE(refused(circlingPair()));

  ChargeSystem surface = circlingPair();
  surface.radius = 0.5;
  surface.model = ChargeModel::Conductor;
  CHECK(refused(surface));
  surface.radius = 0;  // moved as balls of the minimal radius, so the model applies all the same
  CHECK(refused(surface));
  surface.model = ChargeModel::Uniform;
  CHECK_FALSE(refused(surface));

  ChargeSystem grouped = circlingPair();
  grouped.charges[1].group = 1;
  CHECK(refused(grouped));

  ChargeSystem massless = circlingPair();
  massless.charges[0].mass = 0;
  CHECK(refused(massless));

  MotionSettings bad;
  bad.step = 0;
  CHECK(refused(circlingPair(), bad));
  bad = {};
  bad.tolerance = -1;
  CHECK(refused(circlingPair(), bad));
  bad = {};
  bad.maxStep = -1;
  CHECK(refused(circlingPair(), bad));
}

TEST_CASE("motion: new members of a charge do not change the field") {
  Charge heavy = body(2, Vec3(1, 0, 0), Vec3(5, 5, 5), 1836.15);
  Charge plain;
  plain.charge = 2;
  plain.position = Vec2(1, 0);
  CHECK(plain.mass == 1.);
  CHECK(plain.velocity == Vec3());
  CHECK(heavy.Potential(Vec2(3, 4)) == plain.Potential(Vec2(3, 4)));
  CHECK(heavy.E(Vec3(3, 4, 1)) == plain.E(Vec3(3, 4, 1)));
}
