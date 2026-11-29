# RK717 — RK-717 Sampler

Samostalni sampler za Windows (C++ / JUCE) po uzoru na klasične kompaktne semplere s početka 2000-ih. Ima 8 padova, 4 banke, 6 efekata u stvarnom vremenu, sempliranje s mikrofona, LINE IN ulaza ili **izravno s računala** u četiri kvalitete, memorijsku karticu, **ASIO** i MIDI.

![RK-717](docs/screenshot.png)

**Preuzimanje:** https://github.com/voyagersquare/RK717/releases/latest
- `RK-717-Setup-x.y.z.exe` je instaler (izbornik Start, ikona na radnoj površini, deinstalacija).
- `RK-717-x.y.z-portable.exe` je prijenosna verzija koja radi bez instalacije.

GitHub automatski izrađuje novu verziju nakon svakog pusha na `main`. Za novo izdanje u Releases povećaj `VERSION` u `CMakeLists.txt`.

## FILE izbornik i projekti

Gore lijevo na zidu je izbornik **FILE**: New Project (`Ctrl+N`), Open Project… (`Ctrl+O`), Open Recent, Save Project (`Ctrl+S`), Save Project As… (`Ctrl+Shift+S`), **Export Song (MP3 / WAV)…**, **Audio / ASIO Settings…**, **MIDI Settings…** i Quit (`Ctrl+Q`).
- **Export Song**: cijela pjesma ili trenutni pattern u **WAV** (16 / 24 / 32-bit float, 44.1–96 kHz) ili **MP3** (128–320 kbps, 44.1 / 48 kHz, Windowsov ugrađeni enkoder), stereo ili mono, 1–8 ponavljanja, rep na kraju (0–8 s), normalizacija, naslov i izvođač (MP3). Izvoz ide u `Dokumenti\RK-717\Export`.
- **Audio / ASIO Settings**: vrsta drivera (**ASIO** — ASIO4ALL, FlexASIO, driveri zvučnih kartica — Windows Audio ili DirectSound), izlaz, ulaz (MIC / LINE IN), frekvencija uzorkovanja, latencija.
- **MIDI Settings**: MIDI kontroleri, MIDI kanal (ili svi) i nota za PAD 1.
- Projekt (`.rkproj`) je jedna datoteka sa svim semplovima banaka A–D, postavkama padova, sekvencama i tempom. Spremaju se u `Dokumenti\RK-717\Projects`.
- Kod zatvaranja programa s nespremljenim promjenama pojavi se pitanje **Save / Don't Save / Cancel**. Uz Don't Save se kod sljedećeg pokretanja vraća zadnje spremljeno stanje.
- Naziv projekta (i `*` za nespremljene promjene) piše pokraj FILE i u naslovu prozora.

## Televizor i step sekvencer

Sampler i ekran televizora **RK-TV** ugrađeni su jedno pokraj drugoga u vodoravni, istrošeni i hrđavi metalni ormarić na zidu od cigli: lijevo sampler, desno ekran. Na ekranu:
- **CH ▼ ▲ / MENU** prebacuje kanal: **CH 01 WAVE** (valni oblik trenutnog pada s MARK točkama i pozicijom reprodukcije) ili **CH 02 SEQ** (step sekvencer).
- **VOL – +** mijenja ukupnu glasnoću svih padova (traka MASTER VOL na ekranu), **POWER / STAND BY** pali i gasi ekran.

Step sekvencer (kanal 2):
- Tempo je zajednički: BPM na zaslonu samplera (TAP, ▲/▼) i BPM na televizoru su isti.
- **16, 32, 64 ili 128 koraka** (šesnaestinke), redovi su 8 padova trenutne banke, a uzorak se pamti za sve 4 banke.
- Klik na ćeliju pali korak i mijenja jačinu (**velocity**): 1. klik puna (127), 2. tiše (96), 3. još tiše (64), 4. najtiše (32), 5. klik briše korak; desni klik briše odmah. Tiši korak je tamniji, a bijeli stupić pokazuje jačinu. Klik na ime reda svira pad.
- **PLAY / STOP** (ili razmaknica), **REC** (udarci po padovima dok sekvenca svira upisuju se u najbliži korak), **CLR**, **LEN**, **BPM < >**, stranice po 16 koraka.
- Vrijeme se računa u audio jezgri, točno na uzorak. GATE pad svira jedan korak, LOOP pad se vrti do idućeg udarca ili STOP-a, ostali sviraju do kraja sempla.

## PATTERN i SONG (tipke ispod padova)

- **PATTERN**: kad svijetli, padovi 1–8 (u svakoj banci) biraju pattern **P1–P8** umjesto da sviraju, kao na SP-404 MK2. Sve što se nacrta u step sekvenceru sprema se u odabrani pattern; svaki pattern ima svoju duljinu (16–128 koraka). Ako sekvenca svira, novi pattern počinje kad trenutni dođe do kraja. Desni klik na pad u PATTERN načinu nudi **Copy PATTERN / Paste PATTERN / Obriši PATTERN** (ili `Ctrl+C` / `Ctrl+V`); kopija ima sve korake svih banaka, jačine i duljinu originala.
- Dok su uključene, tipke SONG i PATTERN imaju crveni svijetleći rub koji titra u ritmu, kao TAP.
- **SONG**: televizor prikazuje pjesmu s **32 mjesta**. Lijevi klik na mjesto otvara izbornik **Pattern 1–8** i **Empty**, desni klik ga prazni. **Ctrl + lijevi klik** na popunjeno mjesto i povlačenje na drugo mjesto kopira taj pattern (izvor ostaje). PLAY svira popunjena mjesta redom i vrti pjesmu ukrug.

## Kao pravi SP-202

- **Polifonija 4 glasa**: najviše 4 zvuka istovremeno; peti utiša najstariji.
- **Mute Groups** (dodatak, nema ih na originalu): desni klik na pad → **Mute Group** → None ili **Group 1–8**. Pad u grupi utiša druge padove iz iste grupe kad krene (rukom ili iz sekvencera, npr. zatvoreni i otvoreni hi-hat); padovi bez grupe ne režu jedan drugoga. Na zaslonu lijevo ispod BPM piše grupa trenutnog pada (npr. **grp:1**, a **grp:-** bez grupe). Grupa se sprema u projekt i kopira s Copy/Paste PAD.
- **BPM i petlje**: ako je BPM postavljen (▲/▼ ili TAP) prije snimanja, END se nakon snimanja sam postavi na cijeli broj otkucaja.

## Gornji red

| Tipka | Funkcija |
|---|---|
| **SNIMANJE S RAČUNALA** | kad svijetli, REC snima zvuk koji računalo reproducira (YouTube, Spotify, drugi programi…), bez kabela i virtualnih uređaja (WASAPI loopback) |
| **UPUTE** | kratke upute |
| **POWER** | uključivanje i isključivanje |

## Kontrole uređaja

| Kontrola | Funkcija |
|---|---|
| **VOLUME** | glasnoća **trenutnog pada** (svaki pad ima svoju; 79 = izvorna glasnoća). Ukupna glasnoća svih padova je **VOL – +** na televizoru |
| **Efekti** | **svaki pad ima svoj efekt**: tipka efekta uključuje ga samo na trenutnom padu (zadnji pritisnuti), pa ne utječe na ostale padove ni na sekvencu |
| **CONTROL** | parametar efekta trenutnog pada (pomakne se na vrijednost pada kad ga odabereš); u REC načinu služi kao **REC LEVEL** (s lampicom **PEAK**) |
| **PITCH** | visina tona ±12 polutonova, tempo se ne mijenja |
| **TIME** | time-stretch 0.5×–2×, visina tona se ne mijenja; zaslon pokazuje novi BPM |
| **DELAY** | jeka, vrijeme kašnjenja 20 ms – 1.5 s |
| **FILTER 1 / FILTER 2** | rezonantni niskopropusni / pojasnopropusni filtar |
| **RING MOD** | prstenasti modulator |
| **BPM ▼▲ / TAP** | podešavanje tempa; TAP trepće u ritmu |
| 5 tipki ispod zaslona | HI-FI/STANDARD/LO-FI 1/LO-FI 2 · MONO/STEREO · TRIGGER/GATE · LOOP/ONE SHOT · NORMAL/REVERSE |
| **DEL** | brisanje: DEL → pad → DEL |
| **REC** | sempliranje: REC → prazan pad → REC (start) → REC (stop) |
| **MARK** | kao na SP-202: MARK → pad (svira od početka) → MARK = START (pad + MARK zajedno = sam početak) → MARK = END. Drži MARK + pad = samo novi END. Markeri se vide na televizoru |
| **DEL + MARK** | **truncate**: drži DEL, pritisni MARK → pad → DEL trajno briše zvuk izvan START/END i oslobađa memoriju |
| **CANCEL** | izlaz iz načina rada ili zaustavljanje svih padova |
| **REMAIN** | preostalo vrijeme; drži REMAIN + pad = odabir pada bez zvuka (CURRENT PAD) |
| **A/B · C/D** | banke: A/B interna memorija kao na SP-202 (HI-FI 32 s, STANDARD 1:05, LO-FI 1 2:10, LO-FI 2 4:20; stereo troši duplo), C/D memorijska kartica |
| **HOLD** | zadržava padove u GATE načinu |
| **SOURCE** | efekt trenutnog pada primjenjuje se i na ulaz; tada REC snima cijeli izlaz (resampling) |
| **MEMORY CARD** | nova kartica (8–128 MB), spremanje i učitavanje kartice (`.rkcard`), vađenje |
| **MIC** | otvara audio postavke |

Ostalo:
- Desni klik na pad nudi učitavanje audio datoteke (WAV, AIFF, FLAC, OGG, MP3), izvoz u WAV, brisanje te **Copy PAD / Paste PAD**. Datoteke se mogu i povući mišem na pad.
- U prozoru za odabir datoteke označeni zvuk se odmah **preslušava** (prvih 45 sekundi); svira dok ne označiš drugu datoteku ili zatvoriš prozor.
- **Copy PAD / Paste PAD** kopira sempl i sve postavke pada (TRIGGER/GATE, LOOP, REVERSE, START/END točke, BPM) na drugi pad, i u drugu banku. Na tipkovnici `Ctrl+C` / `Ctrl+V` rade s trenutnim padom.
- Tipkovnica: `1`–`8` padovi, `R` REC, `M` MARK, `H` HOLD, `S` SOURCE, `T` TAP, `P` snimanje s računala, `F1`–`F6` efekti, `Esc` CANCEL, `Del` DEL, `Tab` A/B, `Shift+Tab` C/D, `Q` (drži) REMAIN, `↑`/`↓` BPM, `Ctrl+C` / `Ctrl+V` Copy / Paste PAD, razmaknica STOP svih zvukova i sekvencera (kad ništa ne svira, pokreće sekvencer).
- Potenciometri se okreću povlačenjem mišem gore/dolje ili kotačićem (Shift = fino); dvoklik vraća CONTROL na sredinu.
- Semplovi i postavke spremaju se automatski u `Dokumenti\RK-717`.

## Izrada iz izvornog koda

Potrebni su CMake 3.22+ i Visual Studio 2022 s komponentom „Desktop development with C++”. JUCE se preuzima automatski.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build --config Release
```

Za ASIO preuzmi [Steinberg ASIO SDK](https://www.steinberg.net/asiosdk) i dodaj `-DRK717_ASIO_SDK=<mapa SDK-a>` (mapa koja sadrži `common/iasiodrv.h`). Testovi audio jezgre se uključuju s `-DRK717_BUILD_TESTS=ON`.

## Struktura

```
Source/Main.cpp            program i prozor
Source/MainComponent.*     logika uređaja, perspektiva, miš, tipkovnica, MIDI, spremanje
Source/Face.*              crtanje ploče uređaja i raspored kontrola
Source/Tv.*                televizor: valni oblik i step sekvencer
Source/Engine.*            audio jezgra: padovi, sekvencer, efekti, ulaz, snimanje, kvalitete
Source/LoopbackCapture.*   snimanje zvuka s računala (WASAPI loopback)
Source/Dialogs.*           AUDIO/ASIO, MIDI, upute, memorijska kartica
Source/Storage.*           čitanje/pisanje audio datoteka
Tests/EngineTests.cpp      testovi audio jezgre
installer/RK717.iss        Windows instaler (Inno Setup)
```

ASIO je zaštitni znak tvrtke Steinberg Media Technologies GmbH. Font Liberation Sans koristi se pod licencom SIL Open Font License (`Resources/LiberationSans-OFL.txt`).
Pozadina (zid, hrđavi ormarić, cijevi i sunčeve sjene) renderirana je u Blenderu skriptom `blender/scene.py` (`blender -b -P blender/scene.py -- <mapa_tekstura> <izlaz.png> 3200 1800 96 bg`). Kablovi preko samplera i ekrana su zaseban prozirni sloj (načini `cables` i `shadows`, spojeni u `Resources/Overlay.png`).
Teksture se temelje na „Large Red Bricks” (Rob Tuytel) i „Rusty Metal Sheet” (Amal Kumar) s [Poly Havena](https://polyhaven.com), licenca CC0 (`Resources/TEXTURES.txt`).
