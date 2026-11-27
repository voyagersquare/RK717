/*
 * RK-717 — trajna pohrana (IndexedDB) i rad s datotekama (WAV, memorijska kartica).
 *
 * Banke A i B = interna memorija, banke C i D = memorijska kartica.
 * Sve se pamti između pokretanja programa. Kartica se može spremiti u datoteku
 * (.rkcard) i kasnije ponovno "umetnuti".
 */
window.RK = window.RK || {};

RK.Storage = (() => {
  const DB_NAME = 'rk717';
  const DB_VER = 1;
  let dbp = null;

  function db() {
    if (!dbp) {
      dbp = new Promise((resolve, reject) => {
        const r = indexedDB.open(DB_NAME, DB_VER);
        r.onupgradeneeded = () => {
          const d = r.result;
          if (!d.objectStoreNames.contains('samples')) d.createObjectStore('samples');
          if (!d.objectStoreNames.contains('kv')) d.createObjectStore('kv');
        };
        r.onsuccess = () => resolve(r.result);
        r.onerror = () => reject(r.error);
      });
    }
    return dbp;
  }

  async function tx(store, mode, fn) {
    const d = await db();
    return new Promise((resolve, reject) => {
      const t = d.transaction(store, mode);
      const s = t.objectStore(store);
      let result;
      const req = fn(s);
      if (req) req.onsuccess = () => { result = req.result; };
      t.oncomplete = () => resolve(result);
      t.onerror = () => reject(t.error);
      t.onabort = () => reject(t.error);
    });
  }

  // Float32 <-> Int16 (16-bitna pohrana štedi pola prostora)
  function toI16(f) {
    const o = new Int16Array(f.length);
    for (let i = 0; i < f.length; i++) {
      const v = Math.max(-1, Math.min(1, f[i]));
      o[i] = v < 0 ? v * 32768 : v * 32767;
    }
    return o;
  }
  function toF32(i16) {
    const o = new Float32Array(i16.length);
    for (let i = 0; i < i16.length; i++) o[i] = i16[i] / 32768;
    return o;
  }

  function packSample(smp) {
    return { meta: smp.meta, L: toI16(smp.L), R: smp.R ? toI16(smp.R) : null };
  }
  function unpackSample(rec) {
    return { meta: rec.meta, L: toF32(rec.L), R: rec.R ? toF32(rec.R) : null };
  }

  return {
    async saveSample(key, smp) { return tx('samples', 'readwrite', (s) => s.put(packSample(smp), key)); },
    async deleteSample(key) { return tx('samples', 'readwrite', (s) => s.delete(key)); },
    async loadSample(key) {
      const r = await tx('samples', 'readonly', (s) => s.get(key));
      return r ? unpackSample(r) : null;
    },
    async keys() { return tx('samples', 'readonly', (s) => s.getAllKeys()); },
    async get(k) { return tx('kv', 'readonly', (s) => s.get(k)); },
    async set(k, v) { return tx('kv', 'readwrite', (s) => s.put(v, k)); },
    toI16, toF32, packSample, unpackSample,
  };
})();

RK.Files = (() => {
  // ---------- WAV ----------
  function encodeWav(L, R, sr) {
    const ch = R ? 2 : 1;
    const n = L.length;
    const buf = new ArrayBuffer(44 + n * ch * 2);
    const v = new DataView(buf);
    const ws = (o, s) => { for (let i = 0; i < s.length; i++) v.setUint8(o + i, s.charCodeAt(i)); };
    ws(0, 'RIFF'); v.setUint32(4, 36 + n * ch * 2, true); ws(8, 'WAVE');
    ws(12, 'fmt '); v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, ch, true);
    v.setUint32(24, sr, true); v.setUint32(28, sr * ch * 2, true); v.setUint16(32, ch * 2, true); v.setUint16(34, 16, true);
    ws(36, 'data'); v.setUint32(40, n * ch * 2, true);
    let o = 44;
    for (let i = 0; i < n; i++) {
      for (let c = 0; c < ch; c++) {
        const s = Math.max(-1, Math.min(1, (c ? R : L)[i]));
        v.setInt16(o, s < 0 ? s * 32768 : s * 32767, true); o += 2;
      }
    }
    return new Blob([buf], { type: 'audio/wav' });
  }

  function download(blob, name) {
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = name;
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
  }

  function pickFile(accept) {
    return new Promise((resolve) => {
      const i = document.createElement('input');
      i.type = 'file'; i.accept = accept;
      i.onchange = () => resolve(i.files[0] || null);
      i.click();
    });
  }

  // ---------- Memorijska kartica (.rkcard) ----------
  // Format: "RKCARD1\n" + uint32 duljina JSON-a + JSON + sirovi Int16 podaci
  async function encodeCard(card) {
    const parts = [];
    const index = { capacityMB: card.capacityMB, banks: card.banksMeta || {}, samples: [] };
    let offset = 0;
    for (const [key, smp] of Object.entries(card.samples)) {
      const L = RK.Storage.toI16(smp.L);
      const R = smp.R ? RK.Storage.toI16(smp.R) : null;
      index.samples.push({ key, meta: smp.meta, len: L.length, stereo: !!R, offset });
      parts.push(L.buffer); offset += L.byteLength;
      if (R) { parts.push(R.buffer); offset += R.byteLength; }
    }
    const json = new TextEncoder().encode(JSON.stringify(index));
    const head = new TextEncoder().encode('RKCARD1\n');
    const lenBuf = new Uint32Array([json.length]).buffer;
    return new Blob([head, lenBuf, json, ...parts], { type: 'application/octet-stream' });
  }

  async function decodeCard(file) {
    const ab = await file.arrayBuffer();
    const magic = new TextDecoder().decode(new Uint8Array(ab, 0, 8));
    if (magic !== 'RKCARD1\n') throw new Error('Nije RK-717 kartica');
    const jlen = new DataView(ab).getUint32(8, true);
    const index = JSON.parse(new TextDecoder().decode(new Uint8Array(ab, 12, jlen)));
    const base = 12 + jlen;
    const samples = {};
    for (const s of index.samples) {
      const bytes = s.len * 2;
      const L = RK.Storage.toF32(new Int16Array(ab.slice(base + s.offset, base + s.offset + bytes)));
      const R = s.stereo ? RK.Storage.toF32(new Int16Array(ab.slice(base + s.offset + bytes, base + s.offset + 2 * bytes))) : null;
      samples[s.key] = { meta: s.meta, L, R };
    }
    return { capacityMB: index.capacityMB, samples };
  }

  return { encodeWav, download, pickFile, encodeCard, decodeCard };
})();

/*
 * Kvaliteta semplanja — HI-FI / STANDARD / LO-FI 1 / LO-FI 2.
 * Niža kvaliteta = niža frekvencija uzorkovanja i manja bitna dubina
 * (karakterističan "lo-fi" zvuk) i više slobodnog vremena u memoriji.
 */
RK.Quality = (() => {
  const MODES = ['hifi', 'standard', 'lofi1', 'lofi2'];
  const FACTOR = { hifi: 1, standard: 2, lofi1: 4, lofi2: 8 };
  const BITS = { hifi: 16, standard: 16, lofi1: 12, lofi2: 8 };

  // dvopolni niskopropusni biquad (RBJ), primijenjen dvaput = 4 pola
  function lowpass(x, fc, sr) {
    const w = 2 * Math.PI * fc / sr, cs = Math.cos(w), al = Math.sin(w) / (2 * 0.7071);
    const b0 = (1 - cs) / 2, b1 = 1 - cs, b2 = b0, a0 = 1 + al, a1 = -2 * cs, a2 = 1 - al;
    let y = x;
    for (let pass = 0; pass < 2; pass++) {
      const o = new Float32Array(y.length);
      let x1 = 0, x2 = 0, y1 = 0, y2 = 0;
      for (let i = 0; i < y.length; i++) {
        const v = (b0 * y[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
        x2 = x1; x1 = y[i]; y2 = y1; y1 = v; o[i] = v;
      }
      y = o;
    }
    return y;
  }

  function degrade(x, mode, sr) {
    const f = FACTOR[mode], bits = BITS[mode];
    let y = f > 1 ? lowpass(x, (sr / (2 * f)) * 0.9, sr) : Float32Array.from(x);
    if (f > 1) {
      for (let i = 0; i < y.length; i += f) {
        const v = y[i];
        for (let j = 1; j < f && i + j < y.length; j++) y[i + j] = v;
      }
    }
    const q = Math.pow(2, bits - 1);
    for (let i = 0; i < y.length; i++) y[i] = Math.round(Math.max(-1, Math.min(1, y[i])) * q) / q;
    return y;
  }

  function apply(L, R, mode, stereo, sr) {
    if (!stereo) {
      const m = new Float32Array(L.length);
      const RR = R || L;
      for (let i = 0; i < m.length; i++) m[i] = (L[i] + RR[i]) * 0.5;
      return { L: degrade(m, mode, sr), R: null };
    }
    return { L: degrade(L, mode, sr), R: degrade(R || L, mode, sr) };
  }

  // "cijena" sempla u sekundama HI-FI MONO
  function cost(len, sr, mode, stereo) {
    return (len / sr) * (stereo ? 2 : 1) / FACTOR[mode];
  }

  return { MODES, FACTOR, apply, cost };
})();
