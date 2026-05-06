# 3body — design notes

Working design document for the n-body simulation.

## Goals

- 2D gravity simulation, n &lt; 50.
- Educational illustration of orbital mechanics.
- Sophisticated enough that energy/angular-momentum drift is small even for
  long runs.
- C++ engine, JS browser UI.

## Architecture

Native C++ process exposes a single port that:

1. Serves the static client (`/`, `/index.html`, `/style.css`, `/js/*.js`).
2. Upgrades `/ws` to a WebSocket and streams JSON simulation snapshots at a
   fixed wall-clock cadence (60 Hz) while accepting client control messages.

The simulation runs on a dedicated worker thread inside the server process.
Snapshots are taken under a mutex; the network thread copies the snapshot to
each client.

```
+---------- browser ----------+              +-------- C++ server --------+
|  Canvas2D renderer          |              |  WebSocket endpoint        |
|  pan / zoom / rotate        |  JSON / WS   |  serves static files       |
|  controls + inspector       | <----------> |  Simulation (DOPRI5(4))    |
|  WebSocket client           |              |  Scenarios + RNG init      |
+-----------------------------+              +-----------------------------+
```

## Physics

- Direct O(n^2) pairwise gravity. With n &lt; 50 this is trivially fast.
- G = 1 in natural units. Random scenarios pick masses ~ U[0.5, 5], positions
  in a [-50, 50]^2 box, and velocities scaled so the system is roughly virial.
- COM velocity subtracted at init so the center of mass is stationary in the
  display frame.
- No softening, no collisions; bodies can slingshot to escape, which is
  correct Newtonian behavior for point masses.
- Energy `E = sum_i 0.5 m_i v_i^2 - sum_{i&lt;j} G m_i m_j / r_{ij}` and
  angular momentum `L_z = sum_i m_i (x_i v_{y,i} - y_i v_{x,i})` are computed
  per snapshot for diagnostics.

## Integrator: Dormand-Prince RK5(4)

Standard explicit embedded Runge-Kutta with FSAL (first-same-as-last). 7
stages, gives 5th-order solution and embedded 4th-order estimate; difference
is the local error estimate.

State vector is `y = [x_1, y_1, ..., x_n, y_n, vx_1, vy_1, ..., vx_n, vy_n]`,
size 4n. Right-hand side is the standard Newtonian gravity force divided by
mass.

PI step-size controller (Gustafsson):

```
err_norm = sqrt(mean((y_err / (atol + rtol * max(|y|, |y_new|)))^2))
factor   = safety * (1/err_norm)^(0.7/p) * (err_prev/err_norm)^(0.4/p),  p = 5
h_new    = clamp(h * factor, h*minScale, h*maxScale)
```

Defaults: `rtol = 1e-9`, `atol = 1e-12`, `safety = 0.9`, `minScale = 0.2`,
`maxScale = 5`.

## Wall-clock loop

The simulation worker maintains `simTime` and steps until
`simTime &gt;= targetSimTime`, where `targetSimTime` advances at
`speedMultiplier * realTime`. Pause sets `speedMultiplier = 0`. The adaptive
step size is whatever DOPRI5 chose; the loop just keeps calling `step()`
until the target is reached, capped at e.g. 1000 sub-steps per snapshot to
prevent runaway during pathological close encounters (the encounter shrinks
`h` so much that real time advances faster than sim time — that's fine, we
report the slowdown in the HUD).

## Protocol

JSON over WebSocket. Messages have a `type` field.

### client → server

```json
{"type":"load","scenario":"random","n":10,"seed":42}
{"type":"load","scenario":"figure8"}
{"type":"setSpeed","multiplier":1.0}
{"type":"pause"}
{"type":"resume"}
{"type":"step","dtSim":0.1}
{"type":"reset"}
{"type":"addBody","x":0,"y":0,"vx":0,"vy":0,"m":1}
{"type":"editBody","id":3,"vx":0.1}
{"type":"removeBody","id":3}
```

### server → client

Snapshot at 60 Hz:

```json
{
  "type":"state",
  "t": 12.345,
  "speed": 1.0,
  "bodies":[{"id":0,"x":0,"y":0,"vx":0,"vy":0,"m":1,"color":"#7af"}],
  "energy": -1.234,
  "angMom": 0.5,
  "stepCount": 4567,
  "lastDt": 0.0123
}
```

Errors:

```json
{"type":"error","msg":"unknown scenario"}
```

## UI / view transform

Affine transform from world to screen coords:

```
S = canvasCenter + R(theta) * S(zoom) * (W - pan)
```

Mouse wheel: `zoom *= exp(0.1 * delta)`, anchored at the cursor (we adjust
`pan` so the world point under the cursor stays fixed).
Drag: `pan -= R^{-1} S^{-1} dragVector`.
Shift+drag: rotation around the cursor.

## Scenarios

- `random(n, seed)`: random masses, positions, velocities; COM zeroed.
- `figure8()`: Chenciner-Montgomery; 3 equal masses on the famous closed
  orbit. (Initial conditions are well-known constants.)
- `binaryPlanet()`: two close stars + one distant planet.
- `lagrangeTriangle()`: 3 equal masses at vertices of an equilateral
  triangle, rotating; this is an exact equilibrium.
- `pythagorean()`: classical 3-4-5 problem; chaotic; one body usually escapes.
- `plummerCluster(n, seed)`: stars sampled from a Plummer model with virial
  velocities. Looks like a small star cluster.

## File layout

```
3body/
  CMakeLists.txt
  README.md
  .gitignore
  tmp/design.md            # this file (gitignored)
  server/
    CMakeLists.txt
    src/
      main.cpp
      Body.h
      Vec2.h
      Simulation.{h,cpp}
      Integrator.{h,cpp}
      Scenarios.{h,cpp}
      Server.{h,cpp}
    tests/
      CMakeLists.txt
      test_integrator.cpp
      test_simulation.cpp
      test_scenarios.cpp
  client/
    index.html
    style.css
    js/
      main.js
      network.js
      renderer.js
      input.js
      ui.js
```

## Open questions / future work

- Binary protocol (e.g. flat float32 array) if JSON snapshot size becomes a
  bottleneck. For n &lt; 50 it isn't.
- WebGL renderer for prettier trails and millions of trail points. Canvas2D
  is plenty for the educational range.
- Save/load arbitrary scenarios as JSON files.
