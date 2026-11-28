#pragma once
// RK-717 — audio jezgra: reprodukcija padova, efekti, ulaz, snimanje.

#include <juce_audio_utils/juce_audio_utils.h>
#include <atomic>
#include <array>
#include <vector>
#include "LoopbackCapture.h"

namespace rk
{
enum class Quality { HiFi = 0, Standard, LoFi1, LoFi2 };
enum class Fx { None = 0, Pitch, Time, Delay, Filter1, Filter2, RingMod };

constexpr int numBanks = 4, padsPerBank = 8, numSlots = numBanks * padsPerBank;
/** dodatni glas za preslušavanje datoteka u prozoru za odabir (nije pad) */
constexpr int previewSlot = numSlots, numVoices = numSlots + 1;

int qualityFactor (Quality q);
/** koliko puta dulje stane u memoriju nego HI-FI (kao SP-202: 32 s / 1:05 / 2:10 / 4:20) */
double qualityTimeFactor (Quality q);
/** polifonija kao na SP-202: najviše 4 zvuka istovremeno */
constexpr int maxPolyphony = 4;
int qualityBits (Quality q);
juce::String qualityName (Quality q);

/** Jedan sempl (mono ili stereo) u vlastitoj frekvenciji uzorkovanja. */
struct SampleData : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;
    juce::AudioBuffer<float> buffer;   // 1 ili 2 kanala
    double sampleRate = 44100.0;
    Quality quality = Quality::HiFi;
    juce::String name;

    int length() const { return buffer.getNumSamples(); }
    bool isStereo() const { return buffer.getNumChannels() > 1; }
    /** "cijena" u sekundama HI-FI MONO (za izračun slobodne memorije) */
    double cost() const;
};

/** Degradacija prema kvaliteti (niža frekvencija + manja bitna dubina) i mono/stereo. */
SampleData::Ptr makeSample (const juce::AudioBuffer<float>& src, double sr, Quality q, bool stereo, const juce::String& name);

/** Procjena BPM-a iz duljine (pretpostavlja 1, 2, 4… taktova u rasponu 80–160). 0 = nepoznato. */
double guessBpm (int length, double sr);

struct PlayOptions { int start = 0, end = -1; bool loop = false, reverse = false; };

constexpr int maxSeqSteps = 128;

/** Što sekvencer svira na pojedinom padu (sinkronizira se iz sučelja). */
struct SeqSlot
{
    SampleData::Ptr smp;
    PlayOptions opts;
    bool gated = false; // GATE pad: svira samo jedan korak (LOOP pad se vrti dalje)
};

/** Jedna jedinica efekata (PITCH, DELAY, FILTER 1/2, RING MOD) s vlastitim stanjem.
    Svaki pad ima svoju, pa efekt jednog pada ne utječe na ostale. TIME se radi u samom glasu. */
struct FxUnit
{
    void prepare (double sr);
    void reset();
    /** obrađuje L/R na mjestu; type = (int) Fx, ctl = CONTROL 0..1 */
    void process (float* L, float* R, int n, int type, double ctl, double sr);
    int tail = 0;   // koliko još uzoraka svira jeka nakon kraja sempla

private:
    void svfCoef (double fc, double k, double sr);
    std::vector<float> dlL, dlR; int dlW = 0; double dlTime = 0;
    std::vector<float> psL, psR; int psW = 0; double psD = 0; int psWin = 2400;
    double f1[2] {}, f2[2] {}, fa1 = 0, fa2 = 0, fa3 = 0;
    double rmPhase = 0, ctlS = 0.5;
    int active = 0;
};

class Engine : public juce::AudioIODeviceCallback
{
public:
    Engine();
    ~Engine() override;

    // ---- naredbe iz sučelja (message thread) ----
    void play (int slot, SampleData::Ptr s, PlayOptions o);
    void stop (int slot);
    void stopAll();
    void setLoop (int slot, bool loop);
    void removeSample (const SampleData* s);

    /** efekt pada (svaki pad ima svoj efekt i svoju vrijednost CONTROL) */
    void setSlotFx (int slot, Fx f, float control) { slotFxType[(size_t) slot].store ((int) f); slotFxCtl[(size_t) slot].store (control); }
    /** Mute Group pada: 0 = bez grupe, 1–8 = grupa (pad utiša druge padove iz iste grupe) */
    void setSlotMuteGroup (int slot, int group) { slotGroup[(size_t) slot].store (juce::jlimit (0, 8, group)); }
    /** glasnoća pada (1 = bez promjene); ukupnu glasnoću daje setVolume */
    void setSlotGain (int slot, float g) { slotGain[(size_t) slot].store (g); }
    /** efekt na ulazu kad je uključen SOURCE */
    void setSourceFx (Fx f, float control) { srcFxType.store ((int) f); srcFxCtl.store (control); }
    void setVolume (float v)    { volume.store (v); }
    void setInGain (float v)    { inGain.store (v); }
    void setSource (bool on)    { source.store (on); }
    void setMonitor (bool on)   { monitor.store (on); }

    /** Ulaz s računala (WASAPI loopback) umjesto MIC / LINE IN. */
    bool setComputerInput (bool on);
    bool isComputerInput() const { return pcInput.load(); }
    juce::String getComputerInputError() const { return loopback.getLastError(); }

    // ---- step sekvencer: 8 patterna (P1–P8) i pjesma od 32 mjesta ----
    // (vrijeme se broji u audio niti, točno na uzorak)
    void setSeqSlots (const std::array<SeqSlot, numSlots>& slots);
    void seqSetStep (int pat, int slot, int step, bool on);
    bool seqGetStep (int pat, int slot, int step) const;
    bool seqPatternHasSteps (int pat) const;
    void seqClearPattern (int pat);
    void seqClearSlot (int pat, int slot);
    void seqClearAll();
    void seqSetLength (int pat, int steps) { patLen[(size_t) pat].store (juce::jlimit (1, maxSeqSteps, steps)); }
    int seqLength (int pat) const { return patLen[(size_t) pat].load(); }
    void seqSetBpm (double b) { seqBpm.store (b); }
    /** pattern koji svira kad pjesma nije uključena; dok svira, mijenja se na kraju trenutnog patterna */
    void seqSelectPattern (int pat);
    int seqPlayingPattern() const { return playPat.load(); }
    int seqQueuedPattern() const { return queuedPat.load(); }
    /** pjesma: 32 mjesta s patternom 0–7 ili -1 (prazno) */
    void songSetSlot (int i, int pat) { song[(size_t) i].store (pat); }
    int songGetSlot (int i) const { return song[(size_t) i].load(); }
    void setSongMode (bool on) { songMode.store (on); }
    bool isSongMode() const { return songMode.load(); }
    /** mjesto u pjesmi koje svira (-1 = ne svira pjesma) */
    int songPosition() const { return seqRunning.load() && songMode.load() ? songPos.load() : -1; }
    void seqPlay (bool on);
    bool seqIsPlaying() const { return seqRunning.load(); }
    /** korak koji upravo svira (-1 = stoji) */
    int seqCurrentStep() const { return seqRunning.load() ? seqCur.load() : -1; }
    /** Snimanje udarca u pattern koji svira: upisuje se u najbliži korak. */
    void seqRecordHit (int slot);
    /** jačina koraka (velocity): 0 = puna (127), 1 = 96, 2 = 64, 3 = 32 */
    void seqSetVelocity (int pat, int slot, int step, int level);
    int seqGetVelocity (int pat, int slot, int step) const;
    static float velocityGain (int level) { const float g[4] { 1.0f, 96.0f / 127.0f, 64.0f / 127.0f, 32.0f / 127.0f }; return g[juce::jlimit (0, 3, level)]; }
    juce::String seqVelToHex (int pat, int slot) const;
    void seqVelFromHex (int pat, int slot, const juce::String& hex);
    juce::String seqSlotToHex (int pat, int slot) const;
    void seqSlotFromHex (int pat, int slot, const juce::String& hex);

    void startRecording();
    /** Zaustavlja snimanje i vraća snimljeno (stereo) i frekvenciju uzorkovanja. */
    juce::AudioBuffer<float> stopRecording (double& srOut);
    bool isRecording() const { return recording.load(); }
    /** Prebacuje snimljeno iz FIFO-a u međuspremnik (zove se iz timera). */
    void drainRecording();
    double recordedSeconds() const;

    // ---- stanje za sučelje ----
    bool isPlaying (int slot) const { return playing[(size_t) slot].load(); }
    double position (int slot) const { return positions[(size_t) slot].load(); }
    float takePeak() { return peak.exchange (0.0f); }
    double getSampleRate() const { return sampleRate.load(); }

    // ---- AudioIODeviceCallback ----
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    /** Za testove: obrada bloka bez uređaja. */
    void processBlock (const float* inL, const float* inR, float* outL, float* outR, int n);
    void prepare (double sr, int maxBlock);

private:
    struct Voice
    {
        bool active = false, release = false, loop = false, reverse = false;
        SampleData::Ptr smp;
        int start = 0, end = 0;
        double tl = 0, step = 1, aStart = 0, bStart = 0;
        int grainPhase = 0;
        float env = 0;
        float vel = 1.0f;   // jačina udarca (velocity) iz sekvencera
        juce::uint64 order = 0; // redoslijed pokretanja (za polifoniju)
        int stopAfter = -1; // sekvencer: GATE pad svira jedan korak
        double timeRatio = 1.0; // TIME efekt pada (izglađen)
    };
    void startVoiceLocked (int slot, const SampleData::Ptr& s, PlayOptions o);
    juce::uint64 voiceCounter = 0;
    void seqTick();

    void renderVoices (float* L, float* R, int n);
    /** jedan glas u vL/vR; vraća false kad je sempl završio */
    bool renderVoice (Voice& v, float* L, float* R, int n, bool stretch, double target);
    bool readVoice (const Voice& v, double pos, float& l, float& r) const;
    void writeRec (const float* L, const float* R, int n, juce::AbstractFifo& fifo, std::vector<float>& ringL, std::vector<float>& ringR);

    juce::SpinLock voiceLock;
    std::array<Voice, numVoices> voices;
    std::array<std::atomic<bool>, numVoices> playing;
    std::array<std::atomic<double>, numVoices> positions;

    std::atomic<double> sampleRate { 44100.0 };
    std::atomic<float> volume { 0.5f }, inGain { 1.0f };
    std::atomic<bool> source { false }, monitor { false }, pcInput { false }, recording { false };
    std::atomic<float> peak { 0.0f };
    double inGainS = 1.0, volS = 0.5;
    float limGain = 1.0f;

    // efekti: po jedan za svaki pad + jedan za ulaz (SOURCE)
    std::array<FxUnit, numVoices> slotFx;
    std::array<std::atomic<int>, numVoices> slotFxType;
    std::array<std::atomic<float>, numVoices> slotFxCtl;
    std::array<std::atomic<float>, numVoices> slotGain;
    std::array<std::atomic<int>, numVoices> slotGroup;
    std::array<double, numVoices> slotGainS {};
    FxUnit srcFx;
    std::atomic<int> srcFxType { 0 };
    std::atomic<float> srcFxCtl { 0.5f };

    std::vector<float> tmpL, tmpR, inL, inR, zero, vL, vR, sL, sR;

    // snimanje: uređaj i računalo pišu u vlastite FIFO-e
    static constexpr int ringSize = 1 << 19;
    juce::AbstractFifo devFifo { ringSize }, pcFifo { ringSize };
    std::vector<float> devRingL, devRingR, pcRingL, pcRingR;
    std::vector<float> recL, recR;
    std::atomic<bool> recFromPc { false };
    double recRate = 44100.0;

    // sekvencer
    static constexpr int numPatterns = 8, songLen = 32;
    std::array<SeqSlot, numSlots> seqSlots;
    std::array<std::array<std::array<std::atomic<juce::uint64>, 2>, numSlots>, numPatterns> seqBits;
    // velocity: dvije bitne ravnine (niži i viši bit razine 0–3) po koraku
    std::array<std::array<std::array<std::atomic<juce::uint64>, 4>, numSlots>, numPatterns> seqVel;
    std::array<std::atomic<int>, numPatterns> patLen;
    std::array<std::atomic<int>, songLen> song;
    std::array<std::atomic<int>, numSlots> seqSkip; // korak koji se preskače jednom (snimljeni udarac)
    std::atomic<int> seqCur { 0 }, playPat { 0 }, queuedPat { -1 }, songPos { 0 };
    std::atomic<float> seqFrac { 0.0f };
    std::atomic<double> seqBpm { 120.0 };
    std::atomic<bool> seqRunning { false }, seqRestart { false }, songMode { false };
    double seqCountdown = 0;
    int seqNext = 0;
    bool seqFirst = true;
    int nextSongSlot (int from) const;

    LoopbackCapture loopback;
};
} // namespace rk
