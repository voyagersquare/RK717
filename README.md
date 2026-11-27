# RK717 — RK-717 Sampler

Samostalni softverski sampler za Windows. Rađen je po uzoru na klasične kompaktne semplere s početka 2000-ih: 8 padova, 4 banke, 6 efekata u stvarnom vremenu, sempliranje s mikrofona ili LINE IN ulaza u četiri kvalitete i memorijska kartica.

![RK-717](docs/screenshot.png)

## Pokretanje

### Kao desktop program (preporučeno)
Potreban je [Node.js](https://nodejs.org) 18 ili noviji.

```bash
npm install
```

```bash
npm start
```

Izrada Windows instalacije (`.exe` instaler i prijenosna `.exe` verzija):

```bash
npm run dist
```

**Preuzimanje:** https://github.com/voyagersquare/RK717/releases/latest

GitHub automatski radi novu verziju nakon svakog pusha na `main`. Za novu verziju u Releases povećaj `version` u `package.json`.

### U pregledniku
Datoteku `index.html` otvori u Chromeu ili Edgeu.

## Kontrole

| Kontrola | Funkcija |
|---|---|
| **VOLUME** | glavna glasnoća |
| **CONTROL** | parametar aktivnog efekta; u REC načinu služi kao **REC LEVEL** (s lampicom **PEAK**) |
| **PITCH** | visina tona ±12 polutonova, tempo se ne mijenja |
| **TIME** | time-stretch 0.5×–2×, visina tona se ne mijenja; zaslon pokazuje novi BPM |
| **DELAY** | jeka, CONTROL određuje vrijeme kašnjenja |
| **FILTER 1** | rezonantni niskopropusni filtar |
| **FILTER 2** | rezonantni pojasnopropusni filtar |
| **RING MOD** | prstenasti modulator |
| **BPM ▼▲ / TAP** | podešavanje tempa; TAP trepće u ritmu |
| 5 tipki ispod zaslona | HI-FI/STANDARD/LO-FI 1/LO-FI 2 · MONO/STEREO · TRIGGER/GATE · LOOP/ONE SHOT · NORMAL/REVERSE |
| **DEL** | brisanje: DEL → pad → DEL |
| **REC** | sempliranje: REC → prazan pad → REC (start) → REC (stop) |
| **MARK** | start/end točke: dok pad svira MARK (početak) pa MARK (kraj) |
| **CANCEL** | izlaz iz načina rada ili zaustavljanje svih padova |
| **REMAIN** | preostalo vrijeme; drži REMAIN + pad = odabir pada bez zvuka (CURRENT PAD) |
| **A/B · C/D** | banke: A/B interna memorija, C/D memorijska kartica |
| **HOLD** | zadržava padove u GATE načinu |
| **SOURCE** | efekt se primjenjuje i na ulaz; tada REC snima cijeli izlaz (resampling) |
| **MEMORY CARD** | umetanje, spremanje i učitavanje kartice (`.rkcard`) |
| **LINE IN / MIC / MIDI IN** | klik otvara postavke ulaza i MIDI-ja |

Ostalo:
- Desni klik na pad nudi učitavanje audio datoteke (WAV, MP3, FLAC…), izvoz u WAV i brisanje. Datoteke se mogu i povući mišem na pad.
- Tipkovnica: `1`–`8` padovi, `R` REC, `M` MARK, `H` HOLD, `S` SOURCE, `T` TAP, `F1`–`F6` efekti, `Esc` CANCEL, `?` upute.
- MIDI IN: note C4–G4 (60–67) sviraju padove 1–8. Početna nota mijenja se u postavkama.
- Semplovi i postavke spremaju se automatski i ostaju sačuvani između pokretanja.

## Struktura

```
index.html          izgled ploče uređaja
css/style.css       grafika, perspektiva i stol
js/dsp-worklet.js   audio jezgra: reprodukcija, efekti, snimanje
js/engine.js        AudioContext, ulaz, MIDI
js/storage.js       pohrana, WAV, kartica, kvalitete sempliranja
js/ui.js            7-segmentni zaslon i potenciometri
js/app.js           logika uređaja
electron/main.js    Windows program (Electron)
```
