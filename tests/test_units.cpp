// Physical units (ef/units.hpp, tracker EMF-8): what one core unit of energy, speed, time and force is.
#include "doctest/doctest.h"

#include <cmath>

#include "ef/charge_system.hpp"
#include "ef/forces.hpp"
#include "ef/math.hpp"
#include "ef/units.hpp"

using namespace ef;

namespace {

ChargeSystem pairAt(double distance, int q1, int q2, LengthUnit unit) {
  ChargeSystem s;
  s.units.length = unit;
  s.charges.push_back(Charge{q1, Vec2(0, 0)});
  s.charges.push_back(Charge{q2, Vec2(distance, 0)});
  return s;
}
}  // namespace

TEST_CASE("units: two elementary charges 100 pm apart have an energy of 14.4 eV") {
  const ChargeSystem s = pairAt(100, 1, 1, LengthUnit::Picometre);
  const double eV = potentialEnergy(s) * s.units.electronVolts();
  CHECK(eV == doctest::Approx(14.3996).epsilon(1e-5));
  CHECK(std::round(eV * 10) / 10 == doctest::Approx(14.4));
  // Opposite charges: the same size, negative.
  const ChargeSystem t = pairAt(100, 1, -1, LengthUnit::Picometre);
  CHECK(potentialEnergy(t) * t.units.electronVolts() == doctest::Approx(-14.3996).epsilon(1e-5));
}

TEST_CASE("units: two elementary charges 1 fm apart have an energy of 1.44 MeV") {
  const ChargeSystem s = pairAt(1, 1, 1, LengthUnit::Femtometre);
  CHECK(potentialEnergy(s) * s.units.electronVolts() == doctest::Approx(1.439964548e6).epsilon(1e-9));
  // The distance at which the pair energy equals the rest energy of an electron and a positron.
  CHECK(1. / (2. * kElectronMassEV / s.units.electronVolts()) == doctest::Approx(1.409).epsilon(1e-3));
}

TEST_CASE("units: an electron circling at 52.9177 pm moves at c / 137.036 and takes 1.52e-16 s per turn") {
  // A light charge circling a very heavy opposite one at distance r: v = sqrt(1 / r) in core units.
  const Units pm{LengthUnit::Picometre};
  const double r = 52.917721;
  const double v = std::sqrt(1. / r);
  CHECK(v / pm.speedOfLight() == doctest::Approx(1. / 137.035999).epsilon(1e-6));
  CHECK(v * pm.metresPerSecond() == doctest::Approx(2.18769126e6).epsilon(1e-6));
  CHECK(2. * kPi * r / v * pm.seconds() == doctest::Approx(1.51983e-16).epsilon(1e-5));
  // The force there: 8.2387e-8 N.
  CHECK(1. / (r * r) * pm.newtons() == doctest::Approx(8.2387e-8).epsilon(1e-4));
}

TEST_CASE("units: the unit of speed, length and time agree with each other") {
  for (const LengthUnit u : {LengthUnit::Femtometre, LengthUnit::Picometre}) {
    const Units units{u};
    CHECK(units.physical());
    CHECK(units.metresPerSecond() * units.seconds() == doctest::Approx(units.metres()).epsilon(1e-12));
    CHECK(units.speedOfLight() * units.metresPerSecond() == doctest::Approx(kSpeedOfLight).epsilon(1e-12));
  }
  // In picometres light is far above the speeds of an atom's outer electrons; in femtometres one core
  // unit of speed is already faster than light, so classical motion at that scale readily exceeds it.
  CHECK(Units{LengthUnit::Picometre}.speedOfLight() == doctest::Approx(18.8379).epsilon(1e-5));
  CHECK(Units{LengthUnit::Femtometre}.speedOfLight() == doctest::Approx(0.595709).epsilon(1e-5));
}

TEST_CASE("units: bare units convert nothing, and names round-trip") {
  const Units bare;
  CHECK_FALSE(bare.physical());
  CHECK(bare.metres() == 1.);
  CHECK(bare.electronVolts() == 1.);
  CHECK(bare.seconds() == 1.);
  CHECK(bare.metresPerSecond() == 1.);
  CHECK(bare.newtons() == 1.);
  CHECK(std::isinf(bare.speedOfLight()));
  CHECK(ChargeSystem().units == bare);  // presets and legacy files

  for (const LengthUnitInfo& i : kLengthUnits) {
    REQUIRE(lengthUnitFromName(i.name).has_value());
    CHECK(*lengthUnitFromName(i.name) == i.unit);
    CHECK(lengthUnitInfo(i.unit).name == i.name);
  }
  CHECK_FALSE(lengthUnitFromName("nm").has_value());
  CHECK(Units{LengthUnit::Picometre} != Units{LengthUnit::Femtometre});
}
