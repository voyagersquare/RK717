/*
 * RK-717 — audio jezgra (AudioWorklet).
 *
 * Cijeli DSP radi u jednom AudioWorkletProcessoru:
 *   - reprodukcija semplova po padovima (trigger/gate, loop/one shot, normal/reverse, start/end točke)
 *   - TIME (time-stretch bez promjene visine tona, granularno)
 *   - efekti na master sabirnici: PITCH, DELAY, FILTER 1, FILTER 2, RING MOD
 *   - ulaz (MIC / LINE IN) s REC LEVEL pojačanjem, monitoring, SOURCE (efekt na ulaz)
 *   - snimanje (sampling) i mjerenje vršne razine (PEAK)
 *
 * Funkcija se pretvara u tekst i učitava kao Blob modul, pa radi i kad se
 * index.html otvori direktno iz datotečnog sustava (file://).
 */
window.RK = window.RK || {};

RK.workletSource = function () {
  const TWO_PI = Math.PI * 2;

  class RKCore extends AudioWorkletProcessor {
    constructor() {
      super();
      this.sr = sampleRate;
      this.samples = new Map();   // id -> {L, R}
      this.voices = new Map();    // pad -> voice

      // efekti
      this.fxType = null;         // 'pitch'|'time'|'delay'|'filter1'|'filter2'|'ringmod'|null
      this.ctl = 0.5;             // CONTROL potenciometar 0..1
      this.ctlS = 0.5;            // izglađena vrijednost
      this.timeRatio = 1;         // TIME: omjer tempa (izglađen)

      // ulaz
      this.source = false;        // SOURCE: efekt i na ulaz (+ monitoring)
      this.monitor = false;       // stalni monitoring ulaza
      this.inGain = 1;
      this.inGainS = 1;

      // snimanje
      this.recording = false;
      this.recResample = false;
      this.recBufL = new Float32Array(8192);
      this.recBufR = new Float32Array(8192);
      this.recFill = 0;

      // DELAY
      this.dlSize = Math.ceil(this.sr * 2.1);
      this.dlL = new Float32Array(this.dlSize);
      this.dlR = new Float32Array(this.dlSize);
      this.dlW = 0;
      this.dlTime = 0.3 * this.sr;

      // PITCH (pitch shifter s dvije glave i križnim pretapanjem)
      this.psSize = 16384;
      this.psL = new Float32Array(this.psSize);
      this.psR = new Float32Array(this.psSize);
      this.psW = 0;
      this.psWin = Math.round(this.sr * 0.05);
      this.psD = 0;

      // FILTER (TPT state-variable filter), stanje po kanalu
      this.f1 = [0, 0]; this.f2 = [0, 0];
      this.fa1 = 0; this.fa2 = 0; this.fa3 = 0; this.fk = 0.3;

      // RING MOD
      this.rmPhase = 0;

      // izvještaji
      this.peak = 0;
      this.reportCount = 0;

      this.port.onmessage = (e) => this.onMsg(e.data);
    }

    onMsg(m) {
      switch (m.t) {
        case 'sample': this.samples.set(m.id, { L: m.L, R: m.R || m.L }); break;
        case 'del':
          this.samples.delete(m.id);
          for (const [pad, v] of this.voices) if (v.id === m.id) this.voices.delete(pad);
          break;
        case 'play': this.play(m); break;
        case 'stop': { const v = this.voices.get(m.pad); if (v) v.release = true; break; }
        case 'stopAll': for (const v of this.voices.values()) v.release = true; break;
        case 'update': {
          const v = this.voices.get(m.pad);
          if (v) { if ('loop' in m) v.loop = m.loop; }
          break;
        }
        case 'fx':
          if (m.type !== this.fxType) this.resetFx();
          this.fxType = m.type;
          break;
        case 'ctl': this.ctl = m.v; break;
        case 'source': this.source = m.on; break;
        case 'monitor': this.monitor = m.on; break;
        case 'inGain': this.inGain = m.v; break;
        case 'recStart': this.recording = true; this.recResample = !!m.resample; this.recFill = 0; break;
        case 'recStop': this.flushRec(); this.recording = false; this.port.postMessage({ t: 'recDone' }); break;
      }
    }

    resetFx() {
      this.dlL.fill(0); this.dlR.fill(0);
      this.psL.fill(0); this.psR.fill(0);
      this.f1 = [0, 0]; this.f2 = [0, 0];
    }

    play(m) {
      const s = this.samples.get(m.id);
      if (!s) return;
      const len = s.L.length;
      let start = Math.max(0, Math.min(len - 1, m.start | 0));
      let end = Math.max(start + 1, Math.min(len, (m.end == null ? len : m.end) | 0));
      const v = {
        pad: m.pad, id: m.id, L: s.L, R: s.R,
        start, end, loop: !!m.loop, reverse: !!m.reverse,
        tl: m.reverse ? end - 1 : start,
        env: 0, release: false,
        gA: 0, gB: 0, aStart: 0, bStart: 0, grainPhase: 0,
      };
      v.aStart = v.tl; v.bStart = v.tl;
      this.voices.set(m.pad, v);
    }

    // čitanje sempla s linearnom interpolacijom (unutar [start,end), uz omotavanje kod petlje)
    readVoice(v, pos) {
      const span = v.end - v.start;
      if (v.loop) {
        pos = v.start + ((((pos - v.start) % span) + span) % span);
      } else if (pos < v.start || pos >= v.end - 1) {
        return null;
      }
      const i = Math.floor(pos), f = pos - i;
      let j = i + 1;
      if (j >= v.end) j = v.loop ? v.start : i;
      return [v.L[i] + (v.L[j] - v.L[i]) * f, v.R[i] + (v.R[j] - v.R[i]) * f];
    }

    renderVoices(outL, outR, n) {
      const stretch = this.fxType === 'time';
      const target = stretch ? Math.pow(2, (this.ctl - 0.5) * 2) : 1;
      const G = Math.round(this.sr * 0.07);
      const half = G >> 1;
      for (const [pad, v] of this.voices) {
        const dir = v.reverse ? -1 : 1;
        let dead = false;
        for (let k = 0; k < n; k++) {
          // anti-klik ovojnica
          if (v.release) { v.env -= 1 / 96; if (v.env <= 0) { dead = true; break; } }
          else if (v.env < 1) { v.env = Math.min(1, v.env + 1 / 48); }

          // kraj sempla
          if (!v.loop && (v.tl < v.start || v.tl >= v.end)) { dead = true; break; }

          let l = 0, r = 0;
          if (!stretch) {
            const s = this.readVoice(v, v.tl);
            if (s) { l = s[0]; r = s[1]; }
            v.tl += dir;
            v.grainPhase = 0; v.aStart = v.tl; v.bStart = v.tl;
          } else {
            // granularni time-stretch: dvije glave pomaknute za pola zrna, sin^2 prozori
            const pA = v.grainPhase, pB = (v.grainPhase + half) % G;
            if (pA === 0) v.aStart = v.tl;
            if (pB === 0) v.bStart = v.tl;
            const wA = Math.sin(Math.PI * pA / G) ** 2, wB = Math.sin(Math.PI * pB / G) ** 2;
            const sA = this.readVoice(v, v.aStart + dir * pA);
            const sB = this.readVoice(v, v.bStart + dir * pB);
            if (sA) { l += sA[0] * wA; r += sA[1] * wA; }
            if (sB) { l += sB[0] * wB; r += sB[1] * wB; }
            v.grainPhase = (v.grainPhase + 1) % G;
            v.tl += dir * this.timeRatio;
          }
          if (v.loop) {
            const span = v.end - v.start;
            if (v.tl >= v.end) v.tl -= span;
            else if (v.tl < v.start) v.tl += span;
          }
          outL[k] += l * v.env;
          outR[k] += r * v.env;
        }
        if (dead) {
          this.voices.delete(pad);
          this.port.postMessage({ t: 'ended', pad });
        }
      }
      // glatka promjena omjera tempa
      this.timeRatio += (target - this.timeRatio) * Math.min(1, n / 2048);
    }

    // koeficijenti SVF filtra
    svfCoef(fc, k) {
      fc = Math.min(fc, this.sr * 0.45);
      const g = Math.tan(Math.PI * fc / this.sr);
      this.fk = k;
      this.fa1 = 1 / (1 + g * (g + k));
      this.fa2 = g * this.fa1;
      this.fa3 = g * this.fa2;
    }

    svf(st, x) {
      const v3 = x - st[1];
      const v1 = this.fa1 * st[0] + this.fa2 * v3;
      const v2 = st[1] + this.fa2 * st[0] + this.fa3 * v3;
      st[0] = 2 * v1 - st[0];
      st[1] = 2 * v2 - st[1];
      return [v2, v1]; // low, band
    }

    processFx(L, R, n) {
      const t = this.fxType;
      if (!t || t === 'time') {
        for (let k = 0; k < n; k++) this.ctlS += (this.ctl - this.ctlS) * 0.002;
        return;
      }
      for (let k = 0; k < n; k++) {
        this.ctlS += (this.ctl - this.ctlS) * 0.002;
        const c = this.ctlS;
        const x = L[k], y = R[k];
        if (t === 'filter1') {
          if ((k & 15) === 0) this.svfCoef(40 * Math.pow(2, c * 9), 0.22);
          L[k] = this.svf(this.f1, x)[0];
          R[k] = this.svf(this.f2, y)[0];
        } else if (t === 'filter2') {
          if ((k & 15) === 0) this.svfCoef(60 * Math.pow(2, c * 8), 0.18);
          L[k] = this.svf(this.f1, x)[1] * 0.6;
          R[k] = this.svf(this.f2, y)[1] * 0.6;
        } else if (t === 'ringmod') {
          const f = 20 * Math.pow(2, c * 8);
          this.rmPhase += TWO_PI * f / this.sr;
          if (this.rmPhase > TWO_PI) this.rmPhase -= TWO_PI;
          const m = Math.sin(this.rmPhase);
          L[k] = x * m; R[k] = y * m;
        } else if (t === 'delay') {
          const target = (0.02 + c * c * 1.48) * this.sr;
          this.dlTime += (target - this.dlTime) * 0.0005;
          let rp = this.dlW - this.dlTime;
          if (rp < 0) rp += this.dlSize;
          const i = Math.floor(rp), f = rp - i, j = (i + 1) % this.dlSize;
          const dl = this.dlL[i] + (this.dlL[j] - this.dlL[i]) * f;
          const dr = this.dlR[i] + (this.dlR[j] - this.dlR[i]) * f;
          this.dlL[this.dlW] = x + dl * 0.5;
          this.dlR[this.dlW] = y + dr * 0.5;
          this.dlW = (this.dlW + 1) % this.dlSize;
          L[k] = x + dl * 0.6; R[k] = y + dr * 0.6;
        } else if (t === 'pitch') {
          const semis = (c - 0.5) * 24;
          const ratio = Math.pow(2, semis / 12);
          const W = this.psWin, N = this.psSize;
          this.psL[this.psW] = x; this.psR[this.psW] = y;
          this.psD += 1 - ratio;
          while (this.psD < 0) this.psD += W;
          while (this.psD >= W) this.psD -= W;
          const d1 = this.psD, d2 = (this.psD + W / 2) % W;
          const g1 = Math.sin(Math.PI * d1 / W) ** 2, g2 = Math.sin(Math.PI * d2 / W) ** 2;
          let ol = 0, or = 0;
          for (let h = 0; h < 2; h++) {
            const d = h ? d2 : d1, g = h ? g2 : g1;
            let rp = this.psW - d - 1;
            while (rp < 0) rp += N;
            const i = Math.floor(rp), f = rp - i, j = (i + 1) % N;
            ol += (this.psL[i] + (this.psL[j] - this.psL[i]) * f) * g;
            or += (this.psR[i] + (this.psR[j] - this.psR[i]) * f) * g;
          }
          this.psW = (this.psW + 1) % N;
          L[k] = ol; R[k] = or;
        }
      }
    }

    flushRec() {
      if (this.recFill > 0) {
        this.port.postMessage({ t: 'rec', L: this.recBufL.slice(0, this.recFill), R: this.recBufR.slice(0, this.recFill) });
        this.recFill = 0;
      }
    }

    process(inputs, outputs) {
      const out = outputs[0];
      const outL = out[0], outR = out[1] || out[0];
      const n = outL.length;
      outL.fill(0); outR.fill(0);

      // ulaz
      const inp = inputs[0];
      const hasIn = inp && inp.length > 0;
      if (!this.inL || this.inL.length !== n) { this.inL = new Float32Array(n); this.inR = new Float32Array(n); }
      const inL = this.inL, inR = this.inR;
      inL.fill(0); inR.fill(0);
      let pk = 0;
      if (hasIn) {
        const a = inp[0], b = inp[1] || inp[0];
        for (let k = 0; k < n; k++) {
          this.inGainS += (this.inGain - this.inGainS) * 0.01;
          inL[k] = a[k] * this.inGainS; inR[k] = b[k] * this.inGainS;
          const m = Math.max(Math.abs(inL[k]), Math.abs(inR[k]));
          if (m > pk) pk = m;
        }
      }
      if (pk > this.peak) this.peak = pk;

      // padovi
      this.renderVoices(outL, outR, n);

      // SOURCE: ulaz ide kroz efekt
      if (this.source) {
        for (let k = 0; k < n; k++) { outL[k] += inL[k]; outR[k] += inR[k]; }
      }
      this.processFx(outL, outR, n);
      if (!this.source && this.monitor) {
        for (let k = 0; k < n; k++) { outL[k] += inL[k]; outR[k] += inR[k]; }
      }

      // snimanje: SOURCE uključen = snima se cijeli izlaz (resampling), inače čisti ulaz
      if (this.recording) {
        const srcL = this.source ? outL : inL, srcR = this.source ? outR : inR;
        for (let k = 0; k < n; k++) {
          this.recBufL[this.recFill] = srcL[k];
          this.recBufR[this.recFill] = srcR[k];
          this.recFill++;
          if (this.recFill >= this.recBufL.length) this.flushRec();
        }
      }

      // izvještaji prema sučelju (~ svakih 20 ms)
      this.reportCount += n;
      if (this.reportCount >= 1024) {
        this.reportCount = 0;
        const pos = [];
        for (const [pad, v] of this.voices) pos.push([pad, v.tl]);
        this.port.postMessage({ t: 'status', peak: this.peak, pos });
        this.peak = 0;
      }
      return true;
    }
  }

  registerProcessor('rk-core', RKCore);
};
