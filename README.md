# 3body — N-Body Gravity Simulation

A 2D n-body orbital mechanics simulator for small _n_ (n &lt; 50), with a C++
WebSocket server running an adaptive high-accuracy integrator and a JavaScript
browser client that renders bodies on a `<canvas>` with pan, zoom, and rotation
of the view.

## Features

- Adaptive Dormand-Prince RK5(4) integrator with PI step-size control.
- No softening, no collisions — true Newtonian point-mass gravity (G = 1).
- Energy and angular momentum diagnostics shown live so numerical drift is
  visible.
- Random initialization with a chosen number of bodies (and reproducible seed).
- Built-in scenarios: figure-8, binary + planet, Lagrange equilateral triangle,
  Pythagorean problem, Plummer cluster.
- Interactive UI: select / drag / add / delete bodies; inspector panel for the
  selected body; trail and velocity-arrow toggles.
- View transform: scroll to zoom, drag to pan, shift+drag to rotate.
- Run / pause / step / reset, with adjustable speed multiplier.

## Build

Requires CMake &ge; 3.20 and a C++20 compiler (GCC 12+, Clang 15+).

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Dependencies (`uWebSockets`, `nlohmann/json`, `Catch2`) are fetched
automatically by CMake at configure time.

## Run

```bash
./build/server/3body-server --port 8080
```

Then open <http://localhost:8080/> in a browser. The server serves the static
client and accepts WebSocket connections on the same port.

## Test

```bash
ctest --test-dir build --output-on-failure
```

## Layout

- `server/` — C++ simulation engine, WebSocket server, and tests.
- `client/` — Static HTML / CSS / vanilla JS UI.
