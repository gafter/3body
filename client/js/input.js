// Mouse / keyboard input handling: pan, zoom, rotate, body select/edit.

export class InputHandler {
  constructor(canvas, view, renderer, app) {
    this.canvas = canvas;
    this.view = view;
    this.renderer = renderer;
    this.app = app;

    this.mouse = { x: 0, y: 0 };
    this.dragMode = null;        // 'pan' | 'rotate' | 'body' | null
    this.dragStart = null;       // screen coords at drag start
    this.dragLast = null;        // last known screen coords
    this.draggedBody = null;     // body object being dragged
    this.dragHadMotion = false;

    this._install();
  }

  _install() {
    const c = this.canvas;
    c.addEventListener('mousedown', (e) => this._onMouseDown(e));
    window.addEventListener('mousemove', (e) => this._onMouseMove(e));
    window.addEventListener('mouseup', (e) => this._onMouseUp(e));
    c.addEventListener('wheel', (e) => this._onWheel(e), { passive: false });
    c.addEventListener('contextmenu', (e) => this._onContextMenu(e));
    c.addEventListener('dblclick', (e) => this._onDblClick(e));
    window.addEventListener('keydown', (e) => this._onKey(e));
  }

  _localXY(evt) {
    const r = this.canvas.getBoundingClientRect();
    return { x: evt.clientX - r.left, y: evt.clientY - r.top };
  }

  _setCursorClass(name) {
    this.canvas.classList.remove('panning', 'rotating', 'dragging');
    if (name) this.canvas.classList.add(name);
  }

  _onMouseDown(e) {
    if (e.button !== 0) return;  // only handle left-button here
    const p = this._localXY(e);
    this.dragStart = p;
    this.dragLast = p;
    this.dragHadMotion = false;

    const body = this.renderer.bodyAtScreen(p.x, p.y);
    if (body && !e.shiftKey) {
      this.dragMode = 'body';
      this.draggedBody = body;
      this._setCursorClass('dragging');
    } else if (e.shiftKey) {
      this.dragMode = 'rotate';
      this._setCursorClass('rotating');
    } else {
      this.dragMode = 'pan';
      this._setCursorClass('panning');
    }
    e.preventDefault();
  }

  _onMouseMove(e) {
    const p = this._localXY(e);
    this.mouse = p;

    // Update hover regardless of drag.
    if (!this.dragMode || this.dragMode === 'pan' || this.dragMode === 'rotate') {
      const b = this.renderer.bodyAtScreen(p.x, p.y);
      this.renderer.hoveredId = b ? b.id : null;
    }

    if (!this.dragMode) return;
    const dx = p.x - this.dragLast.x;
    const dy = p.y - this.dragLast.y;
    if (dx !== 0 || dy !== 0) this.dragHadMotion = true;

    if (this.dragMode === 'pan') {
      this.view.panByScreen(dx, dy);
    } else if (this.dragMode === 'rotate') {
      // Use horizontal motion as the primary rotation gesture.
      const dTheta = (dx + dy) * 0.005;
      this.view.rotateAround(dTheta, p.x, p.y);
    } else if (this.dragMode === 'body' && this.draggedBody) {
      const w = this.view.screenToWorld(p.x, p.y);
      // Optimistically update local body so the drag feels live; the server
      // will overwrite with its authoritative state on the next snapshot.
      this.draggedBody.x = w.x;
      this.draggedBody.y = w.y;
      this.app.editBody(this.draggedBody.id, { x: w.x, y: w.y });
    }
    this.dragLast = p;
  }

  _onMouseUp(e) {
    if (!this.dragMode) return;

    if (this.dragMode === 'body' && !this.dragHadMotion) {
      // Click without motion = select.
      this.app.selectBody(this.draggedBody.id);
    } else if (this.dragMode === 'pan' && !this.dragHadMotion) {
      // Click on empty space = deselect.
      this.app.selectBody(null);
    }

    this.dragMode = null;
    this.draggedBody = null;
    this.dragHadMotion = false;
    this._setCursorClass(null);
  }

  _onWheel(e) {
    e.preventDefault();
    const p = this._localXY(e);
    // Trackpad pinch-zoom on Chrome reports e.deltaY with ctrlKey set.
    const factor = Math.exp(-e.deltaY * 0.0015);
    this.view.zoomAt(factor, p.x, p.y);
  }

  _onContextMenu(e) {
    e.preventDefault();
    const p = this._localXY(e);
    const body = this.renderer.bodyAtScreen(p.x, p.y);
    if (body) {
      this.app.removeBody(body.id);
    }
  }

  _onDblClick(e) {
    const p = this._localXY(e);
    const body = this.renderer.bodyAtScreen(p.x, p.y);
    if (body) return;  // already handled by select-on-click
    const w = this.view.screenToWorld(p.x, p.y);
    this.app.addBody({ x: w.x, y: w.y, vx: 0, vy: 0, m: 1 });
  }

  _onKey(e) {
    // Ignore when typing in an input.
    const target = e.target;
    if (target && (target.tagName === 'INPUT' || target.tagName === 'SELECT' ||
                   target.tagName === 'TEXTAREA' || target.isContentEditable)) {
      return;
    }
    if (e.code === 'Space') {
      e.preventDefault();
      this.app.togglePause();
    } else if (e.key === 'r' || e.key === 'R') {
      this.view.reset();
      this.app.fitView();
    } else if (e.key === 'Escape') {
      this.app.selectBody(null);
    }
  }
}
