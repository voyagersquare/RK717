#include "MainComponent.h"
#include "Storage.h"
#include "Dialogs.h"
#include "Mp3Writer.h"
#include "BinaryData.h"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace rk
{
static constexpr double internalSec = 32.0;           // interna memorija (banke A+B): ~32 s HI-FI MONO
static constexpr double secPerMB = 1048576.0 / 88200.0; // kartica: 16-bit / 44.1 kHz mono ≈ 11.9 s po MB
static constexpr double bpmMin = 40, bpmMax = 250;

static double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

MainComponent::MainComponent()
{
    setWantsKeyboardFocus (true);
    setOpaque (true);
    setSize (640, 880);

    loadAll();
    deviceManager.addMidiInputDeviceCallback ({}, this);
    powerOn();
    if (revertOnStart.isNotEmpty())
    {
        // prošli put je odabrano "Don't Save": vrati spremljeni projekt (ili počni prazan)
        const auto r = revertOnStart;
        revertOnStart = {};
        if (r == "new" || ! juce::File (r).existsAsFile()) newProject(); else openProject (juce::File (r));
    }
    juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<MainComponent> (this)] { if (sp != nullptr) sp->updateTitle(); });
    lastTick = nowMs();
    startTimerHz (30);
}

MainComponent::~MainComponent()
{
    saveAll();
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    deviceManager.removeAudioCallback (&engine);
    engine.setComputerInput (false);
    deviceManager.closeAudioDevice();
}

// =========================================================================================
// napajanje
void MainComponent::powerOn()
{
    if (power) return;
    if (deviceManager.getCurrentAudioDevice() == nullptr)
    {
        std::unique_ptr<juce::XmlElement> state;
        auto xml = juce::XmlDocument::parse (settingsFile());
        if (xml != nullptr)
            if (auto* a = xml->getChildByName ("DEVICESETUP")) state = std::make_unique<juce::XmlElement> (*a);
        deviceManager.initialise (2, 2, state.get(), true);
        deviceManager.removeAudioCallback (&engine);
        deviceManager.addAudioCallback (&engine);
    }
    else deviceManager.restartLastAudioDevice();
    power = true;
    engine.setVolume (volume * volume * 1.4f);
    syncFx();
    engine.setMonitor (monitor);
    engine.setSource (source);
    applyInGain();
    flash (" On", 600);
}

void MainComponent::powerOff()
{
    if (mode == Mode::Recording) stopRecording (true);
    mode = Mode::Normal;
    engine.seqPlay (false);
    engine.stopAll();
    power = false;
    hold = false; source = false;
    engine.setSource (false);
    if (engine.isComputerInput()) engine.setComputerInput (false);
    juce::Timer::callAfterDelay (150, [this] { if (! power) deviceManager.closeAudioDevice(); });
}

// =========================================================================================
// memorija
double MainComponent::capacitySec (bool card) const
{
    return card ? (cardInserted ? cardMB * secPerMB : 0.0) : internalSec;
}

double MainComponent::usedSec (bool card) const { return usedSecWith (card, -1, nullptr); }

double MainComponent::usedSecWith (bool card, int slot, const SampleData* smp) const
{
    double u = 0;
    for (int s = 0; s < numSlots; ++s)
    {
        if (isCardBank (s / padsPerBank) != card) continue;
        const SampleData* p = s == slot ? smp : samples[(size_t) s].get();
        if (p != nullptr) u += p->cost();
    }
    return u;
}

double MainComponent::remainSec() const
{
    const bool card = isCardBank (bank);
    const double free = juce::jmax (0.0, capacitySec (card) - usedSec (card));
    return free * qualityTimeFactor (recQuality) / (recStereo ? 2.0 : 1.0);
}

// =========================================================================================
// BPM i zaslon
// jedan tempo projekta: zaslon samplera (strelice, TAP) i sekvencer na televizoru dijele isti BPM
double MainComponent::curBpm() { return seqBpm; }

void MainComponent::setCurBpm (double b)
{
    seqBpm = juce::jlimit (bpmMin, bpmMax, std::round (b * 10) / 10);
    bpmTouched = true;
    engine.seqSetBpm (seqBpm);
    saveSoon();
}

juce::String MainComponent::fmtBpm (double b)
{
    if (b <= 0) return "---";
    if (b >= 100) return juce::String (juce::roundToInt (b));
    return juce::String (std::round (b * 10) / 10, 1);
}

void MainComponent::flash (const juce::String& t, int ms) { flashText = t; flashUntil = nowMs() + ms; }

static double timeRatioFor (float c) { return std::pow (2.0, (c - 0.5) * 2.0); }

juce::String MainComponent::ctlText()
{
    const float c = knobValue();
    if (mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording) return juce::String (juce::roundToInt (c * 99));
    switch (curFx())
    {
        case Fx::Pitch: { const int s = juce::roundToInt ((c - 0.5f) * 24.0f); return s > 0 ? " " + juce::String (s) : juce::String (s); }
        case Fx::Time:  return fmtBpm (curBpm() * timeRatioFor (c));
        default:        return juce::String (juce::roundToInt (c * 99));
    }
}

juce::String MainComponent::displayText()
{
    const double now = nowMs();
    if (flashText.isNotEmpty() && now < flashUntil) return flashText;
    auto secs = [] (double t) { return t < 10 ? juce::String (t, 1) : juce::String ((int) juce::jmin (999.0, std::floor (t))); };
    if (mode == Mode::Recording) return secs (engine.recordedSeconds());
    if (remainHeld || mode == Mode::RecStandby || mode == Mode::RecArmed) return secs (remainSec());
    if (now < ctlShowUntil) return ctlText();
    if (mode == Mode::Del || mode == Mode::DelSel) return "dEL";
    if (mode == Mode::MarkStart) return "St";
    if (mode == Mode::MarkEnd) return "End";
    if (mode == Mode::TruncSel || mode == Mode::TruncConfirm) return "trn";
    if (patternMode) return "P" + juce::String (editPat + 1);
    if (curFx() == Fx::Time) return fmtBpm (curBpm() * timeRatioFor (knobValue()));
    return fmtBpm (curBpm());
}

void MainComponent::updateFace()
{
    const double now = nowMs();
    const bool blinkOn = std::fmod (now, 500.0) < 250.0;
    FaceState s;
    s.power = power;
    s.display = power ? displayText() : "   ";
    s.bank = (char) ('A' + bank);
    s.volume = cfg[(size_t) slotOf (cur)].vol; s.control = knobValue();   // VOLUME = glasnoća trenutnog pada
    s.muteGroup = cfg[(size_t) slotOf (cur)].muteGroup;
    s.cardIn = cardInserted;
    s.inputActive = engine.isComputerInput() || mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording || source || monitor;
    s.peak = now < peakUntil;
    s.tapBeat = power && beatPhase < 0.15;

    const int slot = slotOf (cur);
    const auto& smp = samples[(size_t) slot];
    const auto& c = cfg[(size_t) slot];
    const bool recView = mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording || now < indOverrideUntil || smp == nullptr;
    s.quality = (int) (recView ? recQuality : smp->quality);
    s.stereo = recView ? recStereo : smp->isStereo();
    s.gate = c.gate; s.loop = c.loop; s.reverse = c.reverse;

    auto& L = s.lit;
    // tipke efekata pokazuju efekt TRENUTNOG pada
    const Fx pf = curFx();
    L[FxPitch] = pf == Fx::Pitch; L[FxTime] = pf == Fx::Time; L[FxDelay] = pf == Fx::Delay;
    L[FxFilter1] = pf == Fx::Filter1; L[FxFilter2] = pf == Fx::Filter2; L[FxRingMod] = pf == Fx::RingMod;
    L[BtnHold] = hold; L[BtnSource] = source; L[SetPc] = engine.isComputerInput();
    L[BtnRec] = mode == Mode::Recording || ((mode == Mode::RecStandby || mode == Mode::RecArmed) && blinkOn);
    L[BtnDel] = mode == Mode::DelSel || (mode == Mode::Del && blinkOn);
    const bool fast = std::fmod (now, 250.0) < 125.0;
    const bool trunc = mode == Mode::TruncSel || mode == Mode::TruncConfirm;
    L[BtnMark] = mode == Mode::MarkWait ? blinkOn
               : (mode == Mode::MarkStart || mode == Mode::MarkEnd) ? fast
               : trunc ? blinkOn
               : (smp != nullptr && c.markOn);
    if (trunc) L[BtnDel] = blinkOn;
    L[BtnRemain] = remainHeld;
    for (int p = 0; p < 8; ++p)
    {
        const int sl = slotOf (p);
        const bool has = samples[(size_t) sl] != nullptr;
        s.padHas[(size_t) p] = has;
        bool lit = engine.isPlaying (sl);
        if (mode == Mode::RecStandby && ! has) lit = blinkOn;
        if ((mode == Mode::RecArmed || mode == Mode::Recording) && recTarget == sl) lit = true;
        if (mode == Mode::Del && has) lit = blinkOn;
        if (mode == Mode::DelSel && delTarget == sl) lit = std::fmod (now, 250.0) < 125.0;
        if (mode == Mode::TruncSel && has) lit = blinkOn;
        if (mode == Mode::TruncConfirm && truncTarget == sl) lit = std::fmod (now, 250.0) < 125.0;
        if ((mode == Mode::MarkStart || mode == Mode::MarkEnd) && markSlot == sl) lit = true;
        if (patternMode && mode == Mode::Normal)
        {
            // PATTERN: svijetli odabrani pattern, trepće onaj koji čeka; točkica = pattern ima korake
            s.padHas[(size_t) p] = engine.seqPatternHasSteps (p);
            lit = p == editPat || (engine.seqQueuedPattern() == p && blinkOn);
        }
        L[(size_t) (Pad1 + p)] = lit;
    }
    L[BtnSong] = songMode;
    L[BtnPattern] = patternMode;
    s.pressed = fs.pressed;

    // ponovno crtanje samo kad se nešto promijenilo
    const bool changed = s.power != fs.power || s.display != fs.display || s.lit != fs.lit || s.padHas != fs.padHas
                      || s.bank != fs.bank || s.quality != fs.quality || s.stereo != fs.stereo || s.gate != fs.gate
                      || s.loop != fs.loop || s.reverse != fs.reverse || s.volume != fs.volume || s.control != fs.control
                      || s.peak != fs.peak || s.muteGroup != fs.muteGroup || s.cardIn != fs.cardIn || s.inputActive != fs.inputActive || s.tapBeat != fs.tapBeat;
    fs = s;
    if (changed) { faceDirty = true; repaint(); }
}

// =========================================================================================
// timer: snimanje, BPM treptanje, BPM strelice, spremanje
void MainComponent::timerCallback()
{
    const double now = nowMs();
    const double dt = (now - lastTick) / 1000.0;
    lastTick = now;

    if (power)
    {
        double bpm = curBpm();
        if (curFx() == Fx::Time) bpm *= timeRatioFor (knobValue());
        beatPhase = std::fmod (beatPhase + dt * bpm / 60.0, 1.0);

        if (engine.isRecording())
        {
            engine.drainRecording();
            if (mode == Mode::Recording && engine.recordedSeconds() >= recLimit) stopRecording (false);
        }
        const float pk = engine.takePeak();
        const bool watch = source || monitor || engine.isComputerInput() || mode == Mode::RecStandby || mode == Mode::RecArmed || mode == Mode::Recording;
        if (watch && pk >= 0.98f) peakUntil = now + 200;

        // gate padovi zaustavljeni u jezgri (kraj sempla)
        for (int s = 0; s < numSlots; ++s)
            if (! engine.isPlaying (s)) latched[(size_t) s] = false;

        if (arrowDir != 0 && now >= arrowNext)
        {
            setCurBpm (curBpm() + arrowDir);
            arrowDelay = juce::jmax (40.0, arrowDelay * 0.8);
            arrowNext = now + arrowDelay;
        }
    }

    // stari semplovi se brišu tek kad ih jezgra više ne koristi
    for (int i = graveyard.size(); --i >= 0;)
        if (graveyard.getObjectPointerUnchecked (i)->getReferenceCount() == 1) graveyard.remove (i);

    if (saveCountdown > 0 && --saveCountdown == 0) saveAll();
    updateFace();

    // sekvencer: što svira na kojem padu, efekti padova, praćenje stranice, osvježavanje ekrana televizora
    syncSeqSlots();
    syncFx();
    const int st = engine.seqCurrentStep();
    if (st >= 0 && seqFollow && engine.seqPlayingPattern() == editPat) seqPage = juce::jlimit (0, editLen() / 16 - 1, st / 16);
    if (tvPower) repaint (tv.getScreenArea());
}

// =========================================================================================
// reprodukcija
bool MainComponent::startPad (int pad)
{
    const int s = slotOf (pad);
    auto smp = samples[(size_t) s];
    if (smp == nullptr) return false;
    const auto& c = cfg[(size_t) s];
    PlayOptions o;
    if (c.markOn && c.markStart >= 0 && c.markEnd > c.markStart) { o.start = c.markStart; o.end = c.markEnd; }
    o.loop = c.loop; o.reverse = c.reverse;
    engine.play (s, smp, o);
    latched[(size_t) s] = hold;
    held[(size_t) s] = true;
    return true;
}

void MainComponent::stopSlot (int slot) { engine.stop (slot); latched[(size_t) slot] = false; }

void MainComponent::padDown (int pad)
{
    if (! power) return;
    const int s = slotOf (pad);
    switch (mode)
    {
        case Mode::RecStandby:
        case Mode::RecArmed:
            if (samples[(size_t) s] != nullptr) { flash ("dEL"); return; }
            recTarget = s; cur = pad; mode = Mode::RecArmed;
            return;
        case Mode::Recording: return;
        case Mode::MarkWait:
        {
            auto smp = samples[(size_t) s];
            if (smp == nullptr) return;
            cur = pad; markSlot = s;
            PlayOptions o;
            if (markHeld)
            {
                // drži MARK + pad: od postojećeg START-a, postavlja se samo END
                const auto& c = cfg[(size_t) s];
                markStartTmp = c.markStart >= 0 ? c.markStart : 0;
                o.start = markStartTmp;
                mode = Mode::MarkEnd;
            }
            else { mode = Mode::MarkStart; markPadTime = nowMs(); }
            engine.play (s, smp, o);           // cijeli sempl (bez starih granica)
            held[(size_t) s] = true;
            return;
        }
        case Mode::MarkStart:
            if (s == markSlot && samples[(size_t) s] != nullptr) { engine.play (s, samples[(size_t) s], {}); markPadTime = nowMs(); held[(size_t) s] = true; }
            return;
        case Mode::MarkEnd: return;
        case Mode::TruncSel:
        case Mode::TruncConfirm:
            if (samples[(size_t) s] == nullptr) return;
            truncTarget = s; cur = pad; mode = Mode::TruncConfirm;
            return;
        case Mode::Del:
        case Mode::DelSel:
            if (samples[(size_t) s] == nullptr) return;
            delTarget = s; cur = pad; mode = Mode::DelSel;
            return;
        default: break;
    }
    // PATTERN: padovi 1–8 (u svakoj banci) biraju pattern P1–P8, bez zvuka
    if (patternMode) { selectPattern (pad); return; }
    cur = pad;
    saveSoon();
    if (remainHeld) return; // CURRENT PAD: odabir pada bez zvuka
    if (samples[(size_t) s] == nullptr) return;
    if (seqRec && engine.seqIsPlaying()) engine.seqRecordHit (s);   // snimanje sekvence
    const auto& c = cfg[(size_t) s];
    if (engine.isPlaying (s))
    {
        if (! c.gate && c.loop) { stopSlot (s); return; }               // TRIGGER + LOOP: drugi pritisak zaustavlja
        if (c.gate && latched[(size_t) s]) { stopSlot (s); return; }     // zadržani GATE pad
    }
    startPad (pad);
}

void MainComponent::padUp (int pad)
{
    const int s = slotOf (pad);
    held[(size_t) s] = false;
    if (! engine.isPlaying (s)) return;
    if (cfg[(size_t) s].gate && ! latched[(size_t) s] && ! hold) stopSlot (s);
}

// =========================================================================================
// sempliranje
void MainComponent::applyInGain()
{
    // REC LEVEL: 0.25× … 4× (sredina = 1×)
    engine.setInGain ((float) std::pow (4.0, recLevel * 2.0 - 1.0));
}

void MainComponent::recButton()
{
    switch (mode)
    {
        case Mode::Normal:
            mode = Mode::Normal;
            if (remainSec() < 0.1) { flash ("FUL", 1200); return; }
            if (! engine.isComputerInput() && deviceManager.getCurrentAudioDevice() != nullptr
                && deviceManager.getCurrentAudioDevice()->getActiveInputChannels().countNumberOfSetBits() == 0)
            {
                flash ("no", 1500);
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "RK-717",
                    juce::String (juce::CharPointer_UTF8 ("Nema aktivnog ulaza. U AUDIO POSTAVKAMA uključi ulazne kanale (MIC / LINE IN) ili uključi SNIMANJE S RAČUNALA.")));
                return;
            }
            mode = Mode::RecStandby;
            recTarget = -1;
            engine.setMonitor (! engine.isComputerInput()); // kod snimanja s računala nema monitoringa (povratna veza)
            applyInGain();
            break;
        case Mode::RecStandby: exitRec(); break;
        case Mode::RecArmed:
            recLimit = remainSec();
            mode = Mode::Recording;
            engine.startRecording();
            break;
        case Mode::Recording: stopRecording (false); break;
        default: break;
    }
}

void MainComponent::exitRec()
{
    mode = Mode::Normal;
    recTarget = -1;
    engine.setMonitor (monitor);
}

void MainComponent::stopRecording (bool discard)
{
    double sr = 44100;
    auto buf = engine.stopRecording (sr);
    const int target = recTarget;
    exitRec();
    if (discard || target < 0 || buf.getNumSamples() < (int) (sr * 0.05)) { flash ("---"); return; }
    const int max = (int) (recLimit * sr);
    if (buf.getNumSamples() > max) buf.setSize (2, max, true);
    if (importAudio (target, buf, sr, "Sample " + slotName (target)) && bpmTouched) autoLoopPoints (target);
    cur = target % padsPerBank;
}

bool MainComponent::importAudio (int slot, const juce::AudioBuffer<float>& buf, double sr, const juce::String& name)
{
    const bool card = isCardBank (slot / padsPerBank);
    const bool stereo = recStereo && buf.getNumChannels() > 1;
    const double free = juce::jmax (0.0, capacitySec (card) - usedSecWith (card, slot, nullptr));
    const int maxLen = (int) (free * qualityTimeFactor (recQuality) / (stereo ? 2.0 : 1.0) * sr);
    if (maxLen < (int) (sr * 0.05)) { flash ("FUL", 1200); return false; }
    juce::AudioBuffer<float> b (buf.getNumChannels(), juce::jmin (maxLen, buf.getNumSamples()));
    for (int c = 0; c < b.getNumChannels(); ++c) b.copyFrom (c, 0, buf, c, 0, b.getNumSamples());
    if (buf.getNumSamples() > maxLen) flash ("FUL", 900);
    auto s = makeSample (b, sr, recQuality, stereo, name);
    auto& c = cfg[(size_t) slot];
    c.markStart = c.markEnd = -1; c.markOn = false;
    c.bpm = guessBpm (s->length(), sr);
    storeSample (slot, s);
    return true;
}

void MainComponent::storeSample (int slot, SampleData::Ptr s)
{
    if (samples[(size_t) slot] != nullptr)
    {
        engine.removeSample (samples[(size_t) slot].get());
        graveyard.add (samples[(size_t) slot]);
    }
    samples[(size_t) slot] = s;
    if (! writeWav (samplesDir().getChildFile (slotName (slot) + ".wav"), s->buffer, s->sampleRate, 16)) flash ("Err", 1200);
    saveSoon();
}

void MainComponent::removeSample (int slot)
{
    if (samples[(size_t) slot] == nullptr) return;
    engine.removeSample (samples[(size_t) slot].get());
    graveyard.add (samples[(size_t) slot]);
    samples[(size_t) slot] = nullptr;
    auto& c = cfg[(size_t) slot];
    c.markStart = c.markEnd = -1; c.markOn = false; c.bpm = 0;
    samplesDir().getChildFile (slotName (slot) + ".wav").deleteFile();
    saveSoon();
}

// =========================================================================================
// tipke
void MainComponent::cancel()
{
    if (mode == Mode::Recording) { stopRecording (true); return; }
    if (mode == Mode::RecStandby || mode == Mode::RecArmed) { exitRec(); return; }
    if (mode == Mode::MarkStart || mode == Mode::MarkEnd) engine.stop (markSlot);
    if (mode != Mode::Normal) { mode = Mode::Normal; markSlot = -1; delTarget = -1; truncTarget = -1; return; }
    engine.stopAll(); // u normalnom načinu CANCEL zaustavlja sve padove
    latched = {};
}

void MainComponent::delButton()
{
    if (mode == Mode::Normal)
    {
        bool any = false;
        for (int p = 0; p < 8; ++p) any = any || samples[(size_t) slotOf (p)] != nullptr;
        if (! any) { flash ("---"); return; }
        mode = Mode::Del;
    }
    else if (mode == Mode::Del) mode = Mode::Normal;
    else if (mode == Mode::TruncSel) mode = Mode::Normal;
    else if (mode == Mode::TruncConfirm) { const int t = truncTarget; mode = Mode::Normal; truncTarget = -1; if (t >= 0) doTruncate (t); }
    else if (mode == Mode::DelSel)
    {
        const int s = delTarget;
        mode = Mode::Normal; delTarget = -1;
        if (s >= 0) { removeSample (s); flash ("dEL", 600); }
    }
}

// MARK po uputama za SP-202:
//  MARK (trepće) → pad: sempl svira od početka → MARK = START (pad + MARK zajedno = sam početak)
//  → MARK = END. Drži MARK + pad: svira od postojećeg START-a i postavlja se samo END.
//  Drži DEL + MARK → pad → DEL: trajno rezanje (truncate).
void MainComponent::markButton()
{
    const double now = nowMs();
    if (delHeld && (mode == Mode::Normal || mode == Mode::Del || mode == Mode::DelSel))
    {
        bool any = false;
        for (int p = 0; p < 8; ++p) any = any || samples[(size_t) slotOf (p)] != nullptr;
        if (! any) { mode = Mode::Normal; flash ("---"); return; }
        mode = Mode::TruncSel; truncTarget = -1;
        return;
    }
    switch (mode)
    {
        case Mode::Normal: mode = Mode::MarkWait; markSlot = -1; return;
        case Mode::MarkWait: mode = Mode::Normal; return;                 // ponovni MARK = odustani
        case Mode::MarkStart:
        {
            // START: na mjestu reprodukcije; ako su pad i MARK pritisnuti zajedno, sam početak
            const bool together = now - markPadTime < 200.0 || held[(size_t) markSlot];
            markStartTmp = together || ! engine.isPlaying (markSlot) ? 0 : (int) std::round (engine.position (markSlot));
            mode = Mode::MarkEnd;
            flash ("St", 600);
            return;
        }
        case Mode::MarkEnd:
        {
            auto smp = samples[(size_t) markSlot];
            if (smp == nullptr) { mode = Mode::Normal; return; }
            int a = markStartTmp;
            int b = engine.isPlaying (markSlot) ? (int) std::round (engine.position (markSlot)) : smp->length();
            if (a > b) std::swap (a, b);
            mode = Mode::Normal;
            engine.stop (markSlot);
            if (b - a < (int) (smp->sampleRate * 0.02)) { flash ("Err"); return; }
            auto& c = cfg[(size_t) markSlot];
            c.markStart = a; c.markEnd = juce::jmin (b, smp->length()); c.markOn = true;
            saveSoon();
            flash ("End", 700);
            return;
        }
        default: return;
    }
}

void MainComponent::doTruncate (int slot)
{
    auto smp = samples[(size_t) slot];
    auto& c = cfg[(size_t) slot];
    if (smp == nullptr || ! (c.markEnd > c.markStart && c.markStart >= 0)) { flash ("---"); return; }
    const int a = juce::jlimit (0, smp->length() - 1, c.markStart), b = juce::jlimit (a + 1, smp->length(), c.markEnd);
    SampleData::Ptr ns = new SampleData();
    ns->buffer.setSize (smp->buffer.getNumChannels(), b - a);
    for (int ch = 0; ch < smp->buffer.getNumChannels(); ++ch) ns->buffer.copyFrom (ch, 0, smp->buffer, ch, a, b - a);
    ns->sampleRate = smp->sampleRate; ns->quality = smp->quality; ns->name = smp->name;
    engine.stop (slot);
    storeSample (slot, ns);              // višak je trajno izbrisan, memorija oslobođena
    c.markStart = c.markEnd = -1; c.markOn = false;
    saveSoon();
    flash ("trn", 900);
}

// BPM postavljen prije snimanja: END tako da sempl traje cijeli broj otkucaja (petlja sjeda u ritam)
void MainComponent::autoLoopPoints (int slot)
{
    auto smp = samples[(size_t) slot];
    if (smp == nullptr || seqBpm <= 0) return;
    const double beat = smp->sampleRate * 60.0 / seqBpm;
    double beats = std::round (smp->length() / beat);
    if (beats * beat > smp->length()) beats = std::floor (smp->length() / beat);
    if (beats < 1) return;
    auto& c = cfg[(size_t) slot];
    c.markStart = 0;
    c.markEnd = juce::jmin (smp->length(), (int) std::llround (beats * beat));
    c.markOn = true;
    c.bpm = seqBpm;
}

void MainComponent::stopEverything()
{
    engine.seqPlay (false);
    engine.stopAll();
    latched = {};
    held = {};
    hold = false;
    flash ("StP", 600);
}

void MainComponent::bankButton (bool card)
{
    if (mode != Mode::Normal && mode != Mode::RecStandby) return;
    if (! card)
    {
        bank = isCardBank (bank) ? lastInt : (bank == 0 ? 1 : 0);
        lastInt = bank;
    }
    else
    {
        if (! cardInserted) { flash ("no", 1000); openCardDialog(); return; }
        bank = isCardBank (bank) ? (bank == 2 ? 3 : 2) : lastCard;
        lastCard = bank;
    }
    if (mode == Mode::RecStandby && remainSec() < 0.1) flash ("FUL");
    saveSoon();
}

void MainComponent::fxButton (Fx f)
{
    if (mode == Mode::Recording) return;
    // efekt se uključuje samo na trenutnom padu
    auto& c = cfg[(size_t) slotOf (cur)];
    c.fx = c.fx == f ? Fx::None : f;
    syncFx();
    saveSoon();
}

void MainComponent::modeButton (int m)
{
    const int s = slotOf (cur);
    auto& c = cfg[(size_t) s];
    switch (m)
    {
        case 0: recQuality = (Quality) (((int) recQuality + 1) % 4); indOverrideUntil = nowMs() + 1500; break;
        case 1: recStereo = ! recStereo; indOverrideUntil = nowMs() + 1500; break;
        case 2: c.gate = ! c.gate; if (! c.gate && engine.isPlaying (s)) latched[(size_t) s] = true; break;
        case 3: c.loop = ! c.loop; if (engine.isPlaying (s)) engine.setLoop (s, c.loop); break;
        case 4: c.reverse = ! c.reverse; break;
        default: break;
    }
    saveSoon();
}

void MainComponent::holdButton()
{
    hold = ! hold;
    if (hold)
    {
        for (int s = 0; s < numSlots; ++s) if (engine.isPlaying (s)) latched[(size_t) s] = true;
    }
    else
    {
        // otpuštanje: zaustavi GATE padove koji se više ne drže
        for (int s = 0; s < numSlots; ++s)
        {
            if (! engine.isPlaying (s)) continue;
            if (cfg[(size_t) s].gate && ! held[(size_t) s]) stopSlot (s);
            else latched[(size_t) s] = false;
        }
    }
}

void MainComponent::sourceButton()
{
    source = ! source;
    engine.setSource (source);
}

void MainComponent::pcButton()
{
    if (mode == Mode::Recording) return;
    if (! engine.isComputerInput())
    {
        if (! engine.setComputerInput (true))
        {
            flash ("Err", 1500);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "RK-717",
                juce::String (juce::CharPointer_UTF8 ("Snimanje s računala nije moguće: ")) + engine.getComputerInputError());
            return;
        }
        flash ("PC", 900);
        if (mode == Mode::RecStandby || mode == Mode::RecArmed) engine.setMonitor (false);
    }
    else
    {
        engine.setComputerInput (false);
        flash ("In", 900);
        if (mode == Mode::RecStandby || mode == Mode::RecArmed) engine.setMonitor (true);
    }
}

void MainComponent::tap()
{
    const double t = nowMs();
    taps.removeIf ([t] (double x) { return t - x > 2500; });
    taps.add (t);
    beatPhase = 0;
    if (taps.size() >= 2)
    {
        double sum = 0; int n = 0;
        for (int i = juce::jmax (1, taps.size() - 4); i < taps.size(); ++i) { sum += taps[i] - taps[i - 1]; ++n; }
        setCurBpm (60000.0 / (sum / n));
    }
}

void MainComponent::setControl (float v)
{
    v = juce::jlimit (0.0f, 1.0f, v);
    if (recModeActive()) { recLevel = v; applyInGain(); }           // REC LEVEL
    else { cfg[(size_t) slotOf (cur)].fxCtl = v; syncFx(); }        // CONTROL efekta trenutnog pada
    ctlShowUntil = nowMs() + 1000;
    saveSoon();
}

void MainComponent::setPadVolume (float v)
{
    cfg[(size_t) slotOf (cur)].vol = juce::jlimit (0.0f, 1.0f, v);
    syncFx();
    flash (juce::String (juce::roundToInt (cfg[(size_t) slotOf (cur)].vol * 99)), 900);
    saveSoon();
}

void MainComponent::syncFx()
{
    for (int s = 0; s < numSlots; ++s)
    {
        engine.setSlotFx (s, cfg[(size_t) s].fx, cfg[(size_t) s].fxCtl);
        engine.setSlotGain (s, padGain (cfg[(size_t) s].vol));
        engine.setSlotMuteGroup (s, cfg[(size_t) s].muteGroup);
    }
    const auto& c = cfg[(size_t) slotOf (cur)];
    engine.setSourceFx (c.fx, c.fxCtl);
}

// =========================================================================================
// miš
void MainComponent::press (Ctl c, const juce::MouseEvent* e)
{
    if (c == PowerSwitch) { if (power) powerOff(); else powerOn(); return; }
    if (c == SetHelp)  { showHelp(); return; }
    if (c == MemCard)  { openCardDialog(); return; }
    if (c == Mic)      { showAudioSettings (deviceManager, [this] { saveSettingsSoon(); }); return; }
    if (! power) { powerOn(); return; }

    if (c >= Pad1 && c <= Pad8)
    {
        if (e != nullptr && e->mods.isPopupMenu()) { showPadMenu (c - Pad1); return; }
        padDown (c - Pad1);
        return;
    }
    switch (c)
    {
        case FxPitch: fxButton (Fx::Pitch); break;   case FxTime: fxButton (Fx::Time); break;
        case FxDelay: fxButton (Fx::Delay); break;   case FxFilter1: fxButton (Fx::Filter1); break;
        case FxFilter2: fxButton (Fx::Filter2); break; case FxRingMod: fxButton (Fx::RingMod); break;
        case ArrowDown: case ArrowUp:
            arrowDir = c == ArrowUp ? 1 : -1;
            setCurBpm (curBpm() + arrowDir * (e != nullptr && e->mods.isShiftDown() ? 0.1 : 1.0));
            if (e != nullptr && e->mods.isShiftDown()) arrowDir = 0;
            arrowDelay = 400; arrowNext = nowMs() + arrowDelay;
            break;
        case Tap: tap(); break;
        case Mode1: case Mode2: case Mode3: case Mode4: case Mode5: modeButton (c - Mode1); break;
        case BtnDel: delHeld = true; delButton(); break;
        case BtnRec: recButton(); break;
        case BtnMark: markHeld = true; markButton(); break;
        case BtnCancel: cancel(); break;
        case BtnRemain: remainHeld = true; break;
        case BtnAB: bankButton (false); break;
        case BtnCD: bankButton (true); break;
        case BtnHold: holdButton(); break;
        case BtnSource: sourceButton(); break;
        case BtnPattern:
            patternMode = ! patternMode;
            if (patternMode) flash ("P" + juce::String (editPat + 1), 900);
            saveSoon(); break;
        case BtnSong:
            songMode = ! songMode;
            engine.setSongMode (songMode);
            if (! songMode && ! engine.seqIsPlaying()) engine.seqSelectPattern (editPat);
            if (songMode && ! tvPower) tvPower = true;
            flash (songMode ? "SNG" : "PAt", 900);
            repaint (tv.getArea());
            saveSoon(); break;
        case SetPc: pcButton(); break;
        default: break;
    }
}

void MainComponent::release (Ctl c)
{
    if (c >= Pad1 && c <= Pad8) padUp (c - Pad1);
    if (c == BtnRemain) remainHeld = false;
    if (c == BtnMark) markHeld = false;
    if (c == BtnDel) delHeld = false;
    if (c == ArrowUp || c == ArrowDown) arrowDir = 0;
}

void MainComponent::mouseDown (const juce::MouseEvent& e)
{
    if (fileMenuArea().contains (e.getPosition())) { dragCtl = CtlNone; showFileMenu(); return; }
    if (handleTv (e)) { dragCtl = CtlNone; return; }
    const auto p = toFace (e.position);
    const Ctl c = face.hitTest (p);
    dragCtl = c;
    if (c == KnobVolume || c == KnobControl)
    {
        dragStartValue = c == KnobVolume ? cfg[(size_t) slotOf (cur)].vol : knobValue();
        dragStartY = e.getPosition().y;
        return;
    }
    if (c != CtlNone) { fs.pressed[(size_t) c] = true; faceDirty = true; repaint(); }
    press (c, &e);
}

void MainComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (songDragFrom >= 0)
    {
        int a = -1, b = -1;
        const auto hit = tv.hitTest (e.position, tvChannel, songMode, a, b);
        const int over = hit == TvHit::SongSlot ? a : -1;
        if (over != songDragOver) { songDragOver = over; repaint (tv.getScreenArea()); }
        return;
    }
    if (dragCtl != KnobVolume && dragCtl != KnobControl) return;
    const float sens = e.mods.isShiftDown() ? 600.0f : 160.0f;
    const float v = juce::jlimit (0.0f, 1.0f, dragStartValue + (dragStartY - e.getPosition().y) / (sens * proj().K));
    if (dragCtl == KnobVolume) setPadVolume (v);
    else setControl (v);
}

void MainComponent::mouseUp (const juce::MouseEvent&)
{
    if (songDragFrom >= 0)
    {
        // pusti: kopija patterna na ciljno mjesto (izvor ostaje)
        if (songDragOver >= 0 && songDragOver != songDragFrom)
        {
            engine.songSetSlot (songDragOver, engine.songGetSlot (songDragFrom));
            saveSoon();
        }
        songDragFrom = songDragOver = -1;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        repaint (tv.getArea());
        return;
    }
    if (dragCtl != CtlNone && dragCtl != KnobVolume && dragCtl != KnobControl)
    {
        fs.pressed[(size_t) dragCtl] = false; faceDirty = true; repaint();
        release (dragCtl);
    }
    dragCtl = CtlNone;
}

void MainComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const Ctl c = face.hitTest (toFace (e.position));
    const float d = (w.deltaY > 0 ? 1.0f : -1.0f) * 0.02f;
    if (c == KnobVolume) setPadVolume (cfg[(size_t) slotOf (cur)].vol + d);
    else if (c == KnobControl) setControl (knobValue() + d);
}

void MainComponent::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (face.hitTest (toFace (e.position)) == KnobControl) setControl (0.5f);
}

// =========================================================================================
// tipkovnica
static const int padKeys[8] { '1', '2', '3', '4', '5', '6', '7', '8' };

bool MainComponent::keyStateChanged (bool)
{
    // MARK (M) i DEL (Delete) se mogu držati, kao tipke na uređaju (čita se prije padova)
    const bool mDown = juce::KeyPress::isKeyCurrentlyDown ('M'), dDown = juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::deleteKey);
    markHeld = mDown || fs.pressed[BtnMark];
    delHeld = dDown || fs.pressed[BtnDel];
    if (! mDown) markKeyLatch = false;
    if (! dDown) delKeyLatch = false;
    bool used = false;
    for (int p = 0; p < 8; ++p)
    {
        const bool down = juce::KeyPress::isKeyCurrentlyDown (padKeys[p]);
        if (down != keyPadDown[(size_t) p])
        {
            keyPadDown[(size_t) p] = down;
            fs.pressed[(size_t) (Pad1 + p)] = down;
            if (down) { if (! power) powerOn(); else padDown (p); } else padUp (p);
            used = true;
        }
    }
    const bool q = juce::KeyPress::isKeyCurrentlyDown ('Q');
    if (q != remainHeld && (q || remainHeld)) { remainHeld = q; used = true; }
    return used;
}

bool MainComponent::keyPressed (const juce::KeyPress& k)
{
    const int code = k.getKeyCode();
    for (int p = 0; p < 8; ++p) if (code == padKeys[p]) return true;
    if (! power) { if (k == juce::KeyPress::spaceKey || k == juce::KeyPress::returnKey) powerOn(); return true; }
    if (k == juce::KeyPress::F1Key) fxButton (Fx::Pitch);
    else if (k == juce::KeyPress::F2Key) fxButton (Fx::Time);
    else if (k == juce::KeyPress::F3Key) fxButton (Fx::Delay);
    else if (k == juce::KeyPress::F4Key) fxButton (Fx::Filter1);
    else if (k == juce::KeyPress::F5Key) fxButton (Fx::Filter2);
    else if (k == juce::KeyPress::F6Key) fxButton (Fx::RingMod);
    else if (k == juce::KeyPress::escapeKey) cancel();
    else if (k == juce::KeyPress::deleteKey) { if (! delKeyLatch) { delKeyLatch = true; delButton(); } }   // bez ponavljanja dok se drži
    else if (k == juce::KeyPress::backspaceKey) delButton();
    else if (k == juce::KeyPress::upKey) setCurBpm (curBpm() + (k.getModifiers().isShiftDown() ? 0.1 : 1.0));
    else if (k == juce::KeyPress::downKey) setCurBpm (curBpm() - (k.getModifiers().isShiftDown() ? 0.1 : 1.0));
    else if (k == juce::KeyPress::tabKey) bankButton (k.getModifiers().isShiftDown());
    else if (k.getKeyCode() == juce::KeyPress::spaceKey)
    {
        // razmaknica: STOP svih zvukova; kad ništa ne svira, pokreće sekvencer
        bool any = engine.seqIsPlaying();
        for (int sl = 0; sl < numSlots && ! any; ++sl) any = engine.isPlaying (sl);
        if (any) stopEverything(); else seqTogglePlay();
    }
    else if (k == juce::KeyPress ('n', juce::ModifierKeys::commandModifier, 0)) askSaveThen ([this] { newProject(); });
    else if (k == juce::KeyPress ('o', juce::ModifierKeys::commandModifier, 0)) askSaveThen ([this] { browseOpenProject(); });
    else if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) saveProject (true, nullptr);
    else if (k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)) saveProject (false, nullptr);
    else if (k == juce::KeyPress ('q', juce::ModifierKeys::commandModifier, 0)) juce::JUCEApplication::getInstance()->systemRequestedQuit();
    else if (k == juce::KeyPress ('c', juce::ModifierKeys::commandModifier, 0)) { if (patternMode) copyPattern (editPat); else copyPad (slotOf (cur)); }
    else if (k == juce::KeyPress ('v', juce::ModifierKeys::commandModifier, 0)) { if (patternMode) pastePattern (editPat); else pastePad (slotOf (cur)); }
    else
    {
        switch (juce::CharacterFunctions::toUpperCase (k.getTextCharacter()))
        {
            case 'H': holdButton(); break;
            case 'S': sourceButton(); break;
            case 'T': tap(); break;
            case 'R': recButton(); break;
            case 'M': if (! markKeyLatch) { markKeyLatch = true; markButton(); } break;
            case 'P': pcButton(); break;
            case '?': showHelp(); break;
            case 'Q': break;
            default: return false;
        }
    }
    return true;
}

// =========================================================================================
// MIDI IN
void MainComponent::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (midiChannel > 0 && m.getChannel() != midiChannel) return;
    if (! m.isNoteOnOrOff()) return;
    const int p = m.getNoteNumber() - midiBase;
    if (p < 0 || p > 7) return;
    const bool on = m.isNoteOn();
    juce::Component::SafePointer<MainComponent> self (this);
    juce::MessageManager::callAsync ([self, p, on]
    {
        if (self == nullptr) return;
        self->fs.pressed[(size_t) (Pad1 + p)] = on;
        if (on) self->padDown (p); else self->padUp (p);
    });
}

// =========================================================================================
// datoteke i kartica
void MainComponent::filesDropped (const juce::StringArray& files, int x, int y)
{
    const Ctl c = face.hitTest (toFace ({ (float) x, (float) y }));
    if (c >= Pad1 && c <= Pad8 && files.size() > 0) loadFileToPad (c - Pad1, juce::File (files[0]));
}

void MainComponent::loadFileToPad (int pad, const juce::File& f)
{
    if (! power) powerOn();
    const int s = slotOf (pad);
    auto doLoad = [this, s, pad, f]
    {
        juce::AudioBuffer<float> buf; double sr = 44100; juce::String err;
        flash ("Lod", 5000); updateFace();
        if (! readAudio (f, buf, sr, err)) { flash ("Err", 1200); juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "RK-717", f.getFileName() + ": " + err); return; }
        engine.stop (s);
        if (importAudio (s, buf, sr, f.getFileNameWithoutExtension())) { cur = pad; flash ("Lod", 400); }
    };
    if (samples[(size_t) s] != nullptr)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
            "Pad " + juce::String (pad + 1) + " (banka " + juce::String::charToString ((juce::juce_wchar) ('A' + bank)) + juce::String (juce::CharPointer_UTF8 (") već ima sempl. Zamijeniti?")),
            "Zamijeni", "Odustani", nullptr,
            juce::ModalCallbackFunction::create ([doLoad] (int r) { if (r == 1) doLoad(); }));
    }
    else doLoad();
}

void MainComponent::exportPad (int slot)
{
    auto smp = samples[(size_t) slot];
    if (smp == nullptr) return;
    chooser = std::make_unique<juce::FileChooser> ("Izvezi WAV", dataDir().getChildFile ("RK717_" + slotName (slot) + ".wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [this, smp] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f != juce::File()) writeWav (f.withFileExtension ("wav"), smp->buffer, smp->sampleRate, 16);
        });
}

// ---------------- Copy / Paste PATTERN ----------------
void MainComponent::copyPattern (int pat)
{
    patClip.valid = true;
    patClip.from = pat;
    patClip.len = engine.seqLength (pat);
    for (int s = 0; s < numSlots; ++s) { patClip.bits[(size_t) s] = engine.seqSlotToHex (pat, s); patClip.vel[(size_t) s] = engine.seqVelToHex (pat, s); }
    flash ("CPy", 800);
}

void MainComponent::pastePattern (int pat)
{
    if (! patClip.valid) { flash ("---"); return; }
    if (pat == patClip.from && engine.seqLength (pat) == patClip.len) { flash ("PSt", 800); return; }
    auto doPaste = [this, pat]
    {
        // kopija je ista kao original: svi koraci svih banaka, jačine i duljina
        engine.seqSetLength (pat, patClip.len);
        for (int s = 0; s < numSlots; ++s)
        {
            engine.seqSlotFromHex (pat, s, patClip.bits[(size_t) s]);
            engine.seqVelFromHex (pat, s, patClip.vel[(size_t) s]);
        }
        if (pat == editPat) seqPage = juce::jmin (seqPage, patClip.len / 16 - 1);
        saveSoon();
        flash ("PSt", 800);
        repaint (tv.getArea());
    };
    if (engine.seqPatternHasSteps (pat))
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
            "P" + juce::String (pat + 1) + juce::String (juce::CharPointer_UTF8 (" već ima korake. Zamijeniti ga kopijom P")) + juce::String (patClip.from + 1) + "?",
            "Zamijeni", "Odustani", nullptr,
            juce::ModalCallbackFunction::create ([doPaste] (int r) { if (r == 1) doPaste(); }));
    else doPaste();
}

void MainComponent::showPatternMenu (int pat)
{
    juce::PopupMenu m;
    m.addSectionHeader ("Pattern P" + juce::String (pat + 1) + "   (" + juce::String (engine.seqLength (pat)) + " steps"
                        + (engine.seqPatternHasSteps (pat) ? ")" : ", prazan)"));
    m.addItem (1, "Copy PATTERN   (Ctrl+C)");
    m.addItem (2, "Paste PATTERN   (Ctrl+V)" + (patClip.valid ? "   [P" + juce::String (patClip.from + 1) + "]" : juce::String()), patClip.valid);
    m.addSeparator();
    m.addItem (3, juce::String (juce::CharPointer_UTF8 ("Obriši PATTERN")), engine.seqPatternHasSteps (pat));
    m.showMenuAsync (juce::PopupMenu::Options(), [this, pat] (int r)
    {
        if (r == 1) copyPattern (pat);
        else if (r == 2) pastePattern (pat);
        else if (r == 3)
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
                juce::String (juce::CharPointer_UTF8 ("Obrisati sve korake u P")) + juce::String (pat + 1) + "?",
                juce::String (juce::CharPointer_UTF8 ("Obriši")), "Odustani", nullptr,
                juce::ModalCallbackFunction::create ([this, pat] (int res) { if (res == 1) { engine.seqClearPattern (pat); saveSoon(); repaint (tv.getArea()); } }));
    });
}

void MainComponent::showPadMenu (int pad)
{
    if (patternMode) { showPatternMenu (pad); return; }   // PATTERN: pad = pattern P1–P8
    const int s = slotOf (pad);
    juce::PopupMenu m;
    m.addSectionHeader ("Banka " + juce::String::charToString ((juce::juce_wchar) ('A' + bank)) + " - Pad " + juce::String (pad + 1)
                        + (samples[(size_t) s] != nullptr ? " (" + samples[(size_t) s]->name + ")" : juce::String()));
    m.addItem (1, juce::String (juce::CharPointer_UTF8 ("Učitaj audio datoteku…")));
    m.addItem (2, juce::String (juce::CharPointer_UTF8 ("Izvezi WAV…")), samples[(size_t) s] != nullptr);
    m.addItem (3, juce::String (juce::CharPointer_UTF8 ("Obriši")), samples[(size_t) s] != nullptr);
    m.addSeparator();
    {
        // Mute Group: padovi iz iste grupe režu jedan drugoga
        juce::PopupMenu mg;
        const int g = cfg[(size_t) s].muteGroup;
        mg.addItem (200, "None", true, g == 0);
        for (int i = 1; i <= 8; ++i) mg.addItem (200 + i, "Group " + juce::String (i), true, g == i);
        m.addSubMenu ("Mute Group" + (g > 0 ? "   [" + juce::String (g) + "]" : juce::String()), mg);
    }
    m.addSeparator();
    m.addItem (4, "Copy PAD   (Ctrl+C)", samples[(size_t) s] != nullptr);
    m.addItem (5, "Paste PAD   (Ctrl+V)" + (clipSample != nullptr ? "   [" + clipFrom + ": " + clipSample->name + "]" : juce::String()), clipSample != nullptr);
    m.showMenuAsync (juce::PopupMenu::Options(), [this, pad, s] (int r)
    {
        if (r == 1) browseForPad (pad);
        else if (r == 2) exportPad (s);
        else if (r == 3) { engine.stop (s); removeSample (s); }
        else if (r == 4) copyPad (s);
        else if (r >= 200 && r <= 208) { cfg[(size_t) s].muteGroup = r - 200; syncFx(); saveSoon(); flash (r == 200 ? "---" : "Gr" + juce::String (r - 200), 800); }
        else if (r == 5) pastePad (s);
    });
}

// ---------------- preslušavanje u prozoru za odabir datoteke ----------------
namespace
{
/** Ploča u prozoru za odabir: čim se označi datoteka, RK-717 je svira. */
struct AudioPreview : public juce::FilePreviewComponent
{
    std::function<void (const juce::File&)> onSelect;
    juce::String name, info;

    AudioPreview() { setSize (230, 110); }

    void selectedFileChanged (const juce::File& f) override
    {
        const bool audio = f.existsAsFile() && f.hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
        name = audio ? f.getFileName() : juce::String();
        info = audio ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6  svira…")) : juce::String (juce::CharPointer_UTF8 ("Označi datoteku za preslušavanje"));
        if (onSelect) onSelect (audio ? f : juce::File());
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1d1e21));
        auto r = getLocalBounds().reduced (10);
        g.setColour (juce::Colour (0xffe8462a));
        g.setFont (faceFont (15.0f));
        g.drawText ("RK-717", r.removeFromTop (20), juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xffbbbbbb));
        g.setFont (faceFont (12.0f, false));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("Preslušavanje")), r.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (juce::Colours::white);
        g.drawText (name, r.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xffff7a50));
        g.drawText (info.isEmpty() ? juce::String (juce::CharPointer_UTF8 ("Označi datoteku za preslušavanje")) : info,
                    r.removeFromTop (18), juce::Justification::centredLeft, true);
    }
};

/** Čita samo početak datoteke (do 45 s) — dovoljno za preslušavanje, a brzo i za duge pjesme. */
bool readPreview (const juce::File& f, juce::AudioBuffer<float>& out, double& sr)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr || r->lengthInSamples <= 0) return false;
    const int n = (int) juce::jmin (r->lengthInSamples, (juce::int64) (r->sampleRate * 45.0));
    const int ch = juce::jmin (2, (int) r->numChannels);
    out.setSize (ch, n);
    r->read (&out, 0, n, 0, true, ch > 1);
    sr = r->sampleRate;
    return true;
}
} // namespace

void MainComponent::browseForPad (int pad)
{
    auto* pv = new AudioPreview();
    pv->onSelect = [this] (const juce::File& f) { previewFile (f); };
    previewComp.reset (pv);
    chooser = std::make_unique<juce::FileChooser> (juce::String (juce::CharPointer_UTF8 ("Učitaj audio datoteku")), lastBrowseDir,
                                                   "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3", true);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this, pad] (const juce::FileChooser& fc)
        {
            stopPreview();
            const auto f = fc.getResult();
            if (f != juce::File()) { lastBrowseDir = f.getParentDirectory(); loadFileToPad (pad, f); }
        },
        previewComp.get());
}

void MainComponent::previewFile (const juce::File& f)
{
    const int gen = ++previewGen;
    engine.stop (previewSlot);
    if (! power || f == juce::File()) return;
    // dekodiranje u pozadini, da prozor za odabir ne zastaje
    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, f, gen]
    {
        juce::AudioBuffer<float> buf; double sr = 44100;
        const bool ok = readPreview (f, buf, sr);
        juce::MessageManager::callAsync ([self, gen, ok, buf = std::move (buf), sr, name = f.getFileNameWithoutExtension()]() mutable
        {
            if (self == nullptr || gen != self->previewGen || ! ok) return;
            SampleData::Ptr s = new SampleData();
            s->buffer = std::move (buf);
            s->sampleRate = sr;
            s->name = name;
            if (self->previewSample != nullptr) self->graveyard.add (self->previewSample);
            self->previewSample = s;
            self->engine.play (previewSlot, s, {});
        });
    });
}

void MainComponent::stopPreview()
{
    ++previewGen;
    engine.stop (previewSlot);
    if (previewSample != nullptr) { graveyard.add (previewSample); previewSample = nullptr; }
}

void MainComponent::copyPad (int slot)
{
    if (samples[(size_t) slot] == nullptr) { flash ("---"); return; }
    clipSample = samples[(size_t) slot];
    clipCfg = cfg[(size_t) slot];
    clipFrom = slotName (slot);
    flash ("CPy", 800);
}

void MainComponent::pastePad (int slot)
{
    if (clipSample == nullptr) { flash ("---"); return; }
    if (samples[(size_t) slot] == clipSample) { flash ("PSt", 800); return; } // već je isti sempl
    auto doPaste = [this, slot]
    {
        // provjera memorije (interna za A/B, kartica za C/D)
        const bool card = isCardBank (slot / padsPerBank);
        if (card && ! cardInserted) { flash ("no", 1000); return; }
        if (usedSecWith (card, slot, clipSample.get()) > capacitySec (card) + 1e-6) { flash ("FUL", 1200); return; }
        engine.stop (slot);
        storeSample (slot, clipSample);   // semplovi se ne mijenjaju, pa se mogu dijeliti
        cfg[(size_t) slot] = clipCfg;
        cur = slot % padsPerBank;
        saveSoon();
        flash ("PSt", 800);
    };
    if (samples[(size_t) slot] != nullptr)
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
            "Pad " + slotName (slot) + juce::String (juce::CharPointer_UTF8 (" već ima sempl. Zamijeniti ga s ")) + clipFrom + "?",
            "Zamijeni", "Odustani", nullptr,
            juce::ModalCallbackFunction::create ([doPaste] (int r) { if (r == 1) doPaste(); }));
    else doPaste();
}

void MainComponent::openCardDialog()
{
    showCardDialog (cardInserted, cardMB, usedSec (true), capacitySec (true), [this] (int action, int mb)
    {
        switch (action)
        {
            case 1: insertNewCard (mb); break;
            case 2: saveCardToFile(); break;
            case 3: loadCardFromFile(); break;
            case 4:
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
                    juce::String (juce::CharPointer_UTF8 ("Izvaditi karticu? Semplovi s banaka C i D bit će uklonjeni (prije ih spremi u datoteku).")),
                    "Izvadi", "Odustani", nullptr,
                    juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) ejectCard(); }));
                break;
            default: break;
        }
    });
}

void MainComponent::insertNewCard (int mb)
{
    cardInserted = true; cardMB = mb;
    flash ("Crd");
    saveSoon();
}

void MainComponent::ejectCard()
{
    for (int s = 2 * padsPerBank; s < numSlots; ++s) { engine.stop (s); removeSample (s); cfg[(size_t) s] = {}; }
    cardInserted = false;
    if (isCardBank (bank)) bank = lastInt;
    saveSoon();
}

void MainComponent::saveCardToFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Spremi karticu", dataDir().getChildFile ("kartica.rkcard"), "*.rkcard");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            f = f.withFileExtension ("rkcard");
            juce::ZipFile::Builder zb;
            juce::XmlElement xml ("RKCARD");
            xml.setAttribute ("capacityMB", cardMB);
            for (int s = 2 * padsPerBank; s < numSlots; ++s)
            {
                if (samples[(size_t) s] == nullptr) continue;
                const auto wav = samplesDir().getChildFile (slotName (s) + ".wav");
                zb.addFile (wav, 9, slotName (s) + ".wav");
                auto* e = xml.createNewChildElement ("PAD");
                const auto& c = cfg[(size_t) s];
                e->setAttribute ("slot", slotName (s));
                e->setAttribute ("quality", (int) samples[(size_t) s]->quality);
                e->setAttribute ("name", samples[(size_t) s]->name);
                e->setAttribute ("gate", c.gate); e->setAttribute ("loop", c.loop); e->setAttribute ("reverse", c.reverse);
                e->setAttribute ("markOn", c.markOn); e->setAttribute ("markStart", c.markStart); e->setAttribute ("markEnd", c.markEnd);
                e->setAttribute ("bpm", c.bpm);
            }
            juce::MemoryOutputStream mo;
            xml.writeTo (mo);
            zb.addEntry (new juce::MemoryInputStream (mo.getMemoryBlock(), true), 9, "card.xml", juce::Time::getCurrentTime());
            f.deleteFile();
            juce::FileOutputStream os (f);
            double progress = 0;
            if (os.openedOk() && zb.writeToStream (os, &progress)) flash ("SAv", 800);
            else flash ("Err", 1200);
        });
}

void MainComponent::loadCardFromFile()
{
    chooser = std::make_unique<juce::FileChooser> (juce::String (juce::CharPointer_UTF8 ("Učitaj karticu")), dataDir(), "*.rkcard");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            juce::ZipFile zip (f);
            const auto* idx = zip.getEntry ("card.xml");
            if (idx == nullptr) { flash ("Err", 1200); return; }
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*idx));
            auto xml = juce::XmlDocument::parse (in->readEntireStreamAsString());
            if (xml == nullptr || ! xml->hasTagName ("RKCARD")) { flash ("Err", 1200); return; }
            ejectCard();
            cardInserted = true;
            cardMB = xml->getIntAttribute ("capacityMB", 64);
            auto tmp = juce::File::createTempFile (".wav");
            for (auto* e : xml->getChildWithTagNameIterator ("PAD"))
            {
                const auto name = e->getStringAttribute ("slot");
                const int s = (name[0] - 'A') * padsPerBank + name.substring (1).getIntValue() - 1;
                if (s < 2 * padsPerBank || s >= numSlots) continue;
                const auto* ze = zip.getEntry (name + ".wav");
                if (ze == nullptr) continue;
                {
                    std::unique_ptr<juce::InputStream> ws (zip.createStreamForEntry (*ze));
                    tmp.deleteFile();
                    juce::FileOutputStream fo (tmp);
                    fo.writeFromInputStream (*ws, -1);
                }
                juce::AudioBuffer<float> buf; double sr; juce::String err;
                if (! readAudio (tmp, buf, sr, err)) continue;
                SampleData::Ptr smp = new SampleData();
                smp->buffer = std::move (buf); smp->sampleRate = sr;
                smp->quality = (Quality) juce::jlimit (0, 3, e->getIntAttribute ("quality"));
                smp->name = e->getStringAttribute ("name");
                auto& c = cfg[(size_t) s];
                c.gate = e->getBoolAttribute ("gate"); c.loop = e->getBoolAttribute ("loop"); c.reverse = e->getBoolAttribute ("reverse");
                c.markOn = e->getBoolAttribute ("markOn"); c.markStart = e->getIntAttribute ("markStart", -1); c.markEnd = e->getIntAttribute ("markEnd", -1);
                c.bpm = e->getDoubleAttribute ("bpm");
                storeSample (s, smp);
            }
            tmp.deleteFile();
            flash ("Crd");
            saveSoon();
        });
}

// =========================================================================================
// pohrana postavki
juce::File MainComponent::settingsFile() const { return dataDir().getChildFile ("settings.xml"); }

std::unique_ptr<juce::XmlElement> MainComponent::projectXml() const
{
    auto xml = std::make_unique<juce::XmlElement> ("RK717");
    xml->setAttribute ("bank", bank); xml->setAttribute ("lastInt", lastInt); xml->setAttribute ("lastCard", lastCard);
    xml->setAttribute ("cur", cur); xml->setAttribute ("quality", (int) recQuality); xml->setAttribute ("stereo", recStereo);
    xml->setAttribute ("volume", volume); xml->setAttribute ("recLevel", recLevel);
    xml->setAttribute ("cardInserted", cardInserted); xml->setAttribute ("cardMB", cardMB);
    xml->setAttribute ("tvChannel", tvChannel);
    xml->setAttribute ("seqBpm", seqBpm); xml->setAttribute ("bpmSet", bpmTouched);
    xml->setAttribute ("editPat", editPat); xml->setAttribute ("songMode", songMode); xml->setAttribute ("patternMode", patternMode);
    {
        juce::StringArray sg;
        for (int i = 0; i < 32; ++i) sg.add (juce::String (engine.songGetSlot (i)));
        xml->setAttribute ("song", sg.joinIntoString (","));
    }
    for (int p = 0; p < 8; ++p)
    {
        auto* pe = xml->createNewChildElement ("PATTERN");
        pe->setAttribute ("n", p + 1); pe->setAttribute ("len", engine.seqLength (p));
        for (int sl = 0; sl < numSlots; ++sl)
        {
            const auto hex = engine.seqSlotToHex (p, sl);
            if (hex.containsAnyOf ("123456789abcdefABCDEF"))
            {
                auto* se = pe->createNewChildElement ("S");
                se->setAttribute ("slot", slotName (sl)); se->setAttribute ("bits", hex);
                const auto vh = engine.seqVelToHex (p, sl);
                if (vh.containsAnyOf ("123456789abcdefABCDEF")) se->setAttribute ("vel", vh);
            }
        }
    }
    for (int s = 0; s < numSlots; ++s)
    {
        auto* e = xml->createNewChildElement ("PAD");
        const auto& c = cfg[(size_t) s];
        e->setAttribute ("slot", slotName (s));
        e->setAttribute ("gate", c.gate); e->setAttribute ("loop", c.loop); e->setAttribute ("reverse", c.reverse);
        e->setAttribute ("markOn", c.markOn); e->setAttribute ("markStart", c.markStart); e->setAttribute ("markEnd", c.markEnd);
        e->setAttribute ("bpm", c.bpm);
        e->setAttribute ("fx", (int) c.fx); e->setAttribute ("fxCtl", c.fxCtl); e->setAttribute ("vol", c.vol);
        e->setAttribute ("muteGroup", c.muteGroup);
        if (samples[(size_t) s] != nullptr) { e->setAttribute ("quality", (int) samples[(size_t) s]->quality); e->setAttribute ("name", samples[(size_t) s]->name); }
    }
    return xml;
}

void MainComponent::applyProjectXml (const juce::XmlElement& xml, const std::function<juce::File (const juce::String&)>& wavFor)
{
    bank = juce::jlimit (0, 3, xml.getIntAttribute ("bank")); lastInt = xml.getIntAttribute ("lastInt", 0); lastCard = xml.getIntAttribute ("lastCard", 2);
    cur = juce::jlimit (0, 7, xml.getIntAttribute ("cur")); recQuality = (Quality) juce::jlimit (0, 3, xml.getIntAttribute ("quality"));
    recStereo = xml.getBoolAttribute ("stereo", true);
    volume = (float) xml.getDoubleAttribute ("volume", 0.7); recLevel = (float) xml.getDoubleAttribute ("recLevel", 0.5);
    cardInserted = xml.getBoolAttribute ("cardInserted"); cardMB = xml.getIntAttribute ("cardMB", 64);
    tvChannel = juce::jlimit (0, 1, xml.getIntAttribute ("tvChannel"));
    engine.seqClearAll();
    // stari projekti (jedna sekvenca) idu u P1
    engine.seqSetLength (0, juce::jlimit (16, 128, xml.getIntAttribute ("seqLen", 16)));
    for (auto* pe : xml.getChildWithTagNameIterator ("PATTERN"))
    {
        const int p = pe->getIntAttribute ("n") - 1;
        if (p < 0 || p >= 8) continue;
        engine.seqSetLength (p, juce::jlimit (16, 128, pe->getIntAttribute ("len", 16)));
        for (auto* se : pe->getChildWithTagNameIterator ("S"))
        {
            const auto nm = se->getStringAttribute ("slot");
            const int sl = (nm[0] - 'A') * padsPerBank + nm.substring (1).getIntValue() - 1;
            if (sl >= 0 && sl < numSlots)
            {
                engine.seqSlotFromHex (p, sl, se->getStringAttribute ("bits"));
                if (se->hasAttribute ("vel")) engine.seqVelFromHex (p, sl, se->getStringAttribute ("vel"));
            }
        }
    }
    {
        const auto sg = juce::StringArray::fromTokens (xml.getStringAttribute ("song"), ",", "");
        for (int i = 0; i < 32; ++i) engine.songSetSlot (i, i < sg.size() ? juce::jlimit (-1, 7, sg[i].getIntValue()) : -1);
    }
    bpmTouched = xml.getBoolAttribute ("bpmSet", false);
    editPat = juce::jlimit (0, 7, xml.getIntAttribute ("editPat"));
    songMode = xml.getBoolAttribute ("songMode"); patternMode = xml.getBoolAttribute ("patternMode");
    engine.setSongMode (songMode);
    engine.seqSelectPattern (editPat);
    seqBpm = xml.getDoubleAttribute ("seqBpm", xml.getDoubleAttribute ("bpm", 120));
    seqPage = 0;
    engine.seqSetBpm (seqBpm);
    for (auto* e : xml.getChildWithTagNameIterator ("PAD"))
    {
        const auto name = e->getStringAttribute ("slot");
        const int s = (name[0] - 'A') * padsPerBank + name.substring (1).getIntValue() - 1;
        if (s < 0 || s >= numSlots) continue;
        auto& c = cfg[(size_t) s];
        c.gate = e->getBoolAttribute ("gate"); c.loop = e->getBoolAttribute ("loop"); c.reverse = e->getBoolAttribute ("reverse");
        c.markOn = e->getBoolAttribute ("markOn"); c.markStart = e->getIntAttribute ("markStart", -1); c.markEnd = e->getIntAttribute ("markEnd", -1);
        c.bpm = e->getDoubleAttribute ("bpm");
        if (e->hasAttribute ("seq")) engine.seqSlotFromHex (0, s, e->getStringAttribute ("seq"));   // stari format
        c.fx = (Fx) juce::jlimit (0, 6, e->getIntAttribute ("fx"));
        c.fxCtl = (float) e->getDoubleAttribute ("fxCtl", 0.5);
        c.vol = (float) e->getDoubleAttribute ("vol", 0.8);
        c.muteGroup = juce::jlimit (0, 8, e->getIntAttribute ("muteGroup"));
        if (! e->hasAttribute ("quality")) continue;
        const auto wav = wavFor (name);
        juce::AudioBuffer<float> buf; double sr; juce::String err;
        if (wav.existsAsFile() && readAudio (wav, buf, sr, err))
        {
            SampleData::Ptr smp = new SampleData();
            smp->buffer = std::move (buf); smp->sampleRate = sr;
            smp->quality = (Quality) juce::jlimit (0, 3, e->getIntAttribute ("quality"));
            smp->name = e->getStringAttribute ("name");
            samples[(size_t) s] = smp;
        }
    }
    if (isCardBank (bank) && ! cardInserted) bank = 0;
}

void MainComponent::saveAll()
{
    auto xml = projectXml();
    // postavke programa (nisu dio projekta)
    xml->setAttribute ("monitor", monitor);
    xml->setAttribute ("browseDir", lastBrowseDir.getFullPathName());
    xml->setAttribute ("tvPower", tvPower);
    xml->setAttribute ("midiBase", midiBase); xml->setAttribute ("midiChannel", midiChannel);
    juce::StringArray midiOn;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (deviceManager.isMidiInputDeviceEnabled (d.identifier)) midiOn.add (d.identifier);
    xml->setAttribute ("midiInputs", midiOn.joinIntoString ("|"));
    xml->setAttribute ("projectFile", projectFile.getFullPathName());
    xml->setAttribute ("projectDirty", projectDirty);
    xml->setAttribute ("recent", recent.toString());
    xml->setAttribute ("exportFile", lastExport.file.getFullPathName()); xml->setAttribute ("exportMp3", lastExport.mp3);
    xml->setAttribute ("exportRate", lastExport.sampleRate); xml->setAttribute ("exportBits", lastExport.wavBits);
    xml->setAttribute ("exportKbps", lastExport.mp3Kbps); xml->setAttribute ("exportMono", lastExport.mono);
    xml->setAttribute ("exportTail", lastExport.tailSec); xml->setAttribute ("exportNormalize", lastExport.normalize);
    xml->setAttribute ("exportArtist", lastExport.artist);
    if (revertOnStart.isNotEmpty()) xml->setAttribute ("revertOnStart", revertOnStart);
    if (auto st = deviceManager.createStateXml()) xml->addChildElement (st.release());
    xml->writeTo (settingsFile());
}

void MainComponent::loadAll()
{
    auto xml = juce::XmlDocument::parse (settingsFile());
    juce::StringArray midiOn;
    if (xml != nullptr)
    {
        applyProjectXml (*xml, [] (const juce::String& slot) { return samplesDir().getChildFile (slot + ".wav"); });
        monitor = xml->getBoolAttribute ("monitor");
        tvPower = xml->getBoolAttribute ("tvPower", true);
        if (xml->getStringAttribute ("browseDir").isNotEmpty()) lastBrowseDir = juce::File (xml->getStringAttribute ("browseDir"));
        midiBase = xml->getIntAttribute ("midiBase", 60); midiChannel = xml->getIntAttribute ("midiChannel", 0);
        midiOn = juce::StringArray::fromTokens (xml->getStringAttribute ("midiInputs"), "|", "");
        if (xml->getStringAttribute ("projectFile").isNotEmpty()) projectFile = juce::File (xml->getStringAttribute ("projectFile"));
        projectDirty = xml->getBoolAttribute ("projectDirty");
        recent.restoreFromString (xml->getStringAttribute ("recent"));
        if (xml->getStringAttribute ("exportFile").isNotEmpty()) lastExport.file = juce::File (xml->getStringAttribute ("exportFile"));
        lastExport.mp3 = xml->getBoolAttribute ("exportMp3"); lastExport.sampleRate = xml->getDoubleAttribute ("exportRate", 44100);
        lastExport.wavBits = xml->getIntAttribute ("exportBits", 24); lastExport.mp3Kbps = xml->getIntAttribute ("exportKbps", 320);
        lastExport.mono = xml->getBoolAttribute ("exportMono"); lastExport.tailSec = xml->getDoubleAttribute ("exportTail", 2.0);
        lastExport.normalize = xml->getBoolAttribute ("exportNormalize"); lastExport.artist = xml->getStringAttribute ("exportArtist");
        revertOnStart = xml->getStringAttribute ("revertOnStart");
    }
    // MIDI ulazi: zapamćeni, a prvi put svi dostupni
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        deviceManager.setMidiInputDeviceEnabled (d.identifier, xml == nullptr || midiOn.contains (d.identifier));
}

// =========================================================================================
// projekt: FILE izbornik
void MainComponent::setDirty (bool d)
{
    if (projectDirty == d) return;
    projectDirty = d;
    updateTitle();
    repaint (fileMenuArea().expanded (400, 0).withX (0));
}

juce::String MainComponent::projectName() const
{
    return projectFile == juce::File() ? juce::String ("Untitled") : projectFile.getFileNameWithoutExtension();
}

void MainComponent::updateTitle()
{
    if (auto* w = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent()))
        w->setName ("RK-717 Sampler  -  " + projectName() + (projectDirty ? " *" : ""));
}

juce::Rectangle<int> MainComponent::fileMenuArea() const { return { 14, 10, 84, 30 }; }

void MainComponent::showFileMenu()
{
    juce::PopupMenu m, rec;
    m.addItem (1, "New Project", true, false);
    m.addItem (2, juce::String (juce::CharPointer_UTF8 ("Open Project\xe2\x80\xa6")));
    recent.removeNonExistentFiles();
    recent.createPopupMenuItems (rec, 100, true, false);
    if (recent.getNumFiles() > 0) { rec.addSeparator(); rec.addItem (99, "Clear Recent"); }
    m.addSubMenu ("Open Recent", rec, recent.getNumFiles() > 0);
    m.addSeparator();
    m.addItem (3, "Save Project");
    m.addItem (4, juce::String (juce::CharPointer_UTF8 ("Save Project As\xe2\x80\xa6")));
    m.addSeparator();
    m.addItem (8, juce::String (juce::CharPointer_UTF8 ("Export Song (MP3 / WAV)\xe2\x80\xa6")));
    m.addSeparator();
    m.addItem (6, juce::String (juce::CharPointer_UTF8 ("Audio / ASIO Settings\xe2\x80\xa6")));
    m.addItem (7, juce::String (juce::CharPointer_UTF8 ("MIDI Settings\xe2\x80\xa6")));
    m.addSeparator();
    m.addItem (5, "Quit");
    const auto area = localAreaToGlobal (fileMenuArea());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area), [this] (int r)
    {
        if (r == 1) askSaveThen ([this] { newProject(); });
        else if (r == 2) askSaveThen ([this] { browseOpenProject(); });
        else if (r == 3) saveProject (false, nullptr);
        else if (r == 4) saveProject (true, nullptr);
        else if (r == 5) juce::JUCEApplication::getInstance()->systemRequestedQuit();
        else if (r == 6) showAudioSettings (deviceManager, [this] { saveSettingsSoon(); });
        else if (r == 7) showMidiSettings (*this);
        else if (r == 8) showExport();
        else if (r == 99) { recent.clear(); saveSettingsSoon(); }
        else if (r >= 100)
        {
            const auto f = recent.getFile (r - 100);
            askSaveThen ([this, f] { openProject (f); });
        }
    });
}

void MainComponent::askSaveThen (std::function<void()> next, std::function<void()> onDiscard)
{
    if (! projectDirty) { next(); return; }
    juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
        juce::String (juce::CharPointer_UTF8 ("Želiš li spremiti promjene u projektu \"")) + projectName() + "\"?",
        "Save", "Don't Save", "Cancel", nullptr,
        juce::ModalCallbackFunction::create ([this, next, onDiscard] (int r)
        {
            if (r == 1) saveProject (false, next);               // spremi pa nastavi
            else if (r == 2) { if (onDiscard) onDiscard(); next(); } // ne spremaj
            // 0 = Cancel: ništa
        }));
}

void MainComponent::requestQuit (std::function<void()> quitNow)
{
    askSaveThen ([this, quitNow] { saveAll(); quitNow(); },
                 [this]
                 {
                     // promjene se odbacuju: kod sljedećeg pokretanja vraća se spremljeni projekt (ili prazan)
                     revertOnStart = projectFile.existsAsFile() ? projectFile.getFullPathName() : juce::String ("new");
                 });
}

void MainComponent::clearProject()
{
    engine.seqPlay (false);
    engine.stopAll();
    stopPreview();
    for (int s = 0; s < numSlots; ++s) { removeSample (s); cfg[(size_t) s] = {}; }
    engine.seqClearAll();
    seqBpm = 120; seqPage = 0; seqRec = false; bpmTouched = false;
    editPat = 0; songMode = false; patternMode = false;
    engine.setSongMode (false); engine.seqSelectPattern (0);
    engine.seqSetBpm (seqBpm);
    bank = 0; lastInt = 0; lastCard = 2; cur = 0;
    hold = false;
    mode = Mode::Normal;
    // ostaci starih datoteka sempla
    for (const auto& f : samplesDir().findChildFiles (juce::File::findFiles, false, "*.wav")) f.deleteFile();
}

void MainComponent::newProject()
{
    clearProject();
    projectFile = juce::File();
    projectDirty = true; setDirty (false);
    updateTitle();
    saveAll();
    flash ("nEU", 900);
}

void MainComponent::browseOpenProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Open Project", projectFile.existsAsFile() ? projectFile.getParentDirectory() : projectsDir(), "*.rkproj");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) openProject (fc.getResult()); });
}

juce::File MainComponent::projectsDir() const
{
    auto d = dataDir().getChildFile ("Projects");
    d.createDirectory();
    return d;
}

bool MainComponent::openProject (const juce::File& f)
{
    juce::ZipFile zip (f);
    const auto* idx = zip.getEntry ("project.xml");
    std::unique_ptr<juce::XmlElement> xml;
    if (idx != nullptr)
        if (std::unique_ptr<juce::InputStream> in { zip.createStreamForEntry (*idx) })
            xml = juce::XmlDocument::parse (in->readEntireStreamAsString());
    if (xml == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "RK-717",
            juce::String (juce::CharPointer_UTF8 ("Projekt se ne može otvoriti: ")) + f.getFullPathName());
        recent.removeFile (f);
        return false;
    }
    clearProject();
    // semplovi iz projekta se raspakiraju u radnu mapu
    zip.uncompressTo (samplesDir(), true);
    samplesDir().getChildFile ("project.xml").deleteFile();
    applyProjectXml (*xml, [] (const juce::String& slot) { return samplesDir().getChildFile (slot + ".wav"); });
    engine.setVolume (volume * volume * 1.4f);
    syncFx();
    applyInGain();
    projectFile = f;
    recent.addFile (f);
    projectDirty = true; setDirty (false);
    updateTitle();
    faceDirty = true;
    saveAll();
    repaint();
    flash ("OPn", 900);
    return true;
}

void MainComponent::saveProject (bool saveAs, std::function<void()> after)
{
    if (saveAs || ! projectFile.existsAsFile())
    {
        const auto start = projectFile != juce::File() ? projectFile : projectsDir().getChildFile ("Projekt.rkproj");
        chooser = std::make_unique<juce::FileChooser> (saveAs ? "Save Project As" : "Save Project", start, "*.rkproj");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this, after] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == juce::File()) return; // odustao: ne nastavlja (npr. ne zatvara program)
                if (writeProject (f.withFileExtension ("rkproj")) && after) after();
            });
        return;
    }
    if (writeProject (projectFile) && after) after();
}

bool MainComponent::writeProject (const juce::File& f)
{
    juce::ZipFile::Builder zb;
    for (int s = 0; s < numSlots; ++s)
        if (samples[(size_t) s] != nullptr)
        {
            const auto wav = samplesDir().getChildFile (slotName (s) + ".wav");
            if (! wav.existsAsFile()) writeWav (wav, samples[(size_t) s]->buffer, samples[(size_t) s]->sampleRate, 16);
            zb.addFile (wav, 6, slotName (s) + ".wav");
        }
    juce::MemoryOutputStream mo;
    projectXml()->writeTo (mo);
    zb.addEntry (new juce::MemoryInputStream (mo.getMemoryBlock(), true), 9, "project.xml", juce::Time::getCurrentTime());
    auto tmp = f.getSiblingFile (f.getFileName() + ".tmp");
    tmp.deleteFile();
    bool ok = false;
    {
        juce::FileOutputStream os (tmp);
        double progress = 0;
        ok = os.openedOk() && zb.writeToStream (os, &progress);
    }
    ok = ok && tmp.moveFileTo (f);
    if (! ok)
    {
        tmp.deleteFile();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "RK-717",
            juce::String (juce::CharPointer_UTF8 ("Projekt se ne može spremiti: ")) + f.getFullPathName());
        return false;
    }
    projectFile = f;
    recent.addFile (f);
    setDirty (false);
    updateTitle();
    saveAll();
    flash ("SAv", 900);
    return true;
}

void MainComponent::paintFileMenu (juce::Graphics& g)
{
    const auto r = fileMenuArea().toFloat();
    g.setColour (juce::Colour (0x70000000)); g.fillRoundedRectangle (r.translated (2, 3), 5);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3a3b3f), 0, r.getY(), juce::Colour (0xff1e1f22), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 5);
    g.setColour (juce::Colour (0x35ffffff)); g.drawRoundedRectangle (r.reduced (0.5f), 5, 1.0f);
    g.setColour (juce::Colour (0xffe8462a));
    g.setFont (faceFont (14.0f));
    g.drawText (juce::String (juce::CharPointer_UTF8 ("FILE  \xe2\x96\xbe")), r, juce::Justification::centred);
    const auto name = projectName() + (projectDirty ? "  *" : "");
    g.setFont (faceFont (14.0f, false));
    const float nw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 20.0f;
    juce::Rectangle<float> nr (r.getRight() + 8, r.getY() + 3, nw, r.getHeight() - 6);
    g.setColour (juce::Colour (0xa0141414)); g.fillRoundedRectangle (nr, 4);   // podloga da se ime čita na zidu
    g.setColour (juce::Colour (0xfff0e6da));
    g.drawText (name, nr, juce::Justification::centred);
}

// =========================================================================================
// raspored: vodoravni, istrošeni metalni ormarić preko gotovo cijelog zida; lijevo sampler, desno
// ekran televizora (gledano ravno). Mjere su u jedinicama ploče samplera (480 × 680).
static constexpr float cabMargin = 34.0f, cabGap = 30.0f, cabLip = 18.0f, pipeH = 34.0f, brickMargin = 30.0f;
static float tvH() { return Face::H - 40.0f; }
static float tvW() { return tvH() / 0.66f; }
static float cabW() { return cabMargin + Face::W + cabGap + tvW() + cabMargin; }
static float doorH() { return cabMargin + Face::H + cabMargin; }

MainComponent::Projection MainComponent::proj() const
{
    Projection p;
    const float totalH = cabLip + doorH() + pipeH;
    p.K = juce::jmin (((float) getWidth() - 2.0f * brickMargin) / (cabW() + 16.0f), ((float) getHeight() - 2.0f * brickMargin) / totalH);
    const float left = ((float) getWidth() - cabW() * p.K) * 0.5f;
    const float top = ((float) getHeight() - totalH * p.K) * 0.5f;
    p.offX = left + cabMargin * p.K;
    p.offY = top + (cabLip + cabMargin) * p.K;
    return p;
}

juce::Point<float> MainComponent::toFace (juce::Point<float> sp) const
{
    const auto p = proj();
    return { (sp.x - p.offX) / p.K, (sp.y - p.offY) / p.K };
}

juce::Point<float> MainComponent::toScreen (juce::Point<float> fp) const
{
    const auto p = proj();
    return { p.offX + fp.x * p.K, p.offY + fp.y * p.K };
}

void MainComponent::resized()
{
    layoutTv();
    tableImage = {};
    faceDirty = true;
}

void MainComponent::layoutTv()
{
    const auto p = proj();
    const float x = p.offX + (Face::W + cabGap) * p.K;
    const float y = p.offY + (Face::H - tvH()) * 0.5f * p.K;
    tv.setFront ({ x, y, tvW() * p.K, tvH() * p.K });
}

// ---------------- zid od cigli, metalni ormarić, cijevi i sjene (crta se jednom) ----------------
// Zid: fotografska tekstura "Large Red Bricks" (Poly Haven, Rob Tuytel, CC0), unaprijed osvijetljena
// suncem iz gornjeg lijevog kuta (vidi Resources/TEXTURES.txt). Sunce baca oštre sjene udesno i dolje.
static juce::Image metalTexture()
{
    // "Rusty Metal Sheet" (Poly Haven, Amal Kumar, CC0), unaprijed osvijetljen
    static juce::Image img = juce::ImageCache::getFromMemory (BinaryData::CabinetMetal_jpg, BinaryData::CabinetMetal_jpgSize);
    return img;
}

// Pozadina renderirana u Blenderu (blender/scene.py): zid, hrđavi ormarić, cijevi, kućišta i sunčeve
// sjene. Kadar je 1.6 × širina ormarića, središte slike je središte vrata ormarića.
static juce::Image sceneImage()
{
    static juce::Image img = juce::ImageCache::getFromMemory (BinaryData::Scene_jpg, BinaryData::Scene_jpgSize);
    return img;
}

// Prozirni sloj iz Blendera (blender/scene.py, overlay): kablovi i njihove sjene, iznad samplera i ekrana
static juce::Image overlayImage()
{
    static juce::Image img = juce::ImageCache::getFromMemory (BinaryData::Overlay_png, BinaryData::Overlay_pngSize);
    return img;
}

static juce::Image brickTexture()
{
    static juce::Image img = juce::ImageCache::getFromMemory (BinaryData::BrickWall_jpg, BinaryData::BrickWall_jpgSize);
    return img;
}

/** sjena: tamni dio sa skoro oštrim rubom (sunce), lagano zamućen */
static void castShadow (juce::Graphics& g, const juce::Path& p, int w, int h, float alpha, float blur)
{
    juce::Image m (juce::Image::SingleChannel, w, h, true);
    {
        juce::Graphics mg (m);
        mg.setColour (juce::Colours::white);
        mg.fillPath (p);
    }
    if (blur >= 1.0f)
    {
        juce::ImageConvolutionKernel k (juce::jmax (3, juce::roundToInt (blur) * 2 + 1));
        k.createGaussianBlur (blur);
        k.applyToImage (m, m, m.getBounds());
    }
    g.setColour (juce::Colour (0xff140a06).withAlpha (alpha));
    g.drawImageAt (m, 0, 0, true);
}

static float jag (float t, float seed)
{
    // nepravilan rub sjene (grane i lišće puzavice)
    return std::sin (t * 23.0f + seed) * 0.35f + std::sin (t * 57.0f + seed * 2.1f) * 0.22f + std::sin (t * 131.0f + seed * 0.7f) * 0.12f;
}

// prljavština, ogrebotine, oguljenost, hrđa, pukotine i patina preko samplera / ekrana
// (crta se jednom u prozirnu sliku veličine uređaja i stavlja preko njega)
juce::Image MainComponent::makeGrime (juce::Rectangle<float> r, float corner, float K, int seed, bool glass)
{
    using C = juce::Colour;
    const int iw = juce::jmax (1, (int) std::ceil (r.getWidth()) + 2), ih = juce::jmax (1, (int) std::ceil (r.getHeight()) + 2);
    juce::Image img (juce::Image::ARGB, iw, ih, true);
    juce::Graphics g (img);
    juce::Path clip; clip.addRoundedRectangle (1.0f, 1.0f, r.getWidth(), r.getHeight(), corner);
    g.reduceClipRegion (clip);
    const float W = r.getWidth(), H = r.getHeight();
    juce::Random rnd (seed);
    auto blob = [&rnd] (juce::Point<float> c, float rad)
    {
        juce::Path p;
        for (int i = 0; i < 16; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / 16.0f;
            const float rr = rad * (0.55f + rnd.nextFloat() * 0.6f);
            const juce::Point<float> q (c.x + std::cos (a) * rr, c.y + std::sin (a) * rr * 0.8f);
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        p.closeSubPath();
        return p;
    };
    // patina i prašina: više pri dnu i u kutovima
    g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, H * 0.45f, C (0x403a2c1c), 0, H, false));
    g.fillAll();
    for (int i = 0; i < (int) (W * H / 30); ++i)
    {
        const float x = rnd.nextFloat() * W, y = rnd.nextFloat() * H;
        const float edge = juce::jmin (juce::jmin (x, W - x), juce::jmin (y, H - y)) / (0.25f * juce::jmin (W, H));
        if (rnd.nextFloat() < juce::jlimit (0.15f, 1.0f, 1.0f - edge * 0.8f) + y / H * 0.3f)
        {
            g.setColour (C (0xffc8b89a).withAlpha (0.05f + rnd.nextFloat() * 0.10f));
            g.fillEllipse (x, y, 1.0f + rnd.nextFloat() * 1.5f, 1.0f + rnd.nextFloat() * 1.5f);
        }
    }
    // mrlje (prsti, prljavština)
    for (int i = 0; i < 18; ++i)
    {
        // na staklu svijetli prašnjavi tragovi, na kućištu tamne mrlje
        if (glass) g.setColour (C (0xffd8d2c4).withAlpha (0.025f + rnd.nextFloat() * 0.04f));
        else g.setColour (C (rnd.nextBool() ? 0xff2a1e14 : 0xff4a3a28).withAlpha (0.05f + rnd.nextFloat() * 0.08f));
        g.fillPath (blob ({ rnd.nextFloat() * W, H * 0.3f + rnd.nextFloat() * H * 0.7f }, (8 + rnd.nextFloat() * 28) * K));
    }
    if (! glass)
    {
        // oguljena boja po rubovima: ispod se vidi svjetlija sivkasta podloga
        for (int i = 0; i < 40; ++i)
        {
            float x, y;
            const int side = rnd.nextInt (4);
            if (side == 0)      { x = rnd.nextFloat() * 10 * K;      y = rnd.nextFloat() * H; }
            else if (side == 1) { x = W - rnd.nextFloat() * 10 * K;  y = rnd.nextFloat() * H; }
            else if (side == 2) { x = rnd.nextFloat() * W;           y = H - rnd.nextFloat() * 10 * K; }
            else                { x = rnd.nextFloat() * W;           y = rnd.nextFloat() * 8 * K; }
            const float rad = (2 + rnd.nextFloat() * 6) * K;
            g.setColour (C (0xff9a968c).withAlpha (0.75f)); g.fillPath (blob ({ x, y }, rad));
            g.setColour (C (0xff1a1714).withAlpha (0.35f)); g.strokePath (blob ({ x, y }, rad), juce::PathStrokeType (0.8f));
        }
        // hrđa oko kutova i vijaka, s curenjem
        const juce::Point<float> spots[] { { 12 * K, 12 * K }, { W - 12 * K, 12 * K }, { 12 * K, H - 12 * K }, { W - 12 * K, H - 12 * K } };
        for (const auto& sp : spots)
            for (int k = 0; k < 4; ++k)
            {
                const juce::Point<float> c (sp.x + (rnd.nextFloat() - 0.5f) * 14 * K, sp.y + (rnd.nextFloat() - 0.5f) * 10 * K);
                const float rad = (2.5f + rnd.nextFloat() * 5) * K;
                g.setColour (C (0xff7a3e1c).withAlpha (0.55f)); g.fillPath (blob (c, rad));
                g.setColour (C (0xff3a1c0c).withAlpha (0.5f)); g.fillPath (blob (c, rad * 0.5f));
                g.setGradientFill (juce::ColourGradient (C (0x707a3a14), c.x, c.y, C (0x007a3a14), c.x, c.y + rad * 7, false));
                g.fillRect (c.x - rad * 0.2f, c.y, rad * 0.4f, rad * 7);
            }
        // pukotine u plastici
        for (int i = 0; i < 5; ++i)
        {
            juce::Point<float> q (rnd.nextFloat() * W, rnd.nextBool() ? rnd.nextFloat() * 20 * K : H - rnd.nextFloat() * 20 * K);
            if (rnd.nextBool()) q = { rnd.nextBool() ? rnd.nextFloat() * 14 * K : W - rnd.nextFloat() * 14 * K, rnd.nextFloat() * H };
            juce::Path crack; crack.startNewSubPath (q);
            float ang = rnd.nextFloat() * 6.28f;
            const int segs = 5 + rnd.nextInt (6);
            for (int s = 0; s < segs; ++s)
            {
                ang += (rnd.nextFloat() - 0.5f) * 1.2f;
                q += juce::Point<float> (std::cos (ang), std::sin (ang)) * (4 + rnd.nextFloat() * 9) * K;
                crack.lineTo (q);
                if (rnd.nextFloat() < 0.25f)   // ogranak
                {
                    juce::Path br; br.startNewSubPath (q);
                    const float a2 = ang + (rnd.nextBool() ? 0.9f : -0.9f);
                    br.lineTo (q + juce::Point<float> (std::cos (a2), std::sin (a2)) * (4 + rnd.nextFloat() * 8) * K);
                    g.setColour (C (0xd0100c08)); g.strokePath (br, juce::PathStrokeType (0.8f));
                }
            }
            g.setColour (C (0x60ffffff)); g.strokePath (crack, juce::PathStrokeType (0.8f), juce::AffineTransform::translation (0.8f, 0.8f));
            g.setColour (C (0xe0100c08)); g.strokePath (crack, juce::PathStrokeType (1.1f));
        }
    }
    // sunčev sjaj gore lijevo i svijetli rubovi (gdje sunce najjače udara)
    if (! glass)
    {
        g.setGradientFill (juce::ColourGradient (C (0x2effffff), W * 0.12f, H * 0.08f, C (0x00ffffff), W * 0.12f + W * 0.7f, H * 0.08f + H * 0.55f, true));
        g.fillAll();
        juce::Path edge; edge.addRoundedRectangle (1.0f + 1.5f * K, 1.0f + 1.5f * K, W - 3 * K, H - 3 * K, corner);
        g.setGradientFill (juce::ColourGradient (C (0x9affffff), 0, 0, C (0x00ffffff), W * 0.55f, H * 0.55f, false));
        g.strokePath (edge, juce::PathStrokeType (2.2f * K));
    }
    else
    {
        // staklo: odsjaj neba i kosa svijetla traka
        g.setGradientFill (juce::ColourGradient (C (0x26ffffff), 0, 0, C (0x00ffffff), W * 0.45f, H * 0.6f, false));
        g.fillAll();
        juce::Path band; band.addQuadrilateral (W * 0.52f, 0, W * 0.66f, 0, W * 0.40f, H, W * 0.26f, H);
        g.setGradientFill (juce::ColourGradient (C (0x14ffffff), 0, 0, C (0x04ffffff), 0, H, false));
        g.fillPath (band);
    }
    // ogrebotine (na staklu sitnije)
    for (int i = 0; i < (glass ? 60 : 140); ++i)
    {
        const float x = rnd.nextFloat() * W, y = rnd.nextFloat() * H;
        const float len = (glass ? 4 + rnd.nextFloat() * 30 : 5 + rnd.nextFloat() * 45) * K, ang = rnd.nextFloat() * 3.14f;
        const float x2 = x + std::cos (ang) * len, y2 = y + std::sin (ang) * len * 0.5f;
        g.setColour (C (0xffe8e4dc).withAlpha ((glass ? 0.10f : 0.16f) + rnd.nextFloat() * 0.22f));
        g.drawLine (x, y, x2, y2, 0.5f + rnd.nextFloat() * 0.7f);
        if (! glass) { g.setColour (C (0x30000000)); g.drawLine (x + 0.7f, y + 0.7f, x2 + 0.7f, y2 + 0.7f, 0.5f); }
    }
    return img;
}

void MainComponent::renderTable()
{
    using C = juce::Colour;
    const int w = juce::jmax (1, getWidth()), h = juce::jmax (1, getHeight());
    tableImage = juce::Image (juce::Image::RGB, w, h, false);
    juce::Graphics g (tableImage);
    const auto sceneImg = sceneImage();
    const bool useRender = sceneImg.isValid();

    // ---- zid: fotografska tekstura opeke, popločana (samo ako nema Blender rendera) ----
    if (! useRender)
    {
        auto tex = brickTexture();
        const float tileH = juce::jmax (120.0f, (float) h * 0.62f);   // ~17 redova cigli po visini prozora
        const float sc = tileH / (float) tex.getHeight();
        const float tileW = (float) tex.getWidth() * sc;
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        for (float y = 0; y < h; y += tileH - 0.5f)
            for (float x = 0; x < w; x += tileW - 0.5f)
                g.drawImageTransformed (tex, juce::AffineTransform::scale (sc).translated (x, y));
        // toplo sunce gore lijevo, tamnije dolje desno
        g.setGradientFill (juce::ColourGradient (C (0x30fff1cf), 0, 0, C (0x00fff1cf), (float) w * 0.6f, (float) h * 0.7f, false));
        g.fillAll();
        g.setGradientFill (juce::ColourGradient (C (0x00000000), (float) w * 0.3f, (float) h * 0.2f, C (0x38000000), (float) w, (float) h, false));
        g.fillAll();
    }

    const auto p = proj();
    const float K = p.K;
    juce::Rectangle<float> door (p.offX - cabMargin * K, p.offY - cabMargin * K, cabW() * K, doorH() * K);
    juce::Rectangle<float> lip (door.getX() - 8 * K, door.getY() - cabLip * K, door.getWidth() + 16 * K, cabLip * K);

    if (useRender)
    {
        // Blender render: zid, ormarić, cijevi i sjene; središte slike = središte vrata
        const float ppm = (float) sceneImg.getWidth() / (cabW() * 1.6f);
        const float sc = K / ppm;
        g.fillAll (juce::Colour (0xff8a4a32));
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        const auto tr = juce::AffineTransform::scale (sc).translated (door.getCentreX() - (float) sceneImg.getWidth() * sc * 0.5f,
                                                                      door.getCentreY() - (float) sceneImg.getHeight() * sc * 0.5f);
        g.drawImageTransformed (sceneImg, tr);
        // kablovi i njihove sjene: pripremi sloj veličine prozora (crta se u paint iznad uređaja)
        cableLayer = juce::Image (juce::Image::ARGB, w, h, true);
        {
            juce::Graphics cg (cableLayer);
            cg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
            cg.drawImageTransformed (overlayImage(), tr);
        }
    }
    else {
    cableLayer = {};
    // ---- oštra sjena ormarića na ciglama (sunce gore lijevo), nazubljen rub od puzavice ----
    {
        juce::Path cs;
        const float dx = 26 * K, dy = 26 * K;
        const float x0 = lip.getRight(), y0 = lip.getY() + dy * 0.5f;
        cs.startNewSubPath (x0 - 4 * K, lip.getY());
        const int steps = 80;
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / steps;
            cs.lineTo (x0 + dx + jag (t, 1.3f) * dx * 0.5f, y0 + (door.getBottom() + dy - y0) * t);
        }
        for (int i = 0; i <= steps; ++i)
        {
            const float t = (float) i / steps;
            cs.lineTo (x0 + dx - (door.getWidth() + 8 * K) * t, door.getBottom() + dy + jag (t, 4.1f) * dy * 0.4f);
        }
        cs.lineTo (door.getX() + dx, door.getBottom());
        cs.closeSubPath();
        castShadow (g, cs, w, h, 0.55f, 3.0f * K);
    }

    // ---- cijevi ispod ormarića ----
    auto pipe = [&g, K] (const juce::Path& path, float thick)
    {
        g.setColour (C (0x70000000)); g.strokePath (path, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (8 * K, 10 * K));
        g.setColour (C (0xff7d7a76)); g.strokePath (path, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (C (0x80ffffff)); g.strokePath (path, juce::PathStrokeType (thick * 0.22f), juce::AffineTransform::translation (-thick * 0.2f, -thick * 0.2f));
        g.setColour (C (0x608a4a1e)); g.strokePath (path, juce::PathStrokeType (thick * 0.3f), juce::AffineTransform::translation (thick * 0.2f, thick * 0.2f));
    };
    {
        const float pt = 14 * K;
        const float gx = door.getX() + door.getWidth() * 0.08f;
        juce::Path a; a.startNewSubPath (gx, door.getBottom());
        a.lineTo (gx, door.getBottom() + pipeH * 0.45f * K);
        a.quadraticTo (gx, door.getBottom() + pipeH * 0.8f * K, gx - 30 * K, door.getBottom() + pipeH * 0.8f * K);
        a.lineTo (-10, door.getBottom() + pipeH * 0.8f * K);
        pipe (a, pt);
        juce::Path b; b.startNewSubPath (door.getX() + door.getWidth() * 0.62f, door.getBottom()); b.lineTo (door.getX() + door.getWidth() * 0.62f, (float) h + 10);
        pipe (b, pt * 0.6f);
        g.setGradientFill (juce::ColourGradient (C (0xffb3b0ab), gx - pt, 0, C (0xff6f6c68), gx + pt, 0, false));
        g.fillRoundedRectangle (gx - pt * 0.9f, door.getBottom(), pt * 1.8f, 12 * K, 3 * K);
    }

    // ---- vrata: istrošeni sivi lim (fotografska tekstura) ----
    {
        auto tex = metalTexture();
        const float sc = door.getHeight() / (float) tex.getHeight() * 0.9f;
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (door.toNearestInt());
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        for (float x = door.getX(); x < door.getRight(); x += (float) tex.getWidth() * sc - 0.5f)
            for (float y = door.getY(); y < door.getBottom(); y += (float) tex.getHeight() * sc - 0.5f)
                g.drawImageTransformed (tex, juce::AffineTransform::scale (sc).translated (x, y));
        // svjetlo gore lijevo, tamnije dolje desno
        g.setGradientFill (juce::ColourGradient (C (0x28fff2d8), door.getX(), door.getY(), C (0x30000000), door.getRight(), door.getBottom(), false));
        g.fillRect (door);
        weathering (g, door, K);
        // rubovi vrata: svijetli lijevi, tamni desni, sjena nadstrešnice
        g.setGradientFill (juce::ColourGradient (C (0x90ffffff), door.getX(), 0, C (0x00ffffff), door.getX() + 6 * K, 0, false));
        g.fillRect (door.withWidth (6 * K));
        g.setGradientFill (juce::ColourGradient (C (0x00000000), door.getRight() - 10 * K, 0, C (0x80000000), door.getRight(), 0, false));
        g.fillRect (door.withLeft (door.getRight() - 10 * K));
        g.setGradientFill (juce::ColourGradient (C (0x90000000), 0, door.getY(), C (0x00000000), 0, door.getY() + 12 * K, false));
        g.fillRect (door.withHeight (12 * K));
        g.setColour (C (0xff4a4744)); g.drawRect (door, 1.4f);
    }
    // ---- nadstrešnica (s hrđom po rubu) ----
    {
        g.setColour (C (0xff6a6764)); g.fillRect (lip.withTop (lip.getBottom() - 5 * K));
        g.setGradientFill (juce::ColourGradient (C (0xffcfcfcc), 0, lip.getY(), C (0xff98968f), 0, lip.getBottom() - 5 * K, false));
        g.fillRect (lip.withBottom (lip.getBottom() - 5 * K));
        juce::Random rnd (5);
        for (int i = 0; i < 40; ++i)
        {
            g.setColour (C (0xff8a4a1e).withAlpha (0.2f + rnd.nextFloat() * 0.4f));
            g.fillEllipse (lip.getX() + rnd.nextFloat() * lip.getWidth(), lip.getBottom() - 6 * K - rnd.nextFloat() * 6 * K, (3 + rnd.nextFloat() * 14) * K, (1.5f + rnd.nextFloat() * 3) * K);
        }
        g.setColour (C (0xccffffff)); g.drawLine (lip.getX(), lip.getY() + 0.8f, lip.getRight(), lip.getY() + 0.8f, 1.5f);
    }
    // ---- šarke lijevo i brava desno, s curenjem hrđe ispod ----
    auto rustDrip = [&g] (float x, float y, float width, float len)
    {
        g.setGradientFill (juce::ColourGradient (C (0xb07a3a14), x, y, C (0x007a3a14), x, y + len, false));
        juce::Path d; d.startNewSubPath (x - width * 0.5f, y); d.lineTo (x + width * 0.5f, y);
        d.quadraticTo (x + width * 0.3f, y + len * 0.6f, x + width * 0.1f, y + len); d.lineTo (x - width * 0.1f, y + len);
        d.quadraticTo (x - width * 0.35f, y + len * 0.5f, x - width * 0.5f, y); d.closeSubPath();
        g.fillPath (d);
    };
    auto screw = [&g, K] (float x, float y)
    {
        g.setColour (C (0xff5e5a56)); g.fillEllipse (x - 3 * K, y - 3 * K, 6 * K, 6 * K);
        g.setColour (C (0xffa08a72)); g.fillEllipse (x - 2.2f * K, y - 2.6f * K, 3 * K, 3 * K);
    };
    for (float fy : { 0.10f, 0.80f })
    {
        juce::Rectangle<float> hp (door.getX() - 6 * K, door.getY() + door.getHeight() * fy, 30 * K, 34 * K);
        rustDrip (hp.getCentreX() + 4 * K, hp.getBottom(), 16 * K, 90 * K);
        g.setColour (C (0x70000000)); g.fillRect (hp.translated (6 * K, 7 * K));
        g.setGradientFill (juce::ColourGradient (C (0xffbdb9b2), hp.getX(), hp.getY(), C (0xff6f6a63), hp.getRight(), hp.getBottom(), false));
        g.fillRect (hp);
        g.setColour (C (0x708a4a1e)); g.fillRect (hp.withTop (hp.getBottom() - 8 * K));
        g.setColour (C (0xff8f8b85)); g.fillRoundedRectangle (hp.getX() - 5 * K, hp.getY() - 1 * K, 8 * K, hp.getHeight() + 2 * K, 3 * K);
        screw (hp.getX() + 18 * K, hp.getY() + 8 * K); screw (hp.getX() + 18 * K, hp.getBottom() - 8 * K);
    }
    {
        // brava u uskom pojasu desno od ekrana
        const float lx = tv.getFront().getRight() + (door.getRight() - tv.getFront().getRight()) * 0.5f - 8 * K;
        juce::Rectangle<float> lk (lx, door.getCentreY() - 22 * K, 16 * K, 44 * K);
        rustDrip (lk.getCentreX(), lk.getBottom(), 12 * K, 120 * K);
        g.setColour (C (0x70000000)); g.fillRoundedRectangle (lk.translated (6 * K, 7 * K), 4 * K);
        g.setGradientFill (juce::ColourGradient (C (0xffcfccc6), lk.getX(), lk.getY(), C (0xff7a766f), lk.getRight(), lk.getBottom(), false));
        g.fillRoundedRectangle (lk, 4 * K);
        screw (lk.getCentreX(), lk.getY() + 6 * K); screw (lk.getCentreX(), lk.getBottom() - 6 * K);
        const auto c = lk.getCentre();
        g.setColour (C (0xff4d4a46)); g.fillEllipse (c.x - 6 * K, c.y - 6 * K, 12 * K, 12 * K);
        g.setColour (C (0xffaaa59c)); g.fillEllipse (c.x - 4.5f * K, c.y - 4.5f * K, 9 * K, 9 * K);
        g.setColour (C (0xff2a2826)); g.fillRect (c.x - 0.8f * K, c.y - 3.5f * K, 1.6f * K, 7 * K);
    }

    } // ! useRender

    // ---- ekran i sampler ugrađeni u panel: hrđa curi ispod, oštra sjena, tamni utor ----
    auto embed = [&g, w, h, K, useRender] (juce::Rectangle<float> r, float corner)
    {
        if (! useRender)   // s Blender renderom sjene su već u slici
        {
            // jaka oštra sjena udesno-dolje (sunce gore lijevo) + meki dodir uz rub
            juce::Path sp; sp.addRoundedRectangle (r.translated (24 * K, 28 * K), corner);
            castShadow (g, sp, w, h, 0.80f, 4.0f * K);
            juce::Path near; near.addRoundedRectangle (r.translated (6 * K, 8 * K).expanded (2 * K), corner);
            castShadow (g, near, w, h, 0.55f, 6.0f * K);
        }
        // debljina uređaja: tamna bočna strana desno i dolje (izlazi iz panela)
        const float d = 9 * K;
        for (int i = 6; i >= 1; --i)
        {
            const float t = (float) i / 6.0f;
            juce::Path side; side.addRoundedRectangle (r.translated (d * t, d * t), corner);
            g.setColour (C (0xff151311).interpolatedWith (C (0xff3a3632), 1.0f - t));
            g.fillPath (side);
        }
        juce::Path rim; rim.addRoundedRectangle (r.expanded (2.0f * K), corner + 2 * K);
        g.setColour (C (0x90000000)); g.strokePath (rim, juce::PathStrokeType (2.0f * K));
    };
    {
        const auto f = tv.getFront();
        embed (f, 46 * f.getWidth() / 1000.0f);
        tv.paintCabinet (g, true);
        {
            auto tg = makeGrime (f, 46 * f.getWidth() / 1000.0f, K, 57, false);
            g.setOpacity (1.0f);
            g.drawImageAt (tg, juce::roundToInt (f.getX()) - 1, juce::roundToInt (f.getY()) - 1);
        }
        // svijetli lijevi i gornji rub ekrana (sunce)
        const float corner = 46 * f.getWidth() / 1000.0f, o = 1.5f * K;
        juce::Path l;
        l.startNewSubPath (f.getX() + o, f.getBottom() - corner);
        l.lineTo (f.getX() + o, f.getY() + corner);
        l.quadraticTo (f.getX() + o, f.getY() + o, f.getX() + corner, f.getY() + o);
        l.lineTo (f.getRight() - corner, f.getY() + o);
        g.setColour (C (0x90ffffff)); g.strokePath (l, juce::PathStrokeType (2.2f * K));
    }
    embed ({ p.offX, p.offY, Face::W * K, Face::H * K }, 14 * K);

    // prljavština preko samplera i ekrana (crta se u paint, iznad njih)
    samplerGrime = makeGrime ({ p.offX, p.offY, Face::W * K, Face::H * K }, 14 * K, K, 31, false);
    {
        const auto f = tv.getFront();
        const float gk = f.getWidth() / 1000.0f;
        tvGlassGrime = makeGrime ({ f.getX() + 95 * gk, f.getY() + 92 * gk, 810 * gk, 470 * gk }, 34 * gk, K, 91, true);
    }
}

// trošenje ormarića: oljuštena boja i hrđa po rubovima, ogrebotine, prljavština i mrlje
void MainComponent::weathering (juce::Graphics& g, juce::Rectangle<float> door, float K)
{
    using C = juce::Colour;
    juce::Random rnd (2025);
    auto blob = [&rnd] (juce::Point<float> c, float r)
    {
        juce::Path p;
        const int n = 18;
        for (int i = 0; i < n; ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * (float) i / (float) n;
            const float rr = r * (0.55f + rnd.nextFloat() * 0.6f);
            const juce::Point<float> q (c.x + std::cos (a) * rr, c.y + std::sin (a) * rr * 0.8f);
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        p.closeSubPath();
        return p;
    };
    // prljavština pri dnu i mrlje
    g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, door.getY() + door.getHeight() * 0.6f, C (0x50241608), 0, door.getBottom(), false));
    g.fillRect (door);
    for (int i = 0; i < 26; ++i)
    {
        const juce::Point<float> c (door.getX() + rnd.nextFloat() * door.getWidth(), door.getY() + rnd.nextFloat() * door.getHeight());
        g.setColour (C (rnd.nextBool() ? 0xff2a1c10 : 0xff5a3a1e).withAlpha (0.06f + rnd.nextFloat() * 0.10f));
        g.fillPath (blob (c, (10 + rnd.nextFloat() * 50) * K));
    }
    // oljuštena boja s hrđom: više po rubovima i u kutovima (zaseban, malo omekšan sloj)
    {
        const auto bounds = door.getSmallestIntegerContainer();
        juce::Image layer (juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
        {
            juce::Graphics lg (layer);
            lg.addTransform (juce::AffineTransform::translation ((float) -bounds.getX(), (float) -bounds.getY()));
            for (int i = 0; i < 45; ++i)
            {
                float x, y;
                const int side = rnd.nextInt (6);
                if (side == 0)      { x = door.getX() + rnd.nextFloat() * 30 * K;          y = door.getY() + rnd.nextFloat() * door.getHeight(); }
                else if (side == 1) { x = door.getRight() - rnd.nextFloat() * 30 * K;      y = door.getY() + rnd.nextFloat() * door.getHeight(); }
                else if (side <= 3) { x = door.getX() + rnd.nextFloat() * door.getWidth(); y = door.getBottom() - rnd.nextFloat() * 30 * K; }
                else if (side == 4) { x = door.getX() + rnd.nextFloat() * door.getWidth(); y = door.getY() + rnd.nextFloat() * 26 * K; }
                else                { x = door.getX() + rnd.nextFloat() * door.getWidth(); y = door.getY() + rnd.nextFloat() * door.getHeight(); }
                const float r = (4.0f + rnd.nextFloat() * (side == 5 ? 6 : 13)) * K;
                for (int k = 0; k < 3; ++k)   // nekoliko preklopljenih mrlja = nepravilan rub
                {
                    const juce::Point<float> c (x + (rnd.nextFloat() - 0.5f) * r, y + (rnd.nextFloat() - 0.5f) * r * 0.7f);
                    lg.setColour (C (0xff7a4a26).withAlpha (0.22f));                 // meki rub hrđe
                    lg.fillPath (blob (c, r * 1.5f));
                    lg.setColour (C (0xffb8b2a6).withAlpha (0.35f));                 // gola kovina oko ruba
                    lg.fillPath (blob (c, r * 1.15f));
                    lg.setColour (C (0xff7a3e1c).withAlpha (0.80f));                 // hrđa
                    lg.fillPath (blob (c, r));
                    lg.setColour (C (0xff2e170a).withAlpha (0.55f));                 // tamna sredina
                    lg.fillPath (blob (c, r * 0.45f));
                }
                lg.setGradientFill (juce::ColourGradient (C (0x806a3416), x, y, C (0x006a3416), x, y + r * 6, false));   // hrđa curi dolje
                lg.fillRect (x - r * 0.25f, y, r * 0.5f, r * (2.5f + rnd.nextFloat() * 4.0f));
            }
        }
        juce::ImageConvolutionKernel kern (5);
        kern.createGaussianBlur (1.1f * juce::jmax (1.0f, K));
        kern.applyToImage (layer, layer, layer.getBounds());
        g.setOpacity (1.0f);   // sloj se crta puno, ne s prozirnošću zadnje boje
        g.drawImageAt (layer, bounds.getX(), bounds.getY());
    }
    // ogrebotine
    for (int i = 0; i < 160; ++i)
    {
        const float x = door.getX() + rnd.nextFloat() * door.getWidth(), y = door.getY() + rnd.nextFloat() * door.getHeight();
        const float len = (6 + rnd.nextFloat() * 70) * K, ang = rnd.nextFloat() * 3.14f;
        const float x2 = x + std::cos (ang) * len, y2 = y + std::sin (ang) * len * 0.6f;
        g.setColour (C (0xffe9e6df).withAlpha (0.18f + rnd.nextFloat() * 0.3f));
        g.drawLine (x, y, x2, y2, 0.6f + rnd.nextFloat() * 0.8f);
        g.setColour (C (0xff1a1410).withAlpha (0.15f));
        g.drawLine (x + 0.8f, y + 0.8f, x2 + 0.8f, y2 + 0.8f, 0.6f);
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    const float physScale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto p = proj();
    const float S = p.K * physScale;

    if (faceDirty || ! faceImage.isValid() || std::abs (S - faceImageScale) > 0.001f)
    {
        const int iw = juce::roundToInt (Face::W * S), ih = juce::roundToInt (Face::H * S);
        if (! faceImage.isValid() || faceImage.getWidth() != iw || faceImage.getHeight() != ih)
            faceImage = juce::Image (juce::Image::ARGB, iw, ih, true);
        else faceImage.clear (faceImage.getBounds());
        {
            juce::Graphics fg (faceImage);
            fg.addTransform (juce::AffineTransform::scale (S));
            face.setRenderScale (S);
            face.paint (fg, fs);
        }
        faceImageScale = S;
        faceDirty = false;
    }
    if (! tableImage.isValid() || tableImage.getWidth() != getWidth() || tableImage.getHeight() != getHeight()) renderTable();
    g.drawImageAt (tableImage, 0, 0);
    if (g.clipRegionIntersects (tv.getArea()))
    {
        tv.paintScreen (g, tvState());
        // prašina i ogrebotine na staklu
        const auto f = tv.getFront();
        const float gk = f.getWidth() / 1000.0f;
        g.setOpacity (1.0f);
        g.drawImageAt (tvGlassGrime, juce::roundToInt (f.getX() + 95 * gk) - 1, juce::roundToInt (f.getY() + 92 * gk) - 1);
    }
    g.setOpacity (1.0f);
    g.drawImageTransformed (faceImage, juce::AffineTransform::scale (1.0f / physScale).translated (p.offX, p.offY));
    g.drawImageAt (samplerGrime, juce::roundToInt (p.offX) - 1, juce::roundToInt (p.offY) - 1);   // prljavština, ogrebotine, hrđa, sjaj
    if (cableLayer.isValid()) g.drawImageAt (cableLayer, 0, 0);   // kablovi preko svega (Blender)
    if (g.clipRegionIntersects (fileMenuArea().expanded (400, 0).withX (0))) paintFileMenu (g);   // FILE iznad kablova
    // svijetli lijevi i gornji rub samplera (sunce gore lijevo)
    {
        const auto r = juce::Rectangle<float> (p.offX, p.offY, Face::W * p.K, Face::H * p.K);
        const float corner = 14 * p.K, o = 1.2f * p.K;
        juce::Path l;
        l.startNewSubPath (r.getX() + o, r.getBottom() - corner);
        l.lineTo (r.getX() + o, r.getY() + corner);
        l.quadraticTo (r.getX() + o, r.getY() + o, r.getX() + corner, r.getY() + o);
        l.lineTo (r.getRight() - corner, r.getY() + o);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xb0ffffff), r.getX(), r.getY(), juce::Colour (0x20ffffff), r.getX(), r.getBottom(), false));
        g.strokePath (l, juce::PathStrokeType (2.0f * p.K));
    }
}

// =========================================================================================
// televizor
TvState MainComponent::tvState()
{
    TvState t;
    t.power = tvPower;
    t.channel = tvChannel;
    const int slot = slotOf (cur);
    t.sample = samples[(size_t) slot];
    t.padName = "PAD " + slotName (slot) + (t.sample != nullptr ? "  " + t.sample->name.substring (0, 22) : juce::String());
    if (t.sample != nullptr)
    {
        const auto& c = cfg[(size_t) slot];
        t.markStart = c.markStart; t.markEnd = c.markEnd; t.markOn = c.markOn;
        if (engine.isPlaying (slot)) t.playPos = engine.position (slot);
        t.info = juce::String (t.sample->length() / t.sample->sampleRate, 2) + " s   " + qualityName (t.sample->quality)
               + (t.sample->isStereo() ? "   STEREO" : "   MONO") + "   BPM " + fmtBpm (curBpm())
               + (c.loop ? "   LOOP" : "") + (c.gate ? "   GATE" : "") + (c.reverse ? "   REVERSE" : "")
               + "   VOL " + juce::String (juce::roundToInt (c.vol * 99))
               + (c.muteGroup > 0 ? "   MG " + juce::String (c.muteGroup) : juce::String())
               + (c.fx != Fx::None ? "   FX " + juce::String (juce::StringArray { "", "PITCH", "TIME", "DELAY", "FILTER 1", "FILTER 2", "RING MOD" }[(int) c.fx]) : juce::String());
    }
    t.len = editLen(); t.page = seqPage;
    t.curStep = engine.seqPlayingPattern() == editPat ? engine.seqCurrentStep() : -1;
    t.editPat = editPat; t.playPat = engine.seqPlayingPattern(); t.queuedPat = engine.seqQueuedPattern();
    t.songMode = songMode; t.songPos = engine.songPosition();
    t.dragFrom = songDragFrom; t.dragOver = songDragOver;
    for (int i = 0; i < 32; ++i) t.song[(size_t) i] = engine.songGetSlot (i);
    for (int p = 0; p < 8; ++p) { t.patLen[(size_t) p] = engine.seqLength (p); t.patHas[(size_t) p] = engine.seqPatternHasSteps (p); }
    t.playing = engine.seqIsPlaying(); t.rec = seqRec; t.bpm = seqBpm;
    t.bank = (char) ('A' + bank); t.curRow = cur;
    for (int r = 0; r < 8; ++r)
    {
        const auto& sm = samples[(size_t) slotOf (r)];
        t.rowHas[(size_t) r] = sm != nullptr;
        t.rowNames[(size_t) r] = sm != nullptr ? sm->name : juce::String ("-");
    }
    const int b = bank;
    const int ep = editPat;
    t.getStep = [this, b, ep] (int row, int step)
    {
        const int sl = b * padsPerBank + row;
        return engine.seqGetStep (ep, sl, step) ? engine.seqGetVelocity (ep, sl, step) : -1;
    };
    if (nowMs() < tvOsdUntil) { t.osd = tvOsd; t.osdLevel = tvOsdLevel; }
    return t;
}

void MainComponent::tvOsdShow (const juce::String& t, float level)
{
    tvOsd = t; tvOsdLevel = level; tvOsdUntil = nowMs() + 1800;
}

void MainComponent::seqTogglePlay()
{
    if (! power) return;
    syncSeqSlots();
    engine.seqSetBpm (seqBpm);
    engine.setSongMode (songMode);
    if (! engine.seqIsPlaying() && ! songMode) engine.seqSelectPattern (editPat);
    engine.seqPlay (! engine.seqIsPlaying());
    seqFollow = true;
}

// ---------------- izvoz pjesme / patterna u WAV ili MP3 ----------------
namespace
{
/** Izrada zvuka izvan stvarnog vremena u vlastitom primjerku audio jezgre (s trakom napretka). */
struct ExportJob : public juce::ThreadWithProgressWindow
{
    ExportJob (std::unique_ptr<Engine> e, ExportSettings s, juce::int64 seqSamples, juce::int64 tailSamples)
        : juce::ThreadWithProgressWindow ("RK-717 - Export", true, true), eng (std::move (e)), es (std::move (s)),
          seqLen (seqSamples), tailLen (tailSamples) {}

    void run() override
    {
        const juce::int64 total = seqLen + tailLen;
        if (total <= 0 || total > (juce::int64) es.sampleRate * 60 * 60) { error = "Duljina izvoza nije ispravna."; return; }
        juce::AudioBuffer<float> out (2, (int) total);
        std::vector<float> zi (512, 0.0f);
        setStatusMessage (juce::String (juce::CharPointer_UTF8 ("Izrada zvuka…")));
        juce::int64 pos = 0;
        bool stopped = false;
        while (pos < total)
        {
            if (threadShouldExit()) { error = "cancel"; return; }
            if (! stopped && pos >= seqLen) { eng->seqPlay (false); stopped = true; }   // na kraju samo rep
            int n = (int) juce::jmin ((juce::int64) 512, total - pos);
            if (! stopped) n = (int) juce::jmin ((juce::int64) n, seqLen - pos);
            eng->processBlock (zi.data(), zi.data(), out.getWritePointer (0, (int) pos), out.getWritePointer (1, (int) pos), n);
            pos += n;
            setProgress (0.85 * (double) pos / (double) total);
        }
        if (es.mono)
        {
            out.addFrom (0, 0, out, 1, 0, out.getNumSamples());
            out.applyGain (0, 0, out.getNumSamples(), 0.5f);
            out.setSize (1, out.getNumSamples(), true);
        }
        if (es.normalize)
        {
            const float pk = out.getMagnitude (0, out.getNumSamples());
            if (pk > 1e-6f) out.applyGain (0.966f / pk);   // -0.3 dB
        }
        setStatusMessage (es.mp3 ? "MP3..." : "WAV...");
        setProgress (0.9);
        es.file.getParentDirectory().createDirectory();
        if (es.mp3)
        {
            juce::String err;
            if (! Mp3Writer::write (es.file, out, es.sampleRate, es.mp3Kbps, es.title, es.artist, err)) error = err;
        }
        else if (! writeWav (es.file, out, es.sampleRate, es.wavBits))
            error = juce::String (juce::CharPointer_UTF8 ("WAV datoteka se ne može zapisati."));
        seconds = (double) total / es.sampleRate;
        setProgress (1.0);
    }

    void threadComplete (bool cancelled) override
    {
        if (cancelled || error == "cancel")
            es.file.deleteFile();
        else if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "RK-717", juce::String (juce::CharPointer_UTF8 ("Izvoz nije uspio: ")) + error);
        else
        {
            const auto f = es.file;
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::InfoIcon, "RK-717",
                juce::String (juce::CharPointer_UTF8 ("Izvezeno: ")) + f.getFileName() + "\n" + juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2)
                    + "   " + juce::String (f.getSize() / 1048576.0, 1) + " MB",
                juce::String (juce::CharPointer_UTF8 ("Prikaži u mapi")), "OK", nullptr,
                juce::ModalCallbackFunction::create ([f] (int r) { if (r == 1) f.revealToUser(); }));
        }
        juce::MessageManager::callAsync ([this] { delete this; });
    }

    std::unique_ptr<Engine> eng;
    ExportSettings es;
    juce::int64 seqLen, tailLen;
    juce::String error;
    double seconds = 0;
};
} // namespace

void MainComponent::showExport()
{
    bool songHas = false;
    for (int i = 0; i < 32; ++i) songHas = songHas || engine.songGetSlot (i) >= 0;
    ExportSettings d = lastExport;
    d.wholeSong = songHas && (lastExport.file == juce::File() ? songMode || songHas : lastExport.wholeSong);
    if (d.file == juce::File())
    {
        auto dir = dataDir().getChildFile ("Export");
        d.file = dir.getChildFile (projectName() + ".wav");
        d.title = projectName();
    }
    else d.file = d.file.getParentDirectory().getChildFile (projectName() + (d.mp3 ? ".mp3" : ".wav"));

    // trajanje: zbroj patterna u pjesmi (ili jedan pattern) × ponavljanja + rep
    auto steps = [this] (bool whole)
    {
        int st = 0;
        if (whole) { for (int i = 0; i < 32; ++i) if (engine.songGetSlot (i) >= 0) st += engine.seqLength (engine.songGetSlot (i)); }
        else st = engine.seqLength (editPat);
        return st;
    };
    auto lengthSec = [this, steps] (const ExportSettings& es)
    {
        return steps (es.wholeSong) * 60.0 / seqBpm / 4.0 * es.repeats + es.tailSec;
    };
    showExportDialog (d, Mp3Writer::isAvailable(), editPat, songHas, lengthSec, [this, steps] (const ExportSettings& es)
    {
        lastExport = es;
        saveSettingsSoon();
        const int st = steps (es.wholeSong);
        if (st <= 0) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "RK-717", juce::String (juce::CharPointer_UTF8 ("Nema ništa za izvoz."))); return; }
        // kopija stanja u zaseban primjerak audio jezgre na odabranoj frekvenciji
        auto off = std::make_unique<Engine>();
        off->prepare (es.sampleRate, 512);
        off->setVolume (volume * volume * 1.4f);
        for (int s = 0; s < numSlots; ++s)
        {
            off->setSlotFx (s, cfg[(size_t) s].fx, cfg[(size_t) s].fxCtl);
            off->setSlotGain (s, padGain (cfg[(size_t) s].vol));
            off->setSlotMuteGroup (s, cfg[(size_t) s].muteGroup);
        }
        off->setSeqSlots (makeSeqSlots());
        for (int p = 0; p < 8; ++p)
        {
            off->seqSetLength (p, engine.seqLength (p));
            for (int s = 0; s < numSlots; ++s)
            {
                off->seqSlotFromHex (p, s, engine.seqSlotToHex (p, s));
                off->seqVelFromHex (p, s, engine.seqVelToHex (p, s));
            }
        }
        for (int i = 0; i < 32; ++i) off->songSetSlot (i, engine.songGetSlot (i));
        off->seqSetBpm (seqBpm);
        off->setSongMode (es.wholeSong);
        if (! es.wholeSong) off->seqSelectPattern (editPat);
        off->seqPlay (true);
        const double spb = es.sampleRate * 60.0 / seqBpm / 4.0;
        const auto seqSamples = (juce::int64) std::llround (st * spb * es.repeats);
        const auto tailSamples = (juce::int64) std::llround (es.tailSec * es.sampleRate);
        (new ExportJob (std::move (off), es, seqSamples, tailSamples))->launchThread();
    });
}

void MainComponent::selectPattern (int pat)
{
    editPat = juce::jlimit (0, 7, pat);
    seqPage = 0;
    seqFollow = true;
    if (! songMode) engine.seqSelectPattern (editPat);   // dok svira: mijenja se na kraju patterna
    flash ("P" + juce::String (editPat + 1), 900);
    saveSoon();
}

// lijevi klik na mjesto u pjesmi: izbor patterna P1–P8 (kao u Rezalici)
void MainComponent::showSongSlotMenu (int i)
{
    juce::PopupMenu m;
    m.addSectionHeader ("Song " + juce::String (i + 1).paddedLeft ('0', 2));
    for (int p = 0; p < 8; ++p)
        m.addColouredItem (p + 1, "Pattern " + juce::String (p + 1) + ":   P" + juce::String (p + 1) + "   (" + juce::String (engine.seqLength (p)) + " steps)"
                                    + (engine.seqPatternHasSteps (p) ? juce::String() : juce::String ("   - prazan")),
                           Tv::patternColour (p), true, engine.songGetSlot (i) == p);
    m.addSeparator();
    m.addItem (100, "Empty", true, engine.songGetSlot (i) < 0);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, i] (int r)
    {
        if (r >= 1 && r <= 8) engine.songSetSlot (i, r - 1);
        else if (r == 100) engine.songSetSlot (i, -1);
        else return;
        saveSoon();
        repaint (tv.getArea());
    });
}

std::array<SeqSlot, numSlots> MainComponent::makeSeqSlots() const
{
    std::array<SeqSlot, numSlots> a;
    for (int s = 0; s < numSlots; ++s)
    {
        auto& x = a[(size_t) s];
        x.smp = samples[(size_t) s];
        const auto& c = cfg[(size_t) s];
        if (c.markOn && c.markStart >= 0 && c.markEnd > c.markStart) { x.opts.start = c.markStart; x.opts.end = c.markEnd; }
        x.opts.loop = c.loop; x.opts.reverse = c.reverse;
        x.gated = c.gate;   // GATE: jedan korak; LOOP: vrti se dok ga ne zaustavi idući udarac / STOP
    }
    return a;
}

void MainComponent::syncSeqSlots()
{
    engine.setSeqSlots (makeSeqSlots());
}

bool MainComponent::handleTv (const juce::MouseEvent& e)
{
    if (! tv.getArea().contains (e.getPosition())) return false;
    int a = -1, b = -1;
    const auto hit = tv.hitTest (e.position, tvChannel, songMode, a, b);
    if (hit == TvHit::None) return tv.getFront().contains (e.position);
    if (hit == TvHit::Power || hit == TvHit::Standby) { tvPower = ! tvPower; saveSettingsSoon(); repaint (tv.getArea()); return true; }
    if (! tvPower) return true;
    switch (hit)
    {
        case TvHit::ChUp: case TvHit::ChDown: case TvHit::Menu:
            tvChannel = 1 - tvChannel;
            tvOsdShow (tvChannel == 0 ? "CH 01  WAVE" : "CH 02  SEQ");
            saveSoon(); break;
        case TvHit::VolDown: case TvHit::VolUp:
            volume = juce::jlimit (0.0f, 1.0f, volume + (hit == TvHit::VolUp ? 0.05f : -0.05f));
            engine.setVolume (volume * volume * 1.4f);
            tvOsdShow ("MASTER VOL", volume);
            saveSoon(); break;
        case TvHit::SeqPlay: if (engine.seqIsPlaying()) stopEverything(); else seqTogglePlay(); break;
        case TvHit::SeqRec: seqRec = ! seqRec; break;
        case TvHit::SeqClear:
            if (songMode)
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
                    juce::String (juce::CharPointer_UTF8 ("Obrisati cijelu pjesmu (svih 32 mjesta)?")),
                    juce::String (juce::CharPointer_UTF8 ("Obriši")), "Odustani", nullptr,
                    juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) { for (int i = 0; i < 32; ++i) engine.songSetSlot (i, -1); saveSoon(); } }));
            else
                juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "RK-717",
                    juce::String (juce::CharPointer_UTF8 ("Obrisati korake banke ")) + juce::String::charToString ((juce::juce_wchar) ('A' + bank))
                        + " u patternu P" + juce::String (editPat + 1) + "?",
                    juce::String (juce::CharPointer_UTF8 ("Obriši")), "Odustani", nullptr,
                    juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) { for (int p = 0; p < 8; ++p) engine.seqClearSlot (editPat, slotOf (p)); saveSoon(); } }));
            break;
        case TvHit::SeqLen:
        {
            const int len = editLen() >= 128 ? 16 : editLen() * 2;
            engine.seqSetLength (editPat, len);
            seqPage = juce::jmin (seqPage, len / 16 - 1);
            saveSoon(); break;
        }
        case TvHit::SongSlot:
            if (a >= 0 && a < 32)
            {
                if (e.mods.isPopupMenu()) { engine.songSetSlot (a, -1); saveSoon(); }
                else if (e.mods.isCommandDown())
                {
                    // Ctrl + lijevi klik na popunjeno mjesto: povuci na drugo mjesto za kopiju
                    if (engine.songGetSlot (a) >= 0) { songDragFrom = a; songDragOver = a; setMouseCursor (juce::MouseCursor::CopyingCursor); }
                }
                else showSongSlotMenu (a);
            }
            break;
        case TvHit::SeqBpmDown: case TvHit::SeqBpmUp:
            setCurBpm (seqBpm + (hit == TvHit::SeqBpmUp ? 1.0 : -1.0) * (e.mods.isShiftDown() ? 0.1 : 1.0));
            break;
        case TvHit::SeqPagePrev: seqPage = juce::jmax (0, seqPage - 1); seqFollow = false; break;
        case TvHit::SeqPageNext: seqPage = juce::jmin (editLen() / 16 - 1, seqPage + 1); seqFollow = false; break;
        case TvHit::SeqPage: if (a >= 0 && a < editLen() / 16) { seqPage = a; seqFollow = false; } break;
        case TvHit::SeqCell:
        {
            const int slot = slotOf (a), step = seqPage * 16 + b;
            // klikovi: puna jačina → tiše → još tiše → najtiše → briše (desni klik briše odmah)
            if (step < editLen())
            {
                const bool on = engine.seqGetStep (editPat, slot, step);
                const int lvl = engine.seqGetVelocity (editPat, slot, step);
                if (e.mods.isPopupMenu()) engine.seqSetStep (editPat, slot, step, false);
                else if (! on) { engine.seqSetStep (editPat, slot, step, true); engine.seqSetVelocity (editPat, slot, step, 0); }
                else if (lvl < 3) engine.seqSetVelocity (editPat, slot, step, lvl + 1);
                else { engine.seqSetStep (editPat, slot, step, false); engine.seqSetVelocity (editPat, slot, step, 0); }
            }
            cur = a;
            saveSoon(); break;
        }
        case TvHit::SeqRow:
            if (power) { padDown (a); padUp (a); }
            break;
        default: break;
    }
    repaint (tv.getArea());
    return true;
}
} // namespace rk
