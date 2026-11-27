/*
 * RK-717 — audio engine (glavna nit): AudioContext, ulaz, MIDI i komunikacija s jezgrom.
 */
window.RK = window.RK || {};

RK.Engine = class {
  constructor() {
    this.ctx = null;
    this.node = null;
    this.master = null;
    this.inputSrc = null;
    this.inputStream = null;
    this.handlers = {};
    this.recChunks = null;
    this.ready = false;
  }

  on(ev, fn) { (this.handlers[ev] = this.handlers[ev] || []).push(fn); }
  emit(ev, d) { (this.handlers[ev] || []).forEach((f) => f(d)); }

  async init() {
    if (this.ready) { if (this.ctx.state !== 'running') await this.ctx.resume(); return; }
    if (!this.ctx) this.ctx = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: 'interactive' });
    // jezgra se učitava iz teksta funkcije: data: URL radi i kod file:// (Blob ne radi), Blob je rezerva
    const code = '(' + RK.workletSource.toString() + ')();';
    const urls = [
      'data:application/javascript;base64,' + btoa(unescape(encodeURIComponent(code))),
      URL.createObjectURL(new Blob([code], { type: 'application/javascript' })),
    ];
    let err = null;
    for (const u of urls) {
      try { await this.ctx.audioWorklet.addModule(u); err = null; break; } catch (e) { err = e; }
    }
    if (err) throw err;
    this.node = new AudioWorkletNode(this.ctx, 'rk-core', {
      numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2],
      channelCount: 2, channelCountMode: 'explicit', channelInterpretation: 'speakers',
    });
    this.master = this.ctx.createGain();
    this.limiter = this.ctx.createDynamicsCompressor();
    this.limiter.threshold.value = -1; this.limiter.knee.value = 0; this.limiter.ratio.value = 20;
    this.limiter.attack.value = 0.002; this.limiter.release.value = 0.1;
    this.node.connect(this.master).connect(this.limiter).connect(this.ctx.destination);
    this.node.port.onmessage = (e) => this.onMsg(e.data);
    if (this.ctx.state !== 'running') await this.ctx.resume();
    this.ready = true;
  }

  get sr() { return this.ctx ? this.ctx.sampleRate : 44100; }

  send(m, transfer) { if (this.node) this.node.port.postMessage(m, transfer || []); }

  onMsg(m) {
    if (m.t === 'rec' && this.recChunks) this.recChunks.push(m);
    else if (m.t === 'recDone') {
      const ch = this.recChunks || [];
      this.recChunks = null;
      const len = ch.reduce((a, c) => a + c.L.length, 0);
      const L = new Float32Array(len), R = new Float32Array(len);
      let o = 0;
      for (const c of ch) { L.set(c.L, o); R.set(c.R, o); o += c.L.length; }
      this.emit('recorded', { L, R });
    } else if (m.t === 'status') this.emit('status', m);
    else if (m.t === 'ended') this.emit('ended', m.pad);
  }

  // ---------- semplovi i reprodukcija ----------
  loadSample(id, L, R) { this.send({ t: 'sample', id, L, R }); }
  deleteSample(id) { this.send({ t: 'del', id }); }
  play(pad, id, opts) { this.send(Object.assign({ t: 'play', pad, id }, opts)); }
  stop(pad) { this.send({ t: 'stop', pad }); }
  stopAll() { this.send({ t: 'stopAll' }); }
  setFx(type) { this.send({ t: 'fx', type }); }
  setCtl(v) { this.send({ t: 'ctl', v }); }
  setSource(on) { this.send({ t: 'source', on }); }
  setMonitor(on) { this.send({ t: 'monitor', on }); }
  setInGain(v) { this.send({ t: 'inGain', v }); }
  setVolume(v) { if (this.master) this.master.gain.setTargetAtTime(v, this.ctx.currentTime, 0.02); }

  recStart() { this.recChunks = []; this.send({ t: 'recStart' }); }
  recStop() { this.send({ t: 'recStop' }); }

  // ---------- ulaz (MIC / LINE IN) ----------
  async listInputs() {
    try {
      const d = await navigator.mediaDevices.enumerateDevices();
      return d.filter((x) => x.kind === 'audioinput');
    } catch (e) { return []; }
  }

  async openInput(deviceId) {
    await this.closeInput();
    const constraints = {
      audio: {
        deviceId: deviceId ? { exact: deviceId } : undefined,
        echoCancellation: false, noiseSuppression: false, autoGainControl: false,
        channelCount: { ideal: 2 },
      },
    };
    this.inputStream = await navigator.mediaDevices.getUserMedia(constraints);
    this.inputSrc = this.ctx.createMediaStreamSource(this.inputStream);
    this.inputSrc.connect(this.node);
    return this.inputStream.getAudioTracks()[0]?.label || 'Ulaz';
  }

  async closeInput() {
    if (this.inputSrc) { try { this.inputSrc.disconnect(); } catch (e) { /* */ } }
    if (this.inputStream) this.inputStream.getTracks().forEach((t) => t.stop());
    this.inputSrc = null; this.inputStream = null;
  }

  async decodeFile(file) {
    const ab = await file.arrayBuffer();
    const buf = await this.ctx.decodeAudioData(ab);
    const L = Float32Array.from(buf.getChannelData(0));
    const R = buf.numberOfChannels > 1 ? Float32Array.from(buf.getChannelData(1)) : null;
    return { L, R };
  }

  async suspend() { if (this.ctx) await this.ctx.suspend(); }

  // ---------- MIDI IN ----------
  async initMidi(onNote) {
    if (!navigator.requestMIDIAccess) return [];
    try {
      this.midi = await navigator.requestMIDIAccess();
    } catch (e) { return []; }
    const hook = () => {
      for (const inp of this.midi.inputs.values()) {
        inp.onmidimessage = (e) => {
          const [st, d1, d2] = e.data;
          const cmd = st & 0xf0;
          if (cmd === 0x90 && d2 > 0) onNote(d1, true, d2);
          else if (cmd === 0x80 || (cmd === 0x90 && d2 === 0)) onNote(d1, false, 0);
        };
      }
    };
    hook();
    this.midi.onstatechange = hook;
    return [...this.midi.inputs.values()].map((i) => i.name);
  }
};
