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

GORNJI RED
  AUDIO / ASIO POSTAVKE — izlazni i ulazni uređaj, vrsta drivera (ASIO, Windows Audio, DirectSound),
                          frekvencija uzorkovanja i veličina međuspremnika (latencija).
  MIDI POSTAVKE         — MIDI kontroleri, MIDI kanal i nota za PAD 1.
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

START / END POINT (MARK)
  Dok pad svira pritisni MARK (početak), pa opet MARK (kraj). MARK svijetli kad je
  označeni dio aktivan; kad pad ne svira, MARK ga uključuje / isključuje.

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

BPM
  Jedan tempo za cijeli projekt: BPM na zaslonu samplera (TAP, ▲ / ▼, Shift = 0.1) i BPM
  sekvencera na televizoru su isti broj — promjena na jednom mijenja i drugo.

BANKE I MEMORIJA
  A/B = interna memorija (~32 s HI-FI mono), C/D = memorijska kartica (klik na MEMORY CARD).
  Niža kvaliteta i MONO = više vremena.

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
  Klik na ćeliju pali / gasi korak. Klik na ime reda svira taj pad.
  PLAY / STOP (ili razmaknica) · REC: udarci po padovima dok sekvenca svira upisuju se
  u najbliži korak · CLR briše korake trenutne banke · LEN 16 / 32 / 64 / 128 koraka ·
  BPM < > (Shift = 0.1) · PAGE < > i tipke ispod mreže biraju stranicu od 16 koraka.
  GATE i LOOP padovi u sekvenci sviraju jedan korak; ostali do kraja sempla.
  Sekvenca se sprema automatski.

TIPKOVNICA
  1–8 padovi · R REC · M MARK · H HOLD · S SOURCE · T TAP · P snimanje s računala
  Razmaknica PLAY/STOP sekvencera · Ctrl+C Copy PAD · Ctrl+V Paste PAD · F1–F6 efekti · Esc CANCEL · Del DEL · Tab A/B · Shift+Tab C/D · Q (drži) REMAIN · ↑/↓ BPM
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
