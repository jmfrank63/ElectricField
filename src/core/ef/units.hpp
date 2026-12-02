#pragma once
// Physical units (tracker EMF-8). The core computes in one fixed set of units:
//
//   charge   elementary charges
//   mass     electron masses
//   length   world units
//   Coulomb constant 1, so F = q1 q2 / d^2 and U = q1 q2 / d
//
// The units of energy, time, speed and force follow from these four. A LengthUnit says how long one world
// unit is; with it every core number converts to SI. "Bare" is the original state of the program: a world
// unit has no physical size and nothing converts.
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

namespace ef {

// CODATA 2022.
inline constexpr double kCoulombEVm = 1.43996454779e-9;  // e^2 / (4 pi eps0) in eV * m
inline constexpr double kElectronMassEV = 510998.95069;  // m_e c^2 in eV
inline constexpr double kSpeedOfLight = 299792458.;      // m/s
inline constexpr double kElectronVoltJ = 1.602176634e-19;

enum class LengthUnit { Bare, Femtometre, Picometre };

struct LengthUnitInfo {
  LengthUnit unit;
  std::string_view name;  // stable persistence key; also the symbol shown after a number ("" for bare)
  double metres;          // 0 for bare
};

inline constexpr std::array<LengthUnitInfo, 3> kLengthUnits{{
    {LengthUnit::Bare, "bare", 0.},
    {LengthUnit::Femtometre, "fm", 1e-15},
    {LengthUnit::Picometre, "pm", 1e-12},
}};

inline constexpr const LengthUnitInfo& lengthUnitInfo(LengthUnit u) { return kLengthUnits.at(static_cast<std::size_t>(u)); }

inline constexpr std::optional<LengthUnit> lengthUnitFromName(std::string_view name) {
  for (const auto& i : kLengthUnits)
    if (i.name == name) return i.unit;
  return std::nullopt;
}

// What one core unit of each quantity is in SI. For Bare every factor is 1 and physical() is false: the
// numbers are then plain core numbers.
struct Units {
  LengthUnit length = LengthUnit::Bare;

  bool physical() const { return length != LengthUnit::Bare; }
  // One length unit in metres.
  double metres() const { return physical() ? lengthUnitInfo(length).metres : 1.; }
  // One energy unit, e^2 / (4 pi eps0 L), in electron volts.
  double electronVolts() const { return physical() ? kCoulombEVm / metres() : 1.; }
  // The speed of light in core speed units. A core speed above this is faster than light: the motion is
  // classical and does not stop there. Infinite for Bare.
  double speedOfLight() const {
    return physical() ? std::sqrt(kElectronMassEV / electronVolts()) : std::numeric_limits<double>::infinity();
  }
  // One speed unit, sqrt(energy unit / electron mass), in metres per second.
  double metresPerSecond() const { return physical() ? kSpeedOfLight / speedOfLight() : 1.; }
  // One time unit, length unit / speed unit, in seconds.
  double seconds() const { return physical() ? metres() / metresPerSecond() : 1.; }
  // One force unit, energy unit / length unit, in newtons.
  double newtons() const { return physical() ? electronVolts() * kElectronVoltJ / metres() : 1.; }

  friend bool operator==(const Units& a, const Units& b) { return a.length == b.length; }
  friend bool operator!=(const Units& a, const Units& b) { return !(a == b); }
};

}  // namespace ef
