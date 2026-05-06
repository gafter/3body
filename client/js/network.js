// WebSocket client with automatic reconnect.

export class Network extends EventTarget {
  constructor(url) {
    super();
    this.url = url;
    this.ws = null;
    this.reconnectMs = 500;
    this.connected = false;
    this._connect();
  }

  _connect() {
    try {
      this.ws = new WebSocket(this.url);
    } catch (e) {
      this._scheduleReconnect();
      return;
    }
    this.ws.addEventListener('open', () => {
      this.connected = true;
      this.reconnectMs = 500;
      this.dispatchEvent(new CustomEvent('open'));
    });
    this.ws.addEventListener('message', (e) => {
      let msg;
      try { msg = JSON.parse(e.data); } catch (err) { return; }
      this.dispatchEvent(new CustomEvent('msg', { detail: msg }));
    });
    this.ws.addEventListener('close', () => {
      this.connected = false;
      this.dispatchEvent(new CustomEvent('close'));
      this._scheduleReconnect();
    });
    this.ws.addEventListener('error', () => {
      try { this.ws.close(); } catch (_) { /* ignore */ }
    });
  }

  _scheduleReconnect() {
    setTimeout(() => this._connect(), this.reconnectMs);
    this.reconnectMs = Math.min(this.reconnectMs * 1.5, 5000);
  }

  send(obj) {
    if (this.ws && this.ws.readyState === WebSocket.OPEN) {
      this.ws.send(JSON.stringify(obj));
    }
  }
}
