#pragma once
// RK-717 — glavni prozor: logika uređaja, crtanje u perspektivi, miš/tipkovnica/MIDI.
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Face.h"
#include "Tv.h"
#include "Dialogs.h"

namespace rk
{
struct PadCfg
{
    bool gate = false, loop = false, reverse = false, markOn = false;
    int markStart = -1, markEnd = -1;
    double bpm = 0;
    Fx fx = Fx::None;      // efekt samo ovog pada
    float fxCtl = 0.5f;    // CONTROL za efekt ovog pada
    float vol = 0.8f;      // VOLUME ovog pada (0.8 = bez promjene)
    int muteGroup = 0;     // Mute Group 1–8 (0 = bez grupe)
};

class MainComponent : public juce::Component,
                      private juce::Timer,
                      public juce::FileDragAndDropTarget,
                      private juce::MidiInputCallback
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void saveAll();

    // za dijaloge
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager; }
    int midiBase = 60, midiChannel = 0; // 0 = svi kanali
    void onMidiSettingsChanged() { saveSettingsSoon(); }
    /** zatvaranje programa: pita za spremanje (Save / Don't Save / Cancel), pa poziva quitNow */
    void requestQuit (std::function<void()> quitNow);
    void updateTitle();

private:
    enum class Mode { Normal, RecStandby, RecArmed, Recording, Del, DelSel,
                      MarkWait, MarkStart, MarkEnd,     // MARK: čeka pad / čeka START / čeka END
                      TruncSel, TruncConfirm };         // DEL + MARK: trajno rezanje (truncate)

    // ---- logika ----
    void timerCallback() override;
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void press (Ctl c, const juce::MouseEvent* e);
    void release (Ctl c);
    void powerOn();
    void powerOff();
    void padDown (int pad);
    void padUp (int pad);
    bool startPad (int pad);
    void stopSlot (int slot);
    void recButton();
    void exitRec();
    void stopRecording (bool discard);
    void cancel();
    void delButton();
    void markButton();
    void doTruncate (int slot);
    void autoLoopPoints (int slot);
    void bankButton (bool card);
    void fxButton (Fx f);
    void modeButton (int m);
    void holdButton();
    void sourceButton();
    void pcButton();
    void tap();
    void setControl (float v);
    bool recModeActive() const { return mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording; }
    Fx curFx() const { return cfg[(size_t) slotOf (cur)].fx; }
    /** položaj potenciometra CONTROL: REC LEVEL pri sempliranju, inače CONTROL efekta trenutnog pada */
    float knobValue() const { return recModeActive() ? recLevel : cfg[(size_t) slotOf (cur)].fxCtl; }
    /** efekti svih padova i SOURCE efekt (trenutni pad) prema audio jezgri */
    void syncFx();
    void applyInGain();
    void flash (const juce::String& t, int ms = 900);
    juce::String displayText();
    juce::String ctlText();
    double curBpm();
    void setCurBpm (double b);
    static juce::String fmtBpm (double b);
    void updateFace();

    // ---- memorija ----
    double capacitySec (bool card) const;
    double usedSec (bool card) const;
    /** zauzeta memorija kad bi na padu 'slot' bio sempl 'smp' (isti sempl na više padova broji se jednom) */
    double usedSecWith (bool card, int slot, const SampleData* smp) const;
    /** STOP: zaustavlja sekvencer i sve zvukove (razmaknica) */
    void stopEverything();

    double remainSec() const;
    static bool isCardBank (int bank) { return bank >= 2; }
    int slotOf (int pad) const { return bank * padsPerBank + pad; }
    static juce::String slotName (int slot) { return juce::String::charToString ((juce::juce_wchar) ('A' + slot / padsPerBank)) + juce::String (slot % padsPerBank + 1); }

    // ---- semplovi i pohrana ----
    bool importAudio (int slot, const juce::AudioBuffer<float>& buf, double sr, const juce::String& name);
    void storeSample (int slot, SampleData::Ptr s);
    void removeSample (int slot);
    void loadFileToPad (int pad, const juce::File& f);
    void exportPad (int slot);
    void showPadMenu (int pad);
    void copyPad (int slot);
    // Copy / Paste PATTERN (PATTERN način): koraci svih 32 pada, jačine i duljina
    struct PatternClip { bool valid = false; int from = 0, len = 16; std::array<juce::String, numSlots> bits, vel; };
    PatternClip patClip;
    void showPatternMenu (int pat);
    void copyPattern (int pat);
    void pastePattern (int pat);
    void browseForPad (int pad);
    void previewFile (const juce::File& f);
    void stopPreview();
    void pastePad (int slot);
    void loadAll();
    void saveSoon() { saveCountdown = 10; setDirty (true); }       // promjena projekta
    void saveSettingsSoon() { saveCountdown = 10; }                 // samo postavke programa

    // ---- projekt ----
    juce::File projectFile;
    bool projectDirty = false;
    juce::RecentlyOpenedFilesList recent;
    juce::String revertOnStart;
    std::unique_ptr<juce::XmlElement> projectXml() const;
    void applyProjectXml (const juce::XmlElement& xml, const std::function<juce::File (const juce::String&)>& wavFor);
    void setDirty (bool d);
    juce::String projectName() const;
    juce::Rectangle<int> fileMenuArea() const;
    void showFileMenu();
    void paintFileMenu (juce::Graphics& g);
    void askSaveThen (std::function<void()> next, std::function<void()> onDiscard = nullptr);
    void clearProject();
    void newProject();
    void browseOpenProject();
    bool openProject (const juce::File& f);
    void saveProject (bool saveAs, std::function<void()> after);
    bool writeProject (const juce::File& f);
    juce::File projectsDir() const;
    juce::File settingsFile() const;
    void ejectCard();
    void openCardDialog();
    void saveCardToFile();
    void loadCardFromFile();
    void insertNewCard (int mb);

    // ---- perspektiva ----
    struct Projection { float K = 1, offX = 0, offY = 0; };
    Projection proj() const;
    juce::Point<float> toFace (juce::Point<float> screen) const;
    juce::Point<float> toScreen (juce::Point<float> face) const;
    void renderTable();
    static void weathering (juce::Graphics& g, juce::Rectangle<float> door, float K);

    juce::AudioDeviceManager deviceManager;
    Engine engine;
    Face face;
    FaceState fs, lastFs;
    juce::Image faceImage, tableImage;   // tableImage = pozadina: zid, ormarić, sjene
    juce::Image samplerGrime, tvGlassGrime;   // prljavština preko samplera i stakla ekrana
    juce::Image cableLayer;                   // kablovi i njihove sjene iz Blendera (iznad svega)
    static juce::Image makeGrime (juce::Rectangle<float> r, float corner, float K, int seed, bool glass);

    // ---- televizor i sekvencer ----
    Tv tv;
    bool tvPower = true;
    int tvChannel = 0;           // 0 = WAVE, 1 = SEQ
    int seqPage = 0;
    // patterni P1–P8 i pjesma (SONG)
    int editPat = 0;                 // pattern koji se uređuje na televizoru
    bool patternMode = false;        // PATTERN: padovi 1–8 biraju P1–P8
    bool songMode = false;           // SONG: televizor prikazuje pjesmu, PLAY svira pjesmu
    int editLen() const { return engine.seqLength (editPat); }
    void selectPattern (int pat);
    void showSongSlotMenu (int i);
    int songDragFrom = -1, songDragOver = -1;   // Ctrl + povlačenje u pjesmi (kopija patterna)
    std::array<SeqSlot, numSlots> makeSeqSlots() const;
    // izvoz pjesme
    void showExport();
    ExportSettings lastExport;
    bool seqRec = false, seqFollow = true;
    double seqBpm = 120;
    juce::String tvOsd; float tvOsdLevel = -1; double tvOsdUntil = 0;
    void layoutTv();
    TvState tvState();
    bool handleTv (const juce::MouseEvent& e);
    void tvOsdShow (const juce::String& t, float level = -1);
    void syncSeqSlots();
    void seqTogglePlay();
    float faceImageScale = 0;
    bool faceDirty = true;

    // stanje uređaja
    bool power = false;
    int bank = 0, lastInt = 0, lastCard = 2, cur = 0;
    Quality recQuality = Quality::HiFi;
    bool recStereo = true;
    Mode mode = Mode::Normal;
    int recTarget = -1, delTarget = -1, truncTarget = -1;
    // MARK po uputama za SP-202
    int markSlot = -1, markStartTmp = 0;
    double markPadTime = 0;
    bool markHeld = false, delHeld = false;   // tipka MARK / DEL se drži
    bool markKeyLatch = false, delKeyLatch = false;
    bool bpmTouched = false;                  // BPM postavljen (strelice / TAP) → automatske točke petlje
    double recLimit = 0;
    bool hold = false, source = false, monitor = false, remainHeld = false;
    float volume = 0.7f;      // ukupna glasnoća (VOL – + na televizoru)
    float recLevel = 0.5f;    // CONTROL u REC načinu = REC LEVEL
    static float padGain (float v) { return (v / 0.8f) * (v / 0.8f); }   // 0.8 = 1×, najviše ≈ 1.56×
    void setPadVolume (float v);
    bool cardInserted = false;
    int cardMB = 64;
    juce::String flashText;
    double flashUntil = 0, ctlShowUntil = 0, indOverrideUntil = 0, peakUntil = 0;
    juce::Array<double> taps;
    double beatPhase = 0, lastTick = 0;
    int saveCountdown = 0;

    std::array<SampleData::Ptr, numSlots> samples;
    std::array<PadCfg, numSlots> cfg;
    std::array<bool, numSlots> latched {}, held {};
    juce::ReferenceCountedArray<SampleData> graveyard;

    // miš
    Ctl dragCtl = CtlNone;
    float dragStartValue = 0;
    int dragStartY = 0;
    int arrowDir = 0; double arrowNext = 0, arrowDelay = 0;
    std::array<bool, 8> keyPadDown {};

    std::unique_ptr<juce::FileChooser> chooser;

    // preslušavanje u prozoru za odabir datoteke
    std::unique_ptr<juce::FilePreviewComponent> previewComp;
    SampleData::Ptr previewSample;
    int previewGen = 0;
    juce::File lastBrowseDir;

    // COPY PAD / PASTE PAD: sempl i sve postavke pada (modovi, start/end točke, BPM)
    SampleData::Ptr clipSample;
    PadCfg clipCfg;
    juce::String clipFrom;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
} // namespace rk
