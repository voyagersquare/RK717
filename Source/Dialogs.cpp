#include "Dialogs.h"
#include "MainComponent.h"
#include "Face.h"

namespace rk
{
static juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

static const juce::Colour bg (0xff1d1e21), fg (0xffdddddd), accent (0xffe8462a);

/** Jednostavan izgled prozora u bojama uređaja. */
struct DialogLook : public juce::LookAndFeel_V4
{
    DialogLook()
    {
        setColourScheme (juce::LookAndFeel_V4::getDarkColourScheme());
        setDefaultSansSerifTypeface (faceFont (14.0f, false).getTypefacePtr());
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2e3035));
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff111111));
        setColour (juce::ToggleButton::tickColourId, accent);
        setColour (juce::Slider::thumbColourId, accent);
    }
};
static DialogLook& look() { static DialogLook l; return l; }

static void launch (juce::Component* content, const juce::String& title, juce::Component::SafePointer<juce::DialogWindow>& keep)
{
    if (keep != nullptr) { keep->toFront (true); delete content; return; }
    content->setLookAndFeel (&look());
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = title;
    o.dialogBackgroundColour = bg;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    keep = o.launchAsync();
}

// ------------------------------------------------------------------------------------------
// AUDIO / ASIO
struct AudioSettings : public juce::Component, private juce::ChangeListener
{
    AudioSettings (juce::AudioDeviceManager& d, std::function<void()> cb) : dm (d), onChange (std::move (cb)),
        selector (d, 0, 2, 0, 2, false, false, true, false)
    {
        info.setText (u8 ("Vrsta drivera: ASIO (ASIO4ALL, FlexASIO i ASIO driveri zvučnih kartica), Windows Audio ili DirectSound.\n"
                          "Ulazni kanali = MIC / LINE IN za sempliranje. Za snimanje zvuka koji svira računalo koristi tipku SNIMANJE S RAČUNALA."),
                      juce::dontSendNotification);
        info.setColour (juce::Label::textColourId, juce::Colour (0xffaaaaaa));
        info.setFont (juce::FontOptions (13.0f));
        addAndMakeVisible (info);
        addAndMakeVisible (selector);
        dm.addChangeListener (this);
       #if ! JUCE_ASIO && JUCE_WINDOWS
        asioNote.setText (u8 ("Ova verzija je izrađena bez ASIO podrške."), juce::dontSendNotification);
        addAndMakeVisible (asioNote);
       #endif
        setSize (560, 470);
    }
    ~AudioSettings() override { dm.removeChangeListener (this); if (onChange) onChange(); }
    void changeListenerCallback (juce::ChangeBroadcaster*) override { if (onChange) onChange(); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        info.setBounds (r.removeFromTop (48));
        asioNote.setBounds (r.removeFromBottom (20));
        selector.setBounds (r);
    }
    juce::AudioDeviceManager& dm;
    std::function<void()> onChange;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label info, asioNote;
};

void showAudioSettings (juce::AudioDeviceManager& dm, std::function<void()> onChange)
{
    static juce::Component::SafePointer<juce::DialogWindow> w;
    launch (new AudioSettings (dm, std::move (onChange)), u8 ("RK-717 — AUDIO / ASIO postavke"), w);
}

// ------------------------------------------------------------------------------------------
// MIDI
struct MidiSettings : public juce::Component, private juce::Timer
{
    explicit MidiSettings (MainComponent& m) : mc (m)
    {
        title.setText (u8 ("MIDI IN — ulazi"), juce::dontSendNotification);
        title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        title.setColour (juce::Label::textColourId, accent);
        addAndMakeVisible (title);

        chLabel.setText (u8 ("MIDI kanal"), juce::dontSendNotification);
        addAndMakeVisible (chLabel);
        channel.addItem (u8 ("Svi kanali (Omni)"), 1);
        for (int i = 1; i <= 16; ++i) channel.addItem ("Kanal " + juce::String (i), i + 1);
        channel.setSelectedId (mc.midiChannel + 1, juce::dontSendNotification);
        channel.onChange = [this] { mc.midiChannel = channel.getSelectedId() - 1; mc.onMidiSettingsChanged(); };
        addAndMakeVisible (channel);

        noteLabel.setText (u8 ("Nota za PAD 1 (padovi 1–8 su uzastopne note)"), juce::dontSendNotification);
        addAndMakeVisible (noteLabel);
        for (int n = 0; n <= 120; ++n)
            note.addItem (juce::MidiMessage::getMidiNoteName (n, true, true, 4) + "  (" + juce::String (n) + ")", n + 1);
        note.setSelectedId (mc.midiBase + 1, juce::dontSendNotification);
        note.onChange = [this] { mc.midiBase = note.getSelectedId() - 1; mc.onMidiSettingsChanged(); };
        addAndMakeVisible (note);

        refresh.setButtonText (u8 ("Osvježi popis"));
        refresh.onClick = [this] { rebuild(); };
        addAndMakeVisible (refresh);

        rebuild();
        startTimer (2000);
        setSize (440, 380);
    }

    void rebuild()
    {
        toggles.clear();
        devices = juce::MidiInput::getAvailableDevices();
        auto& dm = mc.getDeviceManager();
        for (const auto& d : devices)
        {
            auto* t = toggles.add (new juce::ToggleButton (d.name));
            t->setToggleState (dm.isMidiInputDeviceEnabled (d.identifier), juce::dontSendNotification);
            const auto id = d.identifier;
            t->onClick = [this, t, id] { mc.getDeviceManager().setMidiInputDeviceEnabled (id, t->getToggleState()); mc.onMidiSettingsChanged(); };
            addAndMakeVisible (t);
        }
        empty.setText (devices.isEmpty() ? u8 ("Nije pronađen nijedan MIDI uređaj. Spoji kontroler i klikni Osvježi popis.") : juce::String(), juce::dontSendNotification);
        addAndMakeVisible (empty);
        resized();
    }

    void timerCallback() override
    {
        const auto now = juce::MidiInput::getAvailableDevices();
        if (now != devices) rebuild();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        title.setBounds (r.removeFromTop (24));
        auto list = r.removeFromTop (150);
        empty.setBounds (list.removeFromTop (40));
        list.setY (list.getY() - 40);
        for (auto* t : toggles) t->setBounds (list.removeFromTop (24));
        r.removeFromTop (6);
        refresh.setBounds (r.removeFromTop (26).removeFromLeft (140));
        r.removeFromTop (10);
        chLabel.setBounds (r.removeFromTop (22)); channel.setBounds (r.removeFromTop (26));
        r.removeFromTop (8);
        noteLabel.setBounds (r.removeFromTop (22)); note.setBounds (r.removeFromTop (26));
    }

    MainComponent& mc;
    juce::Array<juce::MidiDeviceInfo> devices;
    juce::OwnedArray<juce::ToggleButton> toggles;
    juce::Label title, chLabel, noteLabel, empty;
    juce::ComboBox channel, note;
    juce::TextButton refresh;
};

void showMidiSettings (MainComponent& mc)
{
    static juce::Component::SafePointer<juce::DialogWindow> w;
    launch (new MidiSettings (mc), u8 ("RK-717 — MIDI postavke"), w);
}

// ------------------------------------------------------------------------------------------
// UPUTE
static const char* helpText = R"(RK-717 — UPUTE

FILE (gore lijevo na stolu)
  New Project (Ctrl+N) · Open Project… (Ctrl+O) · Open Recent · Save Project (Ctrl+S)
  Save Project As… (Ctrl+Shift+S) · Quit (Ctrl+Q)
  Projekt (.rkproj) sadrži sve semplove banaka A–D, postavke padova, sekvence i tempo.
  Kod zatvaranja programa s nespremljenim promjenama pojavi se pitanje Save / Don't Save / Cancel.
  Don't Save: kod sljedećeg pokretanja vraća se zadnje spremljeno stanje projekta.

  Export Song (MP3 / WAV)… — izvoz cijele pjesme ili trenutnog patterna: WAV (16/24/32-bit float,
     44.1–96 kHz) ili MP3 (128–320 kbps, 44.1/48 kHz), stereo/mono, ponavljanja, rep na kraju,
     normalizacija, naslov i izvođač. Datoteke idu u Dokumenti\RK-717\Export.
  Audio / ASIO Settings… — izlazni i ulazni uređaj, vrsta drivera (ASIO, Windows Audio,
     DirectSound), frekvencija uzorkovanja i veličina međuspremnika (latencija).
  MIDI Settings… — MIDI kontroleri, MIDI kanal i nota za PAD 1.

GORNJI RED
  SNIMANJE S RAČUNALA   — kad svijetli, REC snima zvuk koji računalo reproducira
                          (YouTube, Spotify, drugi programi…) umjesto MIC / LINE IN ulaza.
  UPUTE                 — ovaj prozor.
  POWER                 — uključuje / isključuje uređaj.

SEMPLIRANJE
  REC → prazni padovi trepću → odaberi pad → REC (start) → REC (stop).
  Prije starta 1. tipkom ispod zaslona odaberi kvalitetu (HI-FI / STANDARD / LO-FI 1 / LO-FI 2),
  a 2. tipkom MONO / STEREO. U REC načinu CONTROL je REC LEVEL, a PEAK svijetli kod prebuđenja.
  Zaslon pokazuje preostale sekunde.
  Ako je uključen SOURCE, snima se cijeli izlaz (padovi + ulaz + efekt) — resampling.

REPRODUKCIJA
  3. tipka: TRIGGER / GATE · 4. tipka: LOOP / ONE SHOT · 5. tipka: NORMAL / REVERSE (za trenutni pad).
  HOLD zadržava padove u GATE načinu. CANCEL izlazi iz bilo kojeg načina, a u normalnom
  načinu zaustavlja sve padove.
  RAZMAKNICA = STOP: zaustavlja sve zvukove i sekvencer. Kad ništa ne svira, pokreće sekvencer.

START / END POINT (MARK) — kao na SP-202, po sluhu dok zvuk svira
  MARK (trepće) → pad: sempl svira od samog početka → MARK na mjestu početka = START
  (pad i MARK zajedno = START na samom početku) → MARK na mjestu kraja = END.
  Granice se spreme, a MARK svijetli kad pad ima označeni dio. CANCEL prekida.
  Samo novi kraj: drži MARK i pritisni pad — svira od postojećeg START-a, pa MARK = novi END.
  MARK je nedestruktivan (samo sakriva dijelove izvan granica); markeri se vide na televizoru.

TRUNCATE — trajno rezanje viška zvuka
  Drži DEL i pritisni MARK (DEL i MARK trepću) → odaberi pad → DEL potvrđuje.
  Zvuk izvan START/END se trajno briše i memorija se oslobađa. CANCEL odustaje.

BPM I PETLJE
  Ako je BPM postavljen (▲ / ▼ ili TAP) prije snimanja, nakon snimanja END se sam postavi tako
  da sempl traje cijeli broj otkucaja u tom tempu — petlja odmah sjeda u ritam.

BRISANJE
  DEL → puni padovi trepću → odaberi pad → DEL potvrđuje. CANCEL odustaje.

REMAIN / CURRENT PAD
  Drži REMAIN: zaslon pokazuje preostale sekunde. Drži REMAIN i pritisni pad =
  odabir trenutnog pada bez zvuka.

VOLUME (sampler) — glasnoća TRENUTNOG pada
  Svaki pad ima svoju glasnoću; kad odabereš drugi pad, VOLUME pokazuje njegovu vrijednost
  (zaslon kratko pokaže broj 0–99, 79 = izvorna glasnoća). Ukupna glasnoća je VOL – + na televizoru.

EFEKTI — svaki pad ima SVOJ efekt
  Tipka efekta uključuje / isključuje efekt na TRENUTNOM padu (zadnji pritisnuti ili odabran
  s REMAIN + pad). Ostali padovi i sekvenca na televizoru ostaju bez promjene.
  CONTROL mijenja efekt trenutnog pada; kad odabereš drugi pad, CONTROL pokazuje njegovu
  vrijednost. Svaki pad ima i svoju jeku (DELAY rep se čuje i nakon kraja sempla).
  Copy PAD / Paste PAD kopira i efekt. U REC načinu CONTROL je REC LEVEL (posebna vrijednost).
  PITCH     visina tona ±12 polutonova bez promjene tempa
  TIME      time-stretch 0.5×–2× bez promjene visine; zaslon pokazuje novi BPM
  DELAY     jeka, vrijeme kašnjenja 20 ms – 1.5 s
  FILTER 1  rezonantni niskopropusni filtar
  FILTER 2  rezonantni pojasnopropusni filtar
  RING MOD  prstenasti modulator
  SOURCE    efekt trenutnog pada primjenjuje se i na ulaz (MIC / LINE IN / računalo)

BPM (tempo)
  Jedan tempo za cijeli projekt: BPM na zaslonu samplera (TAP, ▲ / ▼, Shift = 0.1) i BPM
  sekvencera na televizoru su isti broj — promjena na jednom mijenja i drugo.

BANKE I MEMORIJA
  A/B = interna memorija kao na SP-202: HI-FI 32 s, STANDARD 1:05, LO-FI 1 2:10, LO-FI 2 4:20
  (mono; STEREO troši duplo). C/D = memorijska kartica (klik na MEMORY CARD).
  POLIFONIJA: najviše 4 zvuka istovremeno — peti utiša najstariji.
  MUTE GROUPS (nema ih na originalu): desni klik na pad → Mute Group → None / Group 1–8.
  Pad u grupi utiša druge padove iz iste grupe kad krene (rukom ili iz sekvencera);
  padovi bez grupe ne režu jedan drugoga. Na zaslonu (lijevo ispod BPM) piše grupa trenutnog
  pada, npr. grp:1 (grp:- = bez grupe).

DATOTEKE
  Desni klik na pad: učitaj WAV / AIFF / FLAC / OGG / MP3, izvezi WAV, obriši.
  U prozoru za odabir datoteke označeni zvuk se odmah preslušava (prvih 45 s).
  Datoteke se mogu povući mišem na pad. Sve se sprema u Dokumenti\RK-717.

COPY PAD / PASTE PAD
  Desni klik na pad → Copy PAD, pa desni klik na drugi pad → Paste PAD (može i u drugu banku).
  Kopira se sempl i sve postavke pada: TRIGGER/GATE, LOOP, REVERSE, START/END točke i BPM.
  Tipkovnica: Ctrl+C kopira trenutni pad, Ctrl+V ga lijepi na trenutni pad
  (trenutni pad = zadnji pritisnuti; bez zvuka se bira s REMAIN + pad).

TELEVIZOR (desno na stolu)
  POWER / STAND BY — pali i gasi ekran (lampica: zelena = radi, crvena = ugašen).
  CH ▼ ▲ ili MENU — kanal 1 WAVE (valni oblik trenutnog pada, MARK točke, pozicija reprodukcije)
                    ili kanal 2 SEQ (step sekvencer).
  VOL – + — UKUPNA glasnoća svih padova (traka MASTER VOL na ekranu).

STEP SEKVENCER (kanal 2)
  Redovi su 8 padova trenutne banke (A/B, C/D), stupci su koraci (šesnaestinke).
  Klik na ćeliju pali korak i mijenja jačinu (velocity): 1. klik = puna (127), 2. = tiše (96),
  3. = još tiše (64), 4. = najtiše (32), 5. klik briše korak. Desni klik briše odmah.
  Tiši korak je tamniji, a bijeli stupić pokazuje jačinu. Klik na ime reda svira taj pad.
  PLAY / STOP (ili razmaknica) · REC: udarci po padovima dok sekvenca svira upisuju se
  u najbliži korak · CLR briše korake trenutne banke · LEN 16 / 32 / 64 / 128 koraka ·
  BPM < > (Shift = 0.1) · PAGE < > i tipke ispod mreže biraju stranicu od 16 koraka.
  U sekvenci GATE pad svira jedan korak, LOOP pad se vrti do idućeg udarca / STOP-a,
  a ostali sviraju do kraja sempla.
  Sekvenca se sprema automatski.

PATTERN (tipka ispod padova)
  Kad svijetli, padovi 1–8 (u svakoj banci) biraju pattern P1–P8 umjesto da sviraju —
  kao na SP-404 MK2. Odabrani pattern svijetli, a sve što se nacrta u step sekvenceru
  (kanal 2) sprema se u njega. Svaki pattern ima svoju duljinu (LEN 16–128).
  Točkica na padu = pattern ima korake. Ako sekvenca svira, novi pattern počinje kad
  trenutni dođe do kraja (pad trepće dok čeka). Isključi PATTERN da padovi opet sviraju.
  Desni klik na pad u PATTERN načinu: Copy PATTERN / Paste PATTERN / Obriši PATTERN
  (Ctrl+C / Ctrl+V za trenutni pattern). Kopija je ista kao original: koraci svih padova
  u svim bankama, jačine (velocity) i duljina.

SONG (tipka ispod padova)
  Kad svijetli, televizor prikazuje pjesmu: 32 mjesta za patterne.
  Lijevi klik na mjesto: izbornik Pattern 1–8 (P1–P8) i Empty. Desni klik: prazno.
  Ctrl + lijevi klik na popunjeno mjesto i povuci na drugo mjesto: kopija tog patterna
  (izvor ostaje; ako cilj nije prazan, zamijeni se).
  PLAY (ili razmaknica) svira popunjena mjesta redom (prazna se preskaču) i vrti pjesmu ukrug.
  CLR briše pjesmu. Isključi SONG za povratak na uređivanje patterna.

TIPKOVNICA
  1–8 padovi · R REC · M MARK · H HOLD · S SOURCE · T TAP · P snimanje s računala
  Razmaknica STOP svih zvukova (ili PLAY kad ništa ne svira) · Ctrl+C Copy PAD · Ctrl+V Paste PAD · F1–F6 efekti · Esc CANCEL · Del DEL · Tab A/B · Shift+Tab C/D · Q (drži) REMAIN · ↑/↓ BPM
  Potenciometri: povlačenje mišem gore/dolje ili kotačić (Shift = fino).
)";

void showHelp()
{
    static juce::Component::SafePointer<juce::DialogWindow> w;
    auto* ed = new juce::TextEditor();
    ed->setMultiLine (true);
    ed->setReadOnly (true);
    ed->setScrollbarsShown (true);
    ed->setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
    ed->setColour (juce::TextEditor::backgroundColourId, bg);
    ed->setColour (juce::TextEditor::textColourId, fg);
    ed->setText (u8 (helpText));
    ed->setSize (760, 620);
    launch (ed, u8 ("RK-717 — upute"), w);
}

// ------------------------------------------------------------------------------------------
// IZVOZ PJESME (WAV / MP3)
struct ExportDialog : public juce::Component
{
    ExportDialog (const ExportSettings& d, bool mp3Ok, int editPat, bool songOk,
                  std::function<double (const ExportSettings&)> len, std::function<void (const ExportSettings&)> cb)
        : es (d), mp3Available (mp3Ok), lengthSec (std::move (len)), onExport (std::move (cb))
    {
        auto label = [this] (juce::Label& l, const juce::String& t) { l.setText (t, juce::dontSendNotification); l.setJustificationType (juce::Justification::centredRight); addAndMakeVisible (l); };
        label (lWhat, u8 ("Izvoz")); label (lFormat, "Format"); label (lFile, u8 ("Datoteka")); label (lRate, u8 ("Frekvencija"));
        label (lBits, "WAV"); label (lKbps, "MP3"); label (lCh, u8 ("Kanali")); label (lRep, u8 ("Ponavljanja")); label (lTail, u8 ("Rep na kraju"));
        label (lTitle, u8 ("Naslov")); label (lArtist, u8 ("Izvođač"));

        what.addItem (u8 ("Cijela pjesma (SONG)"), 1);
        what.addItem (u8 ("Trenutni pattern P") + juce::String (editPat + 1), 2);
        what.setItemEnabled (1, songOk);
        what.setSelectedId (es.wholeSong && songOk ? 1 : 2, juce::dontSendNotification);
        format.addItem (u8 ("WAV (nekomprimirano)"), 1);
        format.addItem (mp3Available ? u8 ("MP3") : u8 ("MP3 (samo u Windows verziji)"), 2);
        format.setItemEnabled (2, mp3Available);
        format.setSelectedId (es.mp3 && mp3Available ? 2 : 1, juce::dontSendNotification);
        for (int sr : { 44100, 48000, 88200, 96000 }) rate.addItem (juce::String (sr) + " Hz", sr);
        rate.setSelectedId ((int) es.sampleRate, juce::dontSendNotification);
        bits.addItem ("16-bit", 16); bits.addItem ("24-bit", 24); bits.addItem ("32-bit float", 32);
        bits.setSelectedId (es.wavBits, juce::dontSendNotification);
        for (int k : { 128, 160, 192, 224, 256, 320 }) kbps.addItem (juce::String (k) + " kbps (CBR)", k);
        kbps.setSelectedId (es.mp3Kbps, juce::dontSendNotification);
        channels.addItem ("Stereo", 1); channels.addItem ("Mono", 2);
        channels.setSelectedId (es.mono ? 2 : 1, juce::dontSendNotification);
        for (int r = 1; r <= 8; ++r) repeats.addItem (juce::String (r) + "x", r);
        repeats.setSelectedId (es.repeats, juce::dontSendNotification);
        for (int t : { 0, 1, 2, 4, 8 }) tail.addItem (juce::String (t) + " s", t + 1);
        tail.setSelectedId ((int) es.tailSec + 1, juce::dontSendNotification);
        normalize.setButtonText (u8 ("Normaliziraj (vrh na -0.3 dB)"));
        normalize.setToggleState (es.normalize, juce::dontSendNotification);
        fileEd.setText (es.file.getFullPathName(), false);
        title.setText (es.title, false); artist.setText (es.artist, false);
        browse.setButtonText (u8 ("Odaberi…"));
        browse.onClick = [this] { chooseFile(); };
        exportBtn.setButtonText ("Export");
        cancelBtn.setButtonText ("Cancel");
        exportBtn.onClick = [this] { doExport(); };
        cancelBtn.onClick = [this] { close(); };
        info.setColour (juce::Label::textColourId, juce::Colour (0xffaaaaaa));
        for (auto* c : std::initializer_list<juce::Component*> { &what, &format, &rate, &bits, &kbps, &channels, &repeats, &tail, &normalize, &fileEd, &browse, &title, &artist, &exportBtn, &cancelBtn, &info })
            addAndMakeVisible (c);
        for (auto* cb : { &what, &format, &rate, &bits, &kbps, &channels, &repeats, &tail })
            cb->onChange = [this] { update(); };
        update();
        setSize (520, 470);
    }

    static juce::File pathOf (const juce::String& t)
    {
        const auto p = t.trim();
        return juce::File::isAbsolutePath (p) ? juce::File (p) : juce::File();
    }

    ExportSettings read() const
    {
        ExportSettings r = es;
        r.wholeSong = what.getSelectedId() == 1;
        r.mp3 = format.getSelectedId() == 2;
        r.sampleRate = rate.getSelectedId();
        r.wavBits = bits.getSelectedId();
        r.mp3Kbps = kbps.getSelectedId();
        r.mono = channels.getSelectedId() == 2;
        r.repeats = repeats.getSelectedId();
        r.tailSec = tail.getSelectedId() - 1;
        r.normalize = normalize.getToggleState();
        r.file = pathOf (fileEd.getText());
        r.title = title.getText(); r.artist = artist.getText();
        return r;
    }

    void update()
    {
        const bool mp3 = format.getSelectedId() == 2;
        // MP3 enkoder radi s 44.1 i 48 kHz
        rate.setItemEnabled (88200, ! mp3); rate.setItemEnabled (96000, ! mp3);
        if (mp3 && rate.getSelectedId() > 48000) rate.setSelectedId (48000, juce::dontSendNotification);
        bits.setEnabled (! mp3); kbps.setEnabled (mp3); title.setEnabled (mp3); artist.setEnabled (mp3);
        auto f = pathOf (fileEd.getText());
        if (f != juce::File()) fileEd.setText (f.withFileExtension (mp3 ? "mp3" : "wav").getFullPathName(), false);
        const auto r = read();
        const double sec = lengthSec ? lengthSec (r) : 0;
        const double mb = r.mp3 ? sec * r.mp3Kbps / 8.0 / 1000.0 : sec * r.sampleRate * (r.mono ? 1 : 2) * (r.wavBits / 8) / 1048576.0;
        info.setText (u8 ("Trajanje ≈ ") + juce::String ((int) sec / 60) + ":" + juce::String ((int) sec % 60).paddedLeft ('0', 2)
                      + u8 ("   ·   veličina ≈ ") + juce::String (mb, 1) + " MB", juce::dontSendNotification);
    }

    void chooseFile()
    {
        const bool mp3 = format.getSelectedId() == 2;
        chooser = std::make_unique<juce::FileChooser> ("Export", pathOf (fileEd.getText()), mp3 ? "*.mp3" : "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, mp3] (const juce::FileChooser& fc)
            {
                if (fc.getResult() != juce::File()) { fileEd.setText (fc.getResult().withFileExtension (mp3 ? "mp3" : "wav").getFullPathName(), false); update(); }
            });
    }

    void doExport()
    {
        const auto r = read();
        if (r.file == juce::File()) { chooseFile(); return; }
        auto cb = onExport;
        close();
        juce::MessageManager::callAsync ([cb, r] { cb (r); });
    }

    void close()
    {
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0), delete w;
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        auto row = [&r] (juce::Label& l, std::initializer_list<juce::Component*> cs)
        {
            auto line = r.removeFromTop (26); r.removeFromTop (6);
            l.setBounds (line.removeFromLeft (100));
            line.removeFromLeft (8);
            const int w = line.getWidth() / (int) cs.size();
            for (auto* c : cs) c->setBounds (line.removeFromLeft (w).reduced (cs.size() > 1 ? 2 : 0, 0));
        };
        row (lWhat, { &what });
        row (lFormat, { &format });
        {
            auto line = r.removeFromTop (26); r.removeFromTop (6);
            lFile.setBounds (line.removeFromLeft (100)); line.removeFromLeft (8);
            browse.setBounds (line.removeFromRight (90));
            fileEd.setBounds (line.withTrimmedRight (6));
        }
        row (lRate, { &rate });
        row (lBits, { &bits });
        row (lKbps, { &kbps });
        row (lCh, { &channels });
        row (lRep, { &repeats });
        row (lTail, { &tail });
        row (lTitle, { &title });
        row (lArtist, { &artist });
        normalize.setBounds (r.removeFromTop (24).withTrimmedLeft (108));
        info.setBounds (r.removeFromTop (22).withTrimmedLeft (108));
        auto b = r.removeFromBottom (30);
        cancelBtn.setBounds (b.removeFromRight (100));
        b.removeFromRight (8);
        exportBtn.setBounds (b.removeFromRight (100));
    }

    ExportSettings es;
    bool mp3Available;
    std::function<double (const ExportSettings&)> lengthSec;
    std::function<void (const ExportSettings&)> onExport;
    juce::Label lWhat, lFormat, lFile, lRate, lBits, lKbps, lCh, lRep, lTail, lTitle, lArtist, info;
    juce::ComboBox what, format, rate, bits, kbps, channels, repeats, tail;
    juce::ToggleButton normalize;
    juce::TextEditor fileEd, title, artist;
    juce::TextButton browse, exportBtn, cancelBtn;
    std::unique_ptr<juce::FileChooser> chooser;
};

void showExportDialog (const ExportSettings& d, bool mp3Available, int editPattern, bool songHasPatterns,
                       std::function<double (const ExportSettings&)> lengthSec, std::function<void (const ExportSettings&)> onExport)
{
    static juce::Component::SafePointer<juce::DialogWindow> w;
    if (w != nullptr) delete w.getComponent();
    launch (new ExportDialog (d, mp3Available, editPattern, songHasPatterns, std::move (lengthSec), std::move (onExport)), "RK-717 - Export Song", w);
}

// ------------------------------------------------------------------------------------------
// MEMORIJSKA KARTICA
struct CardDialog : public juce::Component
{
    CardDialog (bool inserted, int mb, double used, double cap, std::function<void (int, int)> cb) : callback (std::move (cb))
    {
        juce::String t = inserted
            ? u8 ("Kartica je umetnuta: ") + juce::String (mb) + u8 (" MB (≈ ") + juce::String (juce::roundToInt (cap)) + u8 (" s HI-FI mono).\nZauzeto ≈ ")
                + juce::String (juce::roundToInt (used)) + u8 (" s, slobodno ≈ ") + juce::String (juce::roundToInt (juce::jmax (0.0, cap - used))) + u8 (" s.\nBanke C i D su na kartici.")
            : u8 ("Kartica nije umetnuta — banke C i D nisu dostupne.");
        status.setText (t, juce::dontSendNotification);
        status.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (status);
        if (! inserted)
        {
            for (int s : { 8, 16, 32, 64, 128 }) size.addItem (juce::String (s) + " MB", s);
            size.setSelectedId (64, juce::dontSendNotification);
            addAndMakeVisible (size);
            add (u8 ("Umetni novu (formatiranu) karticu"), [this] { act (1); });
        }
        else
        {
            add (u8 ("Spremi karticu u datoteku…"), [this] { act (2); });
            add (u8 ("Izvadi karticu"), [this] { act (4); });
        }
        add (u8 ("Učitaj karticu iz datoteke…"), [this] { act (3); });
        setSize (420, 210);
    }
    void add (const juce::String& t, std::function<void()> f)
    {
        auto* b = buttons.add (new juce::TextButton (t));
        b->onClick = std::move (f);
        addAndMakeVisible (b);
    }
    void act (int a)
    {
        const int mb = size.getSelectedId() > 0 ? size.getSelectedId() : 64;
        auto cb = callback;
        if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState (0), delete w;
        juce::MessageManager::callAsync ([cb, a, mb] { cb (a, mb); });
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        status.setBounds (r.removeFromTop (64));
        if (size.isVisible()) { size.setBounds (r.removeFromTop (26).removeFromLeft (160)); r.removeFromTop (8); }
        for (auto* b : buttons) { b->setBounds (r.removeFromTop (28)); r.removeFromTop (6); }
    }
    std::function<void (int, int)> callback;
    juce::Label status;
    juce::ComboBox size;
    juce::OwnedArray<juce::TextButton> buttons;
};

void showCardDialog (bool inserted, int mb, double usedSec, double capSec, std::function<void (int, int)> cb)
{
    static juce::Component::SafePointer<juce::DialogWindow> w;
    if (w != nullptr) delete w.getComponent();
    launch (new CardDialog (inserted, mb, usedSec, capSec, std::move (cb)), u8 ("RK-717 — memorijska kartica"), w);
}
} // namespace rk
