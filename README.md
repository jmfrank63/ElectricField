# ElectricField

Electric field lines and equipotentials of point charges, computed with Runge-Kutta methods, including adaptive ones.

A detailed description of the physics is on the computational physics blog: https://compphys.go.ro/electric-field-lines/

![The Dipole preset in the cross-platform GUI](docs/images/gui-dipole.png)

This is the cross-platform port of the original MFC application: the same charge configurations produce
the same field lines and equipotentials, but the project now builds and runs on Windows, Linux and macOS
with nothing but [Zig](https://ziglang.org) and its package manager. The original Windows/MFC version is
preserved in history and on the `v1.0` tag.

## Features

- The 9 preset charge configurations of the original app, each opening in its own tab (they can be open side by side and compute in parallel):

| Preset | Charges (+ / -, position x y) |
|---|---|
| Dipole | +1 (-2, 0), -1 (2, 0) |
| Two Equal Charges | +1 (-2, 0), +1 (2, 0) |
| Two Unequal Charges Same Sign | +1 (-2, 0), +2 (2, 0) |
| Two Unequal Charges Different Signs | +2 (-2, 0), -1 (2, 0) |
| Quadrupole | +1 (-1.5, -1.5), -1 (1.5, -1.5), -1 (-1.5, 1.5), +1 (1.5, 1.5) |
| Four Charges Same Sign | +1 (-3, 0), +1 (-1, 0), +1 (1, 0), +1 (3, 0) |
| Two Dipoles Same Direction | +1 (-3, 0), -1 (-1, 0), +1 (1, 0), -1 (3, 0) |
| Two Dipoles Opposed Direction | +1 (-3, 0), -1 (-1, 0), -1 (1, 0), +1 (3, 0) |
| Parallel Dipoles | +1 (-1.5, -1.5), -1 (1.5, -1.5), +1 (-1.5, 1.5), -1 (1.5, 1.5) |

- 11 integration methods: Euler, Midpoint, Ralston, Heun, RK4, RK3/8 and the adaptive Heun-Euler,
  Bogacki-Shampine, Cash-Karp, Fehlberg and Dormand-Prince methods.
- Field lines per unit charge, equipotentials with an adjustable potential interval, a thread count and
  all draw colours/thicknesses in **View > Options...**; the settings persist between runs and draw
  changes repaint the open tabs immediately.
- **Collections**: organise your configurations into collections. A collection is a single file that
  holds named configurations - **File > Open Collection... (Ctrl+O)** opens one with the native file
  picker (from anywhere), **File > New Collection...** creates one through the save dialog, and
  **File > Save Collection / Save Collection As...** write it back (Ctrl+S or a chosen path). The
  **File > Recent Collections** submenu re-opens the files you worked with lately (the list survives
  restarts; when upgrading from an older version the list is seeded from the session pointer's
  collection, and the list is rewritten on quit - current even without a collection switch). The
  **Original** collection (under `Collections\` in the per-user config directory) holds
  the built-in arrangements. The collection you have open appears in the menu bar's switcher; the
  configuration menu entries (New/Open/Save Configuration...) are greyed out until a collection is
  open - the flow is always *open a collection, then work with its configurations*. Nothing is
  auto-opened at startup. A configuration can be removed from its collection with the visible
  **Remove...** button in the configuration chooser (with confirmation; right-clicking the row works
  too).
- **Save Configuration**: a tab opened from a configuration (or saved with **Save Configuration
  As...**) can write its current charges back into that configuration with **File > Save
  Configuration**; the file on disk updates immediately.
- **Charge size**: the drawn radius of the charges scales from a dot to very large (2-120 px) - set
  it in **View > Options** (Draw tab) or with `options.set charge-size`. The size also drives where
  a charge's field lines start and end (the per-charge seed/hit circles), so resizing a charge
  marks the tab for recalculation (F5, or automatically with **Continuous calculation**). Since
  v2.6 it is the DEFAULT size for new charges and the fallback for charges without a size of
  their own. The charge editor panel's **Couple value and size** checkbox (under the Size row,
  persisted in the options) makes a resize set the charge's value to the size as well (sign
  preserved).
- **Charge editor**: click a charge to select it, drag it with the mouse, nudge it with the arrow keys
  (Shift = bigger steps) or type exact numbers into the editor panel's value/x/y fields with their arrow
  buttons (press and hold to repeat; **+/-** flips the sign; a value of 0 is not allowed - a stepper
  that would land on it continues to the neighbour). The **New charge** section creates a charge
  with any value and position (value 1 by default), double-click empty canvas adds one, Delete removes
  the selected one.
  Every charge also carries a name and its own drawn size (v2.6): edit both in the panel's **Name**
  and **Size** rows (an empty name shows the derived *Charge N*, which is also what hovering the
  charge on the canvas shows as a tooltip), and the selection ring follows the charge's size. Ids are
  stable and never reused after a removal, even across undo/redo. Rename the tab by typing over its
  name at the top of the panel. Charges move in realtime; the drawn lines keep showing the previous
  calculation (the tab is marked *edited*) until you press **Calculate (F5)** - with a per-tab
  integration method selector in the panel and an optional **Continuous calculation** checkbox that
  recomputes automatically after every edit.
- **Zoom and pan**: the mouse wheel zooms at the cursor, the panel's Zoom - / Zoom + / Reset view buttons
  are always at hand, right-drag pans, and the arrow keys pan whenever no charge is selected. The
  calculation adapts to the view: when you zoom in, the field lines hug the charges (the seed circle
  shrinks to a couple of pixels on screen, floored for numerics) and a settled zoom recalculates
  automatically - no white disk is left around them. The zoom-in ceiling is now about 26x (at the
  ceiling the drawn charge dot exactly covers the floored seed circle; the SMALLEST charge size in
  the tab - its own size or the Options default - lowers it accordingly).
- **Your workspace comes back**: the open tabs - including each tab's calculation method, continuous
  calculation, grid settings and any charge edits - are stored per collection when you quit
  (`Sessions\<Collection>.ini`) and restored when you open the collection again. If tabs have changes
  that are not saved to a collection, a prompt asks before quitting, switching or closing collections.
  **Help > Open Configuration Folder** shows where `options.ini`, `configurations.ini`,
  `session.ini`, `Collections\` and `Sessions\` live.

- Export of the current configuration view to **PNG**, **SVG** and **PDF** (File > Export
  Configuration), matching what is on screen - plus **File > Export Collection...**, which renders
  every configuration of the collection into one PDF: one page per configuration, with the names as
  PDF bookmarks.

- Tabs can be closed while they compute; quitting mid-computation is safe. The computation is cancelled
  within a fraction of a second.

### Finite charge radius

Each configuration has a charge radius (the editor panel's **Charge radius** field, the script command
`charge.radius <r>`, the MCP argument `charge_radius`). 0, the default, keeps point charges. Above 0 every
charge becomes a uniformly charged ball of that radius in world units: the field outside is unchanged,
and the canvas outlines each ball. Each ball keeps its uniform charge, and where balls overlap the
charges add. Balls that touch or overlap form one body with one outline, whatever their signs. Field
lines are placed on a body's outer surface in proportion to the field flowing through it: they start
where the field leaves the surface and end where it enters one, and the inside is not drawn. An isolated
ball gets the same number of lines as a point charge.

With a radius above 0 the editor panel offers a **Charge model** (script: `charge.model`, MCP:
`charge_model`):

- **Uniform balls** (the default): as described above. The field outside is the sum of the Coulomb
  fields of the centres, and field lines meet a surface at whatever angle the field has there.
- **Equipotential surface**: the charge of each body shifts over its outer surface until the surface is
  an equipotential, as on a conductor, so every field line ends at a right angle. Only the total charge
  of a body is fixed, and balls that touch share their charge (a +1 touching a -1 neutralises). The
  field inside is zero, and the force acts on a body as a whole. The field is solved numerically; it is
  accurate to about 0.1%, also for balls that almost touch (checked against the exact two-sphere result
  down to a gap of a hundredth of the radius; the bodies CSV table reports the error).

#### Shapes

With the Equipotential surface model, balls can be combined into **shapes**: rigid groups that are
placed, moved and turned as one unit and carry one total charge.

- **Library:** Ball, Eight (two overlapping balls), Chain of three, Triangle and Tetrahedron are built
  in. Their sizes follow the charge radius.
- **Placing:** under *New charge*, pick a shape instead of *Single charge*, set the total charge
  (Value) and the position, and press *Add shape*. A total of 0 is allowed: a neutral body still gets
  polarised by its neighbours.
- **Editing:** dragging any ball of a shape moves the whole shape; the X/Y/Z buttons next to the turn
  step rotate it about its own centre; Value edits its total charge; Remove deletes it as a whole.
- **Custom shapes:** select a ball and use *Save as shape* to keep the body it belongs to (all balls
  that touch) under a name. Custom shapes are stored in `Shapes.ini` in the user folder and appear in
  the list next to the built-in ones.
- Scripts: `shape.insert`, `shape.rotate`, `shape.save`.

The surface charge of a shape is not stored with it, because it changes with every neighbour; it is
solved for the whole configuration, once per arrangement, and reused until something moves.

The radius and the charge model are saved with the
configuration and the open tabs.

### 3D

Every charge has a z coordinate (the **Z** field in the editor panel, `charge.z` in scripts, `z` in the
MCP server), and each tab has a view angle: drag **View angle** in the editor panel, or hold **Alt** and
drag on the canvas, to turn the camera (yaw and pitch, orthographic, about the origin). The whole scene turns
with it at once; no new calculation is needed. Dragging a charge moves it in the plane of the screen at
any view angle.

A configuration with a charge off the plane, or with a turned view, is computed in 3D: field lines start
evenly spread over a sphere around each source charge and are traced in space. The 3D view is drawn in
space, back to front:

- **Balls** are shaded spheres and hide what lies behind them; a line that passes in front is drawn over
  the ball.
- **Lines** get thinner and paler with distance.
- **Equipotentials** are surfaces in space; drawn is their cut with one plane, z = const through the
  centre of the charges (the mean of their positions). The plane is shown as a tinted sheet with a unit
  grid and turns with the scene; what lies behind it takes its tint, and a ring marks where it cuts a
  ball.
- **Axes:** a small x/y/z triad in the lower left corner shows how the scene is turned.

The view stays orthographic, so equal lengths stay equal on screen. A planar configuration seen from
the front uses the original 2D pipeline unchanged. z and the view angle are saved with the configuration
and the open tabs.

`ef/forces.hpp` gives the force on every charge and the interaction energy of the system.

### Numbers as CSV

**File > Export Configuration > CSV...** (script: `export.csv <path>`, MCP: `export_csv`) writes three
tables for the calculated configuration:

- `<name>.csv`: one row per point of every field line and equipotential, with `x, y, z`, the position on
  screen, the potential, the field vector and its magnitude, and the field direction as azimuth and
  elevation in degrees.
- `<name>-bodies.csv`: one row per body (balls that touch or overlap), with its net charge, dipole
  moment, and the field flux leaving and entering its surface.
- `<name>-charges.csv`: one row per charge, with its position, the melted body it belongs to, the
  potential and field of the other charges at its centre, the force on it, the view angles and the
  interaction energy of the system.

### Motion (physics core; not in the application yet)

The core can move charges forward in time under their mutual electric forces (`ef/motion.hpp`). This is
classical mechanics and nothing else: no radiation, no magnetic force and no speed limit.

- Every charge has a **mass** (in electron masses, default 1) and a **velocity** in space (default 0).
- Moving charges are never points. They are uniformly charged balls of radius R, and a configuration
  without a ball radius is moved with the minimal radius 1. Two balls that meet bounce elastically by
  default: they are hard and never overlap, the normal part of their relative velocity reverses and the
  tangential part continues, so momentum and kinetic energy are kept. A pair the electric force presses
  together rests at contact instead of rattling. Setting
  `MotionSettings::contact = ContactRule::PassThrough` keeps the older behaviour, where the finite
  overlap force lets the balls pass through each other. Rigid shapes and the equipotential-surface model
  do not move yet.
- Any of the 11 Runge-Kutta methods does the stepping. The adaptive ones shorten the step when charges
  come close. Their tolerance is measured against the smallest distance between two charges and against
  their typical speed, so it means the same in any units.
- An adaptive run stops and says so (`MotionStop::Unresolved`) if no step is small enough for the
  tolerance. Only an extremely small ball radius can cause that.

A configuration can say how long one world unit is (`ef/units.hpp`): bare as before, femtometres or
picometres. Charge is counted in elementary charges and mass in electron masses, so the units of energy,
time, speed and force follow. Two elementary charges 100 pm apart have an energy of 14.4 eV.

`tests/test_motion.cpp` and `tests/test_units.cpp` check this. Two opposite charges circle each other
for 1,000 turns, come back to within 0.0001 of the start point after every turn and keep their energy to
2 parts in 100 million; two balls that meet bounce with their energy kept, and three balls that pass
through each other (the comparison setting) keep energy, momentum and angular momentum.

## Building

You need [Zig 0.17](https://ziglang.org/download/) - no other toolchain, no Visual Studio. SDL3 and Dear
ImGui are fetched automatically on the first build.

```sh
zig build          # build everything: the GUI app, ef-cli, ef-mcp and the tests
zig build run      # build and start the application
zig build test     # run the unit tests (physics core, app logic, render paths)
zig build smoke    # headless start-up and tab-lifecycle check of the GUI (used by CI)
```

The core, the app logic and `ef-cli` are plain C++17 built with the Zig compiler; `-Dgui=false` builds
only that GUI-free part and fetches no GUI dependency at all.

### Installers

Tagged releases publish native installers on the GitHub Releases page:

- Linux x86-64: Debian/Ubuntu `.deb` package
- macOS Apple silicon: `.dmg` app bundle (drag Electric Field into Applications)
- Windows x86-64: per-user `.exe` setup installer (no administrator access needed)

Install the Linux package with `sudo apt install ./ElectricField_<version>_amd64.deb`; open the
macOS disk image and drag the app to Applications; run the Windows setup executable.

Each package is built and smoke-tested in CI. Releases are created by pushing a version tag
matching the version in `build.zig.zon` (for example, `v0.1.0`). The macOS app and Windows
installer are currently unsigned; macOS may require opening the app through Finder's security
prompt, and Windows SmartScreen may show a warning.

### Headless command-line modes

```sh
ElectricField --smoke                 # headless GUI start-up check (dummy video driver)
ElectricField --screenshot <slug> <out.png> [--size WxH] [--scale k] [--modal about|chooser]
ElectricField --export <dir>          # export the Dipole as PNG + SVG + PDF (byte-equal to ef-cli's output)
ef-cli --list                         # the 9 preset slugs
ef-cli --preset quadrupole --png q.png --svg q.svg
ef-cli --all --out-dir parity-out --expect tools/parity/expected-counts.csv
```

`ef-cli` renders any preset without a display. CI uses it on Windows, Linux and macOS as a parity oracle:
the committed `tools/parity/expected-counts.csv` pins the number of charges, field lines and
equipotentials per preset, and the GUI's export is checked to be byte-identical to it. The
`docs/baseline/mfc/` images were rendered by the original MFC application and are the visual reference
for the port.

### MCP server for agents

`ef-mcp` exposes the simulation to AI agents over the Model Context Protocol: list presets and
methods, evaluate the field at points, compute field lines and render PNG, SVG or PDF images, all
headless. It is included in the installers. To connect it to Claude Code:

```sh
claude mcp add electric-field -- /path/to/ef-mcp
```

See [docs/mcp.md](docs/mcp.md) for the install paths and the tool reference.

### Command API

Every menu entry and every editor/collection operation is callable through a text command interface
(`docs/api.md` has the full reference). Scripts run the real application headlessly - what a script
does is what a user clicking through the UI does:

```sh
ElectricField --script scenario.efscript --user-dir sandbox --out results.txt
```

```text
# scenario.efscript
collection.new sandbox-collection
tab.new-empty
app.wait-done
charge.move 0 1 0
editor.undo
app.expect charges=1,0,0
collection.save
app.quit
```

`app.state` dumps the full UI state (collection, open tabs, charges, grid, view) and `app.expect`
asserts against it - the same mechanism the CI script tests in `tests/scripts/` use on all three OSes.

## Options and configuration files

Everything lives in the per-user config directory (`SDL_GetPrefPath("ElectricField", "ElectricField")`):

- Windows: `%APPDATA%\ElectricField\ElectricField\`
- Linux: `$XDG_CONFIG_HOME/ElectricField/ElectricField/` (usually `~/.config/...`)
- macOS: `~/Library/Application Support/ElectricField/ElectricField/`

- `options.ini` - computation and draw options; colours as `#RRGGBB`, the integration method by name
  (`euler`, `midpoint`, `ralston`, `heun`, `rk4`, `rk3per8`, `adaptive-heun-euler`,
  `adaptive-bogacki-shampine`, `adaptive-cash-karp`, `adaptive-fehlberg`, `adaptive-dormand-prince`).
  A missing or invalid file falls back to the defaults per setting.
- `configurations.ini` - the pre-collections user configurations (kept for reference; imported into the
  Original collection on first run of v2.2 or later).
- `Collections\<Name>.ini` (or any path you pick) - a COLLECTION FILE: sections [configuration "Name"]
  with `charge = value, x, y, sizePx, id, name` lines (since v2.6 each charge also stores its own
  drawn radius, stable id and editable name; legacy 3-field lines still load - size 0 = the Options
  default, no id, derived name). The file you have open is the working collection;
  **File > Save Collection / Save Collection As...** write it. `options.ini` also stores `chargeSize`
  (v2.5): the drawn charge radius, 2-120 px (legacy sizes below 2 px upgrade to 2), and `coupleValueSize`: the value-and-size
  coupling.

- `session.ini` - a pointer to the last-opened collection plus the recently opened collection files
  (`recent` lines, the Recent Collections menu); the open tabs of each collection live in
  `Sessions\<Collection>.ini` (title, preset source, per-tab method, continuous-calculation flag,
  grid settings, charges - each with its size, id and name since v2.6) and are restored when that
  collection is opened.

## Project layout

- `src/core/ef/` - the physics and scene core (std-only): field/potential, Runge-Kutta integrators,
  seeds and tracers, compute sessions, scene building, SVG backend, forces, units and motion.
- `src/app/` - GUI-free application logic: the tab model over compute sessions, pure UI decisions, the
  options/configuration/session models, the editor rules.
- `src/render/` - Dear ImGui painter and the offscreen PNG export shared by the GUI and `ef-cli`.
- `src/gui/` - the SDL3 + Dear ImGui application (window, menus, tabs, canvas, dialogs).
- `src/cli/` - `ef-cli`, the headless renderer and CI parity oracle.
- `src/mcp/` - `ef-mcp`, the Model Context Protocol server for agents.
- `tests/`, `tests_gui/` - doctest suites (the GUI-free ones run without any display or GUI dependency).
- `tools/parity/` - the committed line-count expectations.
- `assets/` - application icons.

## CI

Every push is built and tested on `windows-x64`, `linux-x64` and `macos-arm64`, plus a Linux
ThreadSanitizer job. The pipeline runs the unit tests, the headless GUI smoke, the 9-preset parity check,
a screenshot/export comparison against the `ef-cli` oracle and a guard that keeps the tree free of the
old MFC/Win32/GDI code.

## Credits

- Original application and physics: Adrian Roman (https://compphys.go.ro/electric-field-lines/)
- Cross-platform port: Johannes Maria Frank (https://github.com/jmfrank63/ElectricField)

Licensed under the GNU General Public License v3.0 - see [LICENSE](LICENSE).

## Editor details (v2.3)

- **Collections in the title**: the window title shows the collection you are working in, plus the active
  tab.
- **Removing configurations**: right-click a configuration in the New chooser to remove it from the
  collection (with confirmation; open tabs are not affected).
- **Esc reverts**: while a tab shows the *edited* marker, Esc restores the charges of the last
  calculation. **Edit > Undo (Ctrl+Z) / Redo (Ctrl+Y)** steps through charge and method changes.
- **Grid**: the panel's Grid section enables snapping and/or drawing independently, switches between
  Cartesian and polar grids and an intersections-only display, and lets you place the grid origin and
  set the spacing. Grid lines are light green; intersection dots (when shown) are a distinct colour.
  With snapping on, dragged, added and typed positions land on the grid.
