// Application bootstrap. Glues together Network, View, Renderer, Input, UI.

import { Network } from './network.js';
import { View, Renderer } from './renderer.js';
import { InputHandler } from './input.js';
import { UI } from './ui.js';

class App {
  constructor() {
    this.canvas = document.getElementById('canvas');
    this.view = new View();
    this.renderer = new Renderer(this.canvas, this.view);
    this.ui = new UI(this);
    this.input = new InputHandler(this.canvas, this.view, this.renderer, this);

    this.selectedId = null;
    this.followCom = false;
    this.lastState = null;
    this.lastFrameTime = performance.now();

    const wsUrl = (location.protocol === 'https:' ? 'wss://' : 'ws://') +
                  location.host + '/ws';
    this.net = new Network(wsUrl);
    this.net.addEventListener('open', () => {
      this.ui.setConnected(true);
      this.net.send({ type: 'scenarios' });
    });
    this.net.addEventListener('close', () => this.ui.setConnected(false));
    this.net.addEventListener('msg', (e) => this._onMessage(e.detail));

    window.addEventListener('resize', () => this.renderer.resize());
    this.renderer.resize();

    requestAnimationFrame(() => this._frame());
  }

  _onMessage(msg) {
    if (msg.type === 'state') {
      const wasEmpty = this.lastState === null || this.lastState.bodies.length === 0;
      this.lastState = msg;
      this.renderer.setBodies(msg.bodies);
      if (wasEmpty && msg.bodies.length > 0) {
        // First state of a new scenario: fit view and clear trails / baselines.
        this.fitView();
        this.renderer.clearTrails();
        this.ui.resetEnergyBaseline();
      }
      if (this.followCom) {
        this.view.centerX = msg.comX;
        this.view.centerY = msg.comY;
      }
    } else if (msg.type === 'scenarios') {
      this.ui.setScenarios(msg.names);
      const sel = document.getElementById('scenario');
      sel.value = 'random';
    } else if (msg.type === 'error') {
      this.ui.showError(msg.msg);
    }
  }

  _frame() {
    this.renderer.draw();
    if (this.lastState) this.ui.updateState(this.lastState, this.renderer.fps);
    requestAnimationFrame(() => this._frame());
  }

  // ----- Actions invoked from UI / Input -----

  loadScenario(name, n, seed) {
    this.net.send({ type: 'load', scenario: name, n, seed, autoStart: true });
    this.selectedId = null;
    this.lastState = null;
    this.renderer.clearTrails();
    this.ui.resetEnergyBaseline();
  }

  togglePause() { this.net.send({ type: 'togglePause' }); }
  step(dt) { this.net.send({ type: 'step', dtSim: dt }); }
  setSpeed(m) { this.net.send({ type: 'setSpeed', multiplier: m }); }
  resetIntegrator() { this.net.send({ type: 'reset' }); }

  addBody(b) { this.net.send({ type: 'addBody', ...b }); }
  editBody(id, fields) { this.net.send({ type: 'editBody', id, ...fields }); }
  removeBody(id) {
    this.net.send({ type: 'removeBody', id });
    if (this.selectedId === id) this.selectedId = null;
  }

  selectBody(id) {
    this.selectedId = id;
    this.renderer.selectedId = id;
  }

  fitView() {
    if (!this.lastState || this.lastState.bodies.length === 0) {
      this.view.reset();
      return;
    }
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const b of this.lastState.bodies) {
      if (b.x < minX) minX = b.x;
      if (b.x > maxX) maxX = b.x;
      if (b.y < minY) minY = b.y;
      if (b.y > maxY) maxY = b.y;
    }
    const cx = 0.5 * (minX + maxX);
    const cy = 0.5 * (minY + maxY);
    const w = Math.max(maxX - minX, 1);
    const h = Math.max(maxY - minY, 1);
    const margin = 1.4;
    const zoomX = this.view.canvasW / (w * margin);
    const zoomY = this.view.canvasH / (h * margin);
    this.view.centerX = cx;
    this.view.centerY = cy;
    this.view.zoom = Math.max(0.5, Math.min(zoomX, zoomY));
    this.view.theta = 0;
  }
}

new App();
