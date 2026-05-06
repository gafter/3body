// Canvas renderer with pan/zoom/rotate transform and trail buffers.
//
// Coordinate conventions:
//   World coords are math-y-up (i.e., +y points up).
//   Canvas coords are screen-y-down. The view transform handles the flip.

export class View {
  constructor() {
    this.centerX = 0;
    this.centerY = 0;
    this.zoom = 8;        // pixels per world unit
    this.theta = 0;       // radians (counter-clockwise rotation in world frame)
    this.canvasW = 0;
    this.canvasH = 0;
  }

  reset() {
    this.centerX = 0;
    this.centerY = 0;
    this.zoom = 8;
    this.theta = 0;
  }

  // World (x,y) -> screen (px,py).
  worldToScreen(x, y) {
    const dx = x - this.centerX;
    const dy = y - this.centerY;
    const c = Math.cos(this.theta);
    const s = Math.sin(this.theta);
    const xr = dx * c - dy * s;
    const yr = dx * s + dy * c;
    return {
      x: this.canvasW * 0.5 + xr * this.zoom,
      y: this.canvasH * 0.5 - yr * this.zoom,
    };
  }

  // Screen -> world inverse.
  screenToWorld(px, py) {
    const xr = (px - this.canvasW * 0.5) / this.zoom;
    const yr = (this.canvasH * 0.5 - py) / this.zoom;
    const c = Math.cos(-this.theta);
    const s = Math.sin(-this.theta);
    const dx = xr * c - yr * s;
    const dy = xr * s + yr * c;
    return { x: dx + this.centerX, y: dy + this.centerY };
  }

  // Multiply zoom by `factor`, anchored at screen point (px,py).
  zoomAt(factor, px, py) {
    const w = this.screenToWorld(px, py);
    this.zoom = Math.max(0.01, Math.min(1e6, this.zoom * factor));
    const wAfter = this.screenToWorld(px, py);
    this.centerX += w.x - wAfter.x;
    this.centerY += w.y - wAfter.y;
  }

  // Pan by (dxScreen, dyScreen) pixels (i.e., the world point under the
  // cursor stays under the cursor).
  panByScreen(dxScreen, dyScreen) {
    // dxScreen at zoom z corresponds to dxScreen/z world units in the
    // post-rotate frame; rotate back to world.
    const z = this.zoom;
    const xr = dxScreen / z;
    const yr = -dyScreen / z;  // y-flip
    const c = Math.cos(-this.theta);
    const s = Math.sin(-this.theta);
    const dx = xr * c - yr * s;
    const dy = xr * s + yr * c;
    this.centerX -= dx;
    this.centerY -= dy;
  }

  // Rotate by dTheta around screen point (px,py).
  rotateAround(dTheta, px, py) {
    const w = this.screenToWorld(px, py);
    this.theta += dTheta;
    const wAfter = this.screenToWorld(px, py);
    this.centerX += w.x - wAfter.x;
    this.centerY += w.y - wAfter.y;
  }

  // Body-screen radius given mass.
  bodyRadiusPx(mass) {
    // Visual radius scales with cube-root of mass; floor at 2px.
    return Math.max(2.0, 2.0 + 1.6 * Math.cbrt(mass));
  }
}

export class Renderer {
  constructor(canvas, view) {
    this.canvas = canvas;
    this.ctx = canvas.getContext('2d');
    this.view = view;
    this.bodies = [];
    this.lastBodies = [];   // previous snapshot for interpolation/trails
    this.trails = new Map(); // id -> array of {x,y}
    this.maxTrailLen = 600;
    this.showTrails = true;
    this.showVelocities = false;
    this.selectedId = null;
    this.hoveredId = null;
    this._dpr = 1;
    this._frame = 0;
    this._fpsLast = performance.now();
    this._fpsCount = 0;
    this.fps = 0;
  }

  resize() {
    const dpr = window.devicePixelRatio || 1;
    this._dpr = dpr;
    const r = this.canvas.getBoundingClientRect();
    this.canvas.width = Math.floor(r.width * dpr);
    this.canvas.height = Math.floor(r.height * dpr);
    this.view.canvasW = r.width;
    this.view.canvasH = r.height;
  }

  setBodies(bodies) {
    this.lastBodies = this.bodies;
    this.bodies = bodies;

    const seen = new Set();
    for (const b of bodies) {
      seen.add(b.id);
      let trail = this.trails.get(b.id);
      if (!trail) {
        trail = [];
        this.trails.set(b.id, trail);
      }
      trail.push({ x: b.x, y: b.y });
      if (trail.length > this.maxTrailLen) trail.shift();
    }
    for (const id of [...this.trails.keys()]) {
      if (!seen.has(id)) this.trails.delete(id);
    }
  }

  clearTrails() {
    this.trails.clear();
  }

  // Find body whose draw circle contains screen point (px,py).
  bodyAtScreen(px, py) {
    let best = null;
    let bestD = Infinity;
    for (const b of this.bodies) {
      const s = this.view.worldToScreen(b.x, b.y);
      const r = this.view.bodyRadiusPx(b.m);
      const dx = s.x - px;
      const dy = s.y - py;
      const d2 = dx * dx + dy * dy;
      const hitR = r + 4;  // slop for usability
      if (d2 <= hitR * hitR && d2 < bestD) {
        bestD = d2;
        best = b;
      }
    }
    return best;
  }

  draw() {
    const ctx = this.ctx;
    const dpr = this._dpr;
    const W = this.view.canvasW;
    const H = this.view.canvasH;

    ctx.save();
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, W, H);

    // Background grid in world coordinates.
    this._drawGrid(ctx);

    // Trails.
    if (this.showTrails) {
      for (const b of this.bodies) {
        const trail = this.trails.get(b.id);
        if (!trail || trail.length < 2) continue;
        ctx.beginPath();
        let started = false;
        for (let i = 0; i < trail.length; i++) {
          const p = trail[i];
          const s = this.view.worldToScreen(p.x, p.y);
          if (!started) { ctx.moveTo(s.x, s.y); started = true; }
          else ctx.lineTo(s.x, s.y);
        }
        ctx.strokeStyle = withAlpha(b.color, 0.45);
        ctx.lineWidth = 1.2;
        ctx.stroke();
      }
    }

    // Bodies.
    for (const b of this.bodies) {
      const s = this.view.worldToScreen(b.x, b.y);
      const r = this.view.bodyRadiusPx(b.m);
      ctx.beginPath();
      ctx.arc(s.x, s.y, r, 0, Math.PI * 2);
      ctx.fillStyle = b.color;
      ctx.fill();

      if (b.id === this.selectedId) {
        ctx.strokeStyle = '#ffffff';
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.arc(s.x, s.y, r + 4, 0, Math.PI * 2);
        ctx.stroke();
      } else if (b.id === this.hoveredId) {
        ctx.strokeStyle = 'rgba(255,255,255,0.5)';
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.arc(s.x, s.y, r + 3, 0, Math.PI * 2);
        ctx.stroke();
      }

      if (this.showVelocities) {
        const tip = this.view.worldToScreen(b.x + b.vx, b.y + b.vy);
        ctx.beginPath();
        ctx.moveTo(s.x, s.y);
        ctx.lineTo(tip.x, tip.y);
        ctx.strokeStyle = withAlpha(b.color, 0.7);
        ctx.lineWidth = 1.5;
        ctx.stroke();
        // Arrowhead.
        const ang = Math.atan2(tip.y - s.y, tip.x - s.x);
        const ah = 5;
        ctx.beginPath();
        ctx.moveTo(tip.x, tip.y);
        ctx.lineTo(tip.x - ah * Math.cos(ang - 0.5), tip.y - ah * Math.sin(ang - 0.5));
        ctx.moveTo(tip.x, tip.y);
        ctx.lineTo(tip.x - ah * Math.cos(ang + 0.5), tip.y - ah * Math.sin(ang + 0.5));
        ctx.stroke();
      }
    }

    // Compass / orientation marker so rotation is visible.
    this._drawCompass(ctx);

    ctx.restore();

    // FPS counter.
    this._frame++;
    this._fpsCount++;
    const now = performance.now();
    if (now - this._fpsLast > 500) {
      this.fps = (this._fpsCount * 1000) / (now - this._fpsLast);
      this._fpsLast = now;
      this._fpsCount = 0;
    }
  }

  _drawGrid(ctx) {
    const W = this.view.canvasW;
    const H = this.view.canvasH;
    // Choose grid spacing so spacing-in-pixels is ~50px.
    const targetPx = 50;
    let spacing = Math.pow(10, Math.round(Math.log10(targetPx / this.view.zoom)));
    // Snap to 1, 2, 5 * 10^k.
    const ratio = (targetPx / this.view.zoom) / spacing;
    if (ratio > 5) spacing *= 10;
    else if (ratio > 2) spacing *= 5;
    else if (ratio > 1) spacing *= 2;

    // Draw grid lines that intersect the viewport. Find min/max world x,y
    // by transforming the four screen corners.
    const corners = [
      this.view.screenToWorld(0, 0),
      this.view.screenToWorld(W, 0),
      this.view.screenToWorld(W, H),
      this.view.screenToWorld(0, H),
    ];
    const xs = corners.map(p => p.x);
    const ys = corners.map(p => p.y);
    const xMin = Math.min(...xs), xMax = Math.max(...xs);
    const yMin = Math.min(...ys), yMax = Math.max(...ys);

    ctx.strokeStyle = 'rgba(120, 140, 200, 0.06)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    const xStart = Math.floor(xMin / spacing) * spacing;
    const xEnd = Math.ceil(xMax / spacing) * spacing;
    const yStart = Math.floor(yMin / spacing) * spacing;
    const yEnd = Math.ceil(yMax / spacing) * spacing;
    for (let x = xStart; x <= xEnd; x += spacing) {
      const a = this.view.worldToScreen(x, yMin);
      const b = this.view.worldToScreen(x, yMax);
      ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y);
    }
    for (let y = yStart; y <= yEnd; y += spacing) {
      const a = this.view.worldToScreen(xMin, y);
      const b = this.view.worldToScreen(xMax, y);
      ctx.moveTo(a.x, a.y); ctx.lineTo(b.x, b.y);
    }
    ctx.stroke();

    // Origin marker.
    const o = this.view.worldToScreen(0, 0);
    ctx.strokeStyle = 'rgba(160, 200, 255, 0.18)';
    ctx.beginPath();
    ctx.moveTo(o.x - 8, o.y); ctx.lineTo(o.x + 8, o.y);
    ctx.moveTo(o.x, o.y - 8); ctx.lineTo(o.x, o.y + 8);
    ctx.stroke();
  }

  _drawCompass(ctx) {
    // Small "N" indicator in the corner showing world +y direction.
    const cx = 40;
    const cy = this.view.canvasH - 40;
    const r = 18;

    // World +y direction in screen coords:
    const o = { x: cx, y: cy };
    // direction of world +y when projected: rotate (0,1) by -theta in world,
    // then y-flip. equivalent: use worldToScreen(0,0)->worldToScreen(0,1) as
    // a unit vector.
    const a = this.view.worldToScreen(0, 0);
    const b = this.view.worldToScreen(0, 1);
    const dx = b.x - a.x;
    const dy = b.y - a.y;
    const len = Math.hypot(dx, dy) || 1;
    const ux = dx / len, uy = dy / len;

    ctx.strokeStyle = 'rgba(180, 200, 240, 0.5)';
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.arc(cx, cy, r, 0, Math.PI * 2);
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(cx, cy);
    ctx.lineTo(cx + ux * (r - 2), cy + uy * (r - 2));
    ctx.strokeStyle = 'rgba(255, 200, 120, 0.9)';
    ctx.lineWidth = 2;
    ctx.stroke();
    ctx.fillStyle = 'rgba(220, 230, 250, 0.7)';
    ctx.font = '10px ui-monospace, monospace';
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText('+y', cx + ux * (r + 8), cy + uy * (r + 8));
  }
}

function withAlpha(hexColor, alpha) {
  // Accept #rgb, #rrggbb, or rgba/rgb strings.
  if (hexColor.startsWith('#')) {
    let r, g, b;
    if (hexColor.length === 4) {
      r = parseInt(hexColor[1] + hexColor[1], 16);
      g = parseInt(hexColor[2] + hexColor[2], 16);
      b = parseInt(hexColor[3] + hexColor[3], 16);
    } else {
      r = parseInt(hexColor.slice(1, 3), 16);
      g = parseInt(hexColor.slice(3, 5), 16);
      b = parseInt(hexColor.slice(5, 7), 16);
    }
    return `rgba(${r}, ${g}, ${b}, ${alpha})`;
  }
  return hexColor;
}
