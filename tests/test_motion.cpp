// Motion of charges under their electric forces (ef/motion.hpp, tracker EMF-10).
#include "doctest/doctest.h"

#include <algorithm>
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

TEST_CASE("motion: two opposite balls released at rest fall through each other and come back") {
  // Radius 1, centres 4 apart. Between touching (2) and coinciding (0) the overlap force applies; at 0 the
  // pair energy is -6/5, so all of -1/4 - (-6/5) = 0.95 is energy of motion there.
  ChargeSystem s;
  s.radius = 1;
  s.charges.push_back(body(+1, Vec3(-2, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(2, 0, 0), Vec3()));
  MotionSettings set;
  set.tolerance = 1e-10;
  set.maxStep = 0.005;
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
  ChargeSystem s;
  s.radius = 1e-9;
  s.charges.push_back(body(+1, Vec3(-1, 0, 0), Vec3()));
  s.charges.push_back(body(-1, Vec3(1, 0, 0), Vec3()));
  Motion m(s);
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
