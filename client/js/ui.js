// Sidebar / HUD wiring. The UI module observes the App's state and forwards
// user actions back to the App.

export class UI {
  constructor(app) {
    this.app = app;
    this.scenarios = [];
    this.energy0 = null;     // baseline energy at start of current scenario
    this.angMom0 = null;
    this.lastT = 0;

    this._wireControls();
  }

  setScenarios(names) {
    this.scenarios = names;
    const sel = document.getElementById('scenario');
    sel.innerHTML = '';
    for (const n of names) {
      const opt = document.createElement('option');
      opt.value = n;
      opt.textContent = formatScenarioName(n);
      sel.appendChild(opt);
    }
  }

  setConnected(connected) {
    const el = document.getElementById('connStatus');
    el.textContent = connected ? 'connected' : 'disconnected';
    el.classList.toggle('connected', connected);
    el.classList.toggle('disconnected', !connected);
  }

  showError(msg) {
    const el = document.getElementById('message');
    el.textContent = msg;
    el.classList.remove('hidden');
    clearTimeout(this._errTimer);
    this._errTimer = setTimeout(() => el.classList.add('hidden'), 4000);
  }

  // Update HUD and inspector with the latest server state.
  updateState(state, fps) {
    document.getElementById('hT').textContent = state.t.toFixed(3);
    document.getElementById('hN').textContent = state.bodies.length;
    document.getElementById('hE').textContent = formatNum(state.energy);
    document.getElementById('hL').textContent = formatNum(state.angMom);
    if (this.energy0 === null && state.t === 0 && state.bodies.length > 0) {
      this.energy0 = state.energy;
      this.angMom0 = state.angMom;
    }
    if (state.t < this.lastT * 0.5) {
      // Likely a load/reset; refresh baselines.
      this.energy0 = state.energy;
      this.angMom0 = state.angMom;
    }
    this.lastT = state.t;
    if (this.energy0 !== null && Math.abs(this.energy0) > 1e-12) {
      const dE = (state.energy - this.energy0) / Math.abs(this.energy0);
      document.getElementById('hDE').textContent = formatRel(dE);
    } else {
      document.getElementById('hDE').textContent = '-';
    }
    if (this.angMom0 !== null && Math.abs(this.angMom0) > 1e-12) {
      const dL = (state.angMom - this.angMom0) / Math.abs(this.angMom0);
      document.getElementById('hDL').textContent = formatRel(dL);
    } else {
      document.getElementById('hDL').textContent = '-';
    }
    document.getElementById('hDt').textContent = formatNum(state.lastDt);
    document.getElementById('hFps').textContent = fps.toFixed(0);

    document.getElementById('pauseBtn').textContent = state.paused ? 'Resume' : 'Pause';

    // Inspector for the selected body.
    if (this.app.selectedId !== null && !this._editingInspector) {
      const b = state.bodies.find(b => b.id === this.app.selectedId);
      if (b) {
        document.getElementById('iId').textContent = b.id;
        const set = (id, v) => {
          const el = document.getElementById(id);
          if (document.activeElement !== el) el.value = v;
        };
        set('iMass', formatField(b.m));
        set('iX', formatField(b.x));
        set('iY', formatField(b.y));
        set('iVx', formatField(b.vx));
        set('iVy', formatField(b.vy));
        document.getElementById('inspector').classList.remove('hidden');
      }
    } else if (this.app.selectedId === null) {
      document.getElementById('inspector').classList.add('hidden');
    }
  }

  resetEnergyBaseline() {
    this.energy0 = null;
    this.angMom0 = null;
  }

  _wireControls() {
    const $ = (id) => document.getElementById(id);

    $('loadBtn').addEventListener('click', () => {
      this.app.loadScenario(
        $('scenario').value,
        parseInt($('bodyCount').value, 10),
        parseInt($('seed').value, 10)
      );
    });
    $('randomizeBtn').addEventListener('click', () => {
      $('scenario').value = 'random';
      const newSeed = (parseInt($('seed').value, 10) || 0) + 1;
      $('seed').value = newSeed;
      this.app.loadScenario('random', parseInt($('bodyCount').value, 10), newSeed);
    });
    $('pauseBtn').addEventListener('click', () => this.app.togglePause());
    $('stepBtn').addEventListener('click', () => this.app.step(0.05));
    $('resetBtn').addEventListener('click', () => this.app.resetIntegrator());
    $('resetViewBtn').addEventListener('click', () => this.app.fitView());

    const speedSlider = $('speedSlider');
    speedSlider.addEventListener('input', () => {
      const v = parseFloat(speedSlider.value);
      const mult = Math.pow(10, v);
      $('speedLabel').textContent = mult.toFixed(2) + 'x';
      this.app.setSpeed(mult);
    });

    $('trailsToggle').addEventListener('change', (e) => {
      this.app.renderer.showTrails = e.target.checked;
      if (!e.target.checked) this.app.renderer.clearTrails();
    });
    $('vectorsToggle').addEventListener('change', (e) => {
      this.app.renderer.showVelocities = e.target.checked;
    });
    $('centerOnComToggle').addEventListener('change', (e) => {
      this.app.followCom = e.target.checked;
    });

    // Inspector.
    const inspectorIds = ['iMass', 'iX', 'iY', 'iVx', 'iVy'];
    for (const id of inspectorIds) {
      const el = $(id);
      el.addEventListener('focus', () => { this._editingInspector = true; });
      el.addEventListener('blur', () => { this._editingInspector = false; });
      el.addEventListener('keydown', (e) => {
        if (e.key === 'Enter') $('iApplyBtn').click();
      });
    }
    $('iApplyBtn').addEventListener('click', () => {
      const id = this.app.selectedId;
      if (id === null) return;
      const fields = {
        m: parseFloat($('iMass').value),
        x: parseFloat($('iX').value),
        y: parseFloat($('iY').value),
        vx: parseFloat($('iVx').value),
        vy: parseFloat($('iVy').value),
      };
      // Drop NaN entries.
      const clean = {};
      for (const [k, v] of Object.entries(fields)) {
        if (Number.isFinite(v)) clean[k] = v;
      }
      this.app.editBody(id, clean);
      this._editingInspector = false;
    });
    $('iDeleteBtn').addEventListener('click', () => {
      const id = this.app.selectedId;
      if (id === null) return;
      this.app.removeBody(id);
      this.app.selectBody(null);
    });
    $('iCloseBtn').addEventListener('click', () => {
      this.app.selectBody(null);
    });
  }
}

function formatScenarioName(n) {
  return n.replace(/([A-Z])/g, ' $1')
          .replace(/^./, c => c.toUpperCase());
}

function formatNum(x) {
  if (!Number.isFinite(x)) return '-';
  const a = Math.abs(x);
  if (a === 0) return '0';
  if (a < 1e-3 || a >= 1e6) return x.toExponential(3);
  return x.toFixed(4);
}

function formatRel(x) {
  if (!Number.isFinite(x)) return '-';
  return (x >= 0 ? '+' : '') + x.toExponential(2);
}

function formatField(x) {
  if (!Number.isFinite(x)) return '0';
  if (Math.abs(x) < 1e-4 || Math.abs(x) >= 1e6) return x.toExponential(4);
  return x.toFixed(4);
}
