/*
 * RK-717 — UI elementi: 7-segmentni zaslon i potenciometri.
 */
window.RK = window.RK || {};

RK.SevenSeg = class {
  constructor(el, digits = 3) {
    this.el = el;
    this.digits = [];
    const P = {
      a: '5,1.5 19,1.5 16.5,4.5 7.5,4.5',
      b: '20.2,3.2 17.2,6 17.2,17.6 18.8,19 20.2,17.8',
      c: '20.2,22.2 18.8,21 17.2,22.4 17.2,34 20.2,36.8',
      d: '7.5,35.5 16.5,35.5 19,38.5 5,38.5',
      e: '3.8,22.2 5.2,21 6.8,22.4 6.8,34 3.8,36.8',
      f: '3.8,3.2 6.8,6 6.8,17.6 5.2,19 3.8,17.8',
      g: '6,20 7.5,18.5 16.5,18.5 18,20 16.5,21.5 7.5,21.5',
    };
    for (let i = 0; i < digits; i++) {
      const ns = 'http://www.w3.org/2000/svg';
      const svg = document.createElementNS(ns, 'svg');
      svg.setAttribute('viewBox', '0 0 25 40');
      const grp = document.createElementNS(ns, 'g');
      grp.setAttribute('transform', 'skewX(-5) translate(2,0)');
      const segs = {};
      for (const k of 'abcdefg') {
        const p = document.createElementNS(ns, 'polygon');
        p.setAttribute('points', P[k]);
        p.setAttribute('class', 's');
        grp.appendChild(p); segs[k] = p;
      }
      const dp = document.createElementNS(ns, 'circle');
      dp.setAttribute('cx', '22.3'); dp.setAttribute('cy', '37.5'); dp.setAttribute('r', '1.5');
      dp.setAttribute('class', 's');
      grp.appendChild(dp); segs.dp = dp;
      svg.appendChild(grp);
      el.appendChild(svg);
      this.digits.push(segs);
    }
    this.text = null;
  }

  static MAP = {
    '0': 'abcdef', '1': 'bc', '2': 'abdeg', '3': 'abcdg', '4': 'bcfg', '5': 'acdfg', '6': 'acdefg',
    '7': 'abc', '8': 'abcdefg', '9': 'abcdfg', '-': 'g', ' ': '', '_': 'd',
    'A': 'abcefg', 'b': 'cdefg', 'C': 'adef', 'c': 'deg', 'd': 'bcdeg', 'E': 'adefg', 'F': 'aefg',
    'G': 'acdef', 'H': 'bcefg', 'h': 'cefg', 'i': 'c', 'I': 'ef', 'J': 'bcde', 'L': 'def', 'n': 'ceg',
    'o': 'cdeg', 'O': 'abcdef', 'P': 'abefg', 'r': 'eg', 'S': 'acdfg', 't': 'defg', 'U': 'bcdef',
    'u': 'cde', 'y': 'bcdfg',
  };

  // tekst do 3 znaka; '.' pali decimalnu točku prethodnog znaka
  show(str) {
    if (str === this.text) return;
    this.text = str;
    const chars = [];
    for (const ch of String(str)) {
      if (ch === '.' && chars.length) chars[chars.length - 1].dp = true;
      else chars.push({ ch, dp: false });
    }
    while (chars.length < this.digits.length) chars.unshift({ ch: ' ', dp: false });
    const vis = chars.slice(-this.digits.length);
    vis.forEach((c, i) => {
      const on = RK.SevenSeg.MAP[c.ch] ?? RK.SevenSeg.MAP[c.ch.toUpperCase()] ?? RK.SevenSeg.MAP[c.ch.toLowerCase()] ?? '';
      const segs = this.digits[i];
      for (const k of 'abcdefg') segs[k].classList.toggle('on', on.includes(k));
      segs.dp.classList.toggle('on', c.dp);
    });
  }
};

RK.Knob = class {
  constructor(el, value, onChange) {
    this.el = el;
    this.ptr = el.querySelector('.ptr');
    this.onChange = onChange;
    this.value = value;
    // točkice skale oko potenciometra
    const dots = el.querySelector('.dots');
    for (let i = 0; i <= 10; i++) {
      const a = (-135 + 27 * i) * Math.PI / 180;
      const d = document.createElement('i');
      d.style.left = (50 + Math.sin(a) * 47) + '%';
      d.style.top = (50 - Math.cos(a) * 47) + '%';
      if (i === 0 || i === 10 || i === 5) { d.style.width = d.style.height = '4px'; d.style.margin = '-2px'; }
      dots.appendChild(d);
    }
    let startY = 0, startV = 0, active = false;
    el.addEventListener('pointerdown', (e) => {
      active = true; startY = e.clientY; startV = this.value;
      el.setPointerCapture(e.pointerId); e.preventDefault();
    });
    el.addEventListener('pointermove', (e) => {
      if (!active) return;
      const sens = e.shiftKey ? 600 : 160;
      this.set(startV + (startY - e.clientY) / sens, true);
    });
    const end = () => { active = false; };
    el.addEventListener('pointerup', end);
    el.addEventListener('pointercancel', end);
    el.addEventListener('wheel', (e) => { e.preventDefault(); this.set(this.value - Math.sign(e.deltaY) * 0.02, true); }, { passive: false });
    el.addEventListener('dblclick', () => this.set(el.dataset.center ? 0.5 : this.value, true));
    this.set(value, false);
  }

  set(v, notify) {
    this.value = Math.max(0, Math.min(1, v));
    this.ptr.style.transform = `rotate(${-135 + 270 * this.value}deg)`;
    if (notify && this.onChange) this.onChange(this.value);
  }
};
