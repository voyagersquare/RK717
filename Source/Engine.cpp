#include "Engine.h"
#include <cmath>

namespace rk
{
static constexpr double twoPi = juce::MathConstants<double>::twoPi;

int qualityFactor (Quality q) { const int f[] { 1, 2, 4, 8 }; return f[(int) q]; }
double qualityTimeFactor (Quality q) { const double f[] { 1.0, 65.0 / 32.0, 130.0 / 32.0, 260.0 / 32.0 }; return f[(int) q]; }
int qualityBits (Quality q)   { const int b[] { 16, 16, 12, 8 }; return b[(int) q]; }
juce::String qualityName (Quality q) { const char* n[] { "HI-FI", "STANDARD", "LO-FI 1", "LO-FI 2" }; return n[(int) q]; }

double SampleData::cost() const
{
    return (double) length() / sampleRate * (isStereo() ? 2.0 : 1.0) / qualityTimeFactor (quality);
}

// 4-polni niskopropusni filtar (2× RBJ biquad) prije decimacije
static void lowpass (float* x, int n, double fc, double sr)
{
    const double w = twoPi * fc / sr, cs = std::cos (w), al = std::sin (w) / (2.0 * 0.7071);
    const double b0 = (1 - cs) / 2, b1 = 1 - cs, b2 = b0, a0 = 1 + al, a1 = -2 * cs, a2 = 1 - al;
    for (int pass = 0; pass < 2; ++pass)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (int i = 0; i < n; ++i)
        {
            const double v = (b0 * x[i] + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
            x2 = x1; x1 = x[i]; y2 = y1; y1 = v; x[i] = (float) v;
        }
    }
}

static void degrade (float* x, int n, Quality q, double sr)
{
    const int f = qualityFactor (q);
    if (f > 1)
    {
        lowpass (x, n, sr / (2.0 * f) * 0.9, sr);
        for (int i = 0; i < n; i += f)
            for (int j = 1; j < f && i + j < n; ++j) x[i + j] = x[i];
    }
    const double qn = std::pow (2.0, qualityBits (q) - 1);
    for (int i = 0; i < n; ++i)
        x[i] = (float) (std::round (juce::jlimit (-1.0, 1.0, (double) x[i]) * qn) / qn);
}

SampleData::Ptr makeSample (const juce::AudioBuffer<float>& src, double sr, Quality q, bool stereo, const juce::String& name)
{
    SampleData::Ptr s = new SampleData();
    const int n = src.getNumSamples();
    const bool srcStereo = src.getNumChannels() > 1;
    stereo = stereo && srcStereo;
    s->buffer.setSize (stereo ? 2 : 1, n);
    if (stereo)
    {
        s->buffer.copyFrom (0, 0, src, 0, 0, n);
        s->buffer.copyFrom (1, 0, src, 1, 0, n);
    }
    else
    {
        s->buffer.copyFrom (0, 0, src, 0, 0, n);
        if (srcStereo)
        {
            s->buffer.addFrom (0, 0, src, 1, 0, n);
            s->buffer.applyGain (0.5f);
        }
    }
    for (int c = 0; c < s->buffer.getNumChannels(); ++c)
        degrade (s->buffer.getWritePointer (c), n, q, sr);
    s->sampleRate = sr;
    s->quality = q;
    s->name = name;
    return s;
}

double guessBpm (int length, double sr)
{
    const double sec = length / sr;
    if (sec < 0.3) return 0;
    for (int beats = 1; beats <= 256; beats *= 2)
    {
        const double b = 60.0 * beats / sec;
        if (b >= 80 && b < 160) return std::round (b * 10) / 10;
    }
    return 0;
}

// ------------------------------------------------------------------------------------------
Engine::Engine()
{
    for (auto& p : playing) p.store (false);
    for (auto& t : slotFxType) t.store (0);
    for (auto& c : slotFxCtl) c.store (0.5f);
    for (auto& g : slotGain) g.store (1.0f);
    for (auto& g : slotGroup) g.store (0);
    slotGainS.fill (1.0);
    for (auto& p : seqBits) for (auto& b : p) { b[0].store (0); b[1].store (0); }
    for (auto& p : seqVel) for (auto& b : p) for (auto& w : b) w.store (0);
    for (auto& l : patLen) l.store (16);
    for (auto& x : song) x.store (-1);
    for (auto& k : seqSkip) k.store (-1);
    for (auto& p : positions) p.store (0);
    devRingL.resize (ringSize); devRingR.resize (ringSize);
    pcRingL.resize (ringSize);  pcRingR.resize (ringSize);
    prepare (44100.0, 512);

    loopback.onAudio = [this] (const float* l, const float* r, int n)
    {
        float pk = 0;
        for (int i = 0; i < n; ++i) pk = juce::jmax (pk, std::abs (l[i]), std::abs (r[i]));
        if (pcInput.load())
        {
            float old = peak.load();
            while (pk > old && ! peak.compare_exchange_weak (old, pk)) {}
        }
        if (recording.load() && recFromPc.load())
            writeRec (l, r, n, pcFifo, pcRingL, pcRingR);
    };
}

Engine::~Engine() { loopback.stop(); }

void Engine::prepare (double sr, int maxBlock)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    sampleRate.store (sr);
    maxBlock = juce::jmax (maxBlock, 4096);
    for (auto* v : { &tmpL, &tmpR, &inL, &inR, &zero, &vL, &vR, &sL, &sR }) v->assign ((size_t) maxBlock, 0);
    for (auto& f : slotFx) f.prepare (sr);
    srcFx.prepare (sr);
}

void Engine::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    prepare (d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples());
}

void Engine::audioDeviceStopped() {}

// ---------------- naredbe ----------------
void Engine::startVoiceLocked (int slot, const SampleData::Ptr& s, PlayOptions o)
{
    if (s == nullptr || s->length() < 2) return;
    const int len = s->length();
    const int start = juce::jlimit (0, len - 1, o.start);
    const int end = juce::jlimit (start + 1, len, o.end < 0 ? len : o.end);
    if (slot < numSlots && slotGroup[(size_t) slot].load() > 0)
    {
        // Mute Group: pad utiša druge padove iz iste grupe
        const int grp = slotGroup[(size_t) slot].load();
        for (int i = 0; i < numSlots; ++i)
            if (i != slot && voices[(size_t) i].active && slotGroup[(size_t) i].load() == grp) voices[(size_t) i].release = true;
    }
    if (slot < numSlots)
    {
        // najviše 4 glasa: ako ih već svira 4, najstariji se utiša (kao na SP-202)
        for (;;)
        {
            int count = 0, oldest = -1;
            for (int i = 0; i < numSlots; ++i)
            {
                const auto& o2 = voices[(size_t) i];
                if (i == slot || ! o2.active || o2.release) continue;
                ++count;
                if (oldest < 0 || o2.order < voices[(size_t) oldest].order) oldest = i;
            }
            if (count < maxPolyphony || oldest < 0) break;
            voices[(size_t) oldest].release = true;
        }
    }
    auto& v = voices[(size_t) slot];
    v.order = ++voiceCounter;
    v.smp = s;
    v.start = start; v.end = end; v.loop = o.loop; v.reverse = o.reverse;
    v.tl = o.reverse ? end - 1 : start;
    v.aStart = v.bStart = v.tl;
    v.grainPhase = 0;
    v.env = 0; v.release = false; v.active = true;
    v.stopAfter = -1;
    v.vel = 1.0f;
    v.step = s->sampleRate / sampleRate.load();
    v.timeRatio = slotFxType[(size_t) slot].load() == (int) Fx::Time ? std::pow (2.0, (slotFxCtl[(size_t) slot].load() - 0.5) * 2.0) : 1.0;
    playing[(size_t) slot].store (true);
    positions[(size_t) slot].store (v.tl);
}

void Engine::play (int slot, SampleData::Ptr s, PlayOptions o)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    startVoiceLocked (slot, s, o);
}

// ---------------- step sekvencer ----------------
void Engine::setSeqSlots (const std::array<SeqSlot, numSlots>& slots)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    seqSlots = slots;
}

void Engine::seqSetStep (int pat, int slot, int step, bool on)
{
    if (pat < 0 || pat >= numPatterns || slot < 0 || slot >= numSlots || step < 0 || step >= maxSeqSteps) return;
    const juce::uint64 bit = (juce::uint64) 1 << (step & 63);
    auto& w = seqBits[(size_t) pat][(size_t) slot][(size_t) (step >> 6)];
    if (on) w.fetch_or (bit); else w.fetch_and (~bit);
}

bool Engine::seqGetStep (int pat, int slot, int step) const
{
    if (pat < 0 || pat >= numPatterns || slot < 0 || slot >= numSlots || step < 0 || step >= maxSeqSteps) return false;
    return (seqBits[(size_t) pat][(size_t) slot][(size_t) (step >> 6)].load() >> (step & 63)) & 1;
}

bool Engine::seqPatternHasSteps (int pat) const
{
    for (int s = 0; s < numSlots; ++s)
        if (seqBits[(size_t) pat][(size_t) s][0].load() != 0 || seqBits[(size_t) pat][(size_t) s][1].load() != 0) return true;
    return false;
}

void Engine::seqClearSlot (int pat, int slot)
{
    seqBits[(size_t) pat][(size_t) slot][0].store (0); seqBits[(size_t) pat][(size_t) slot][1].store (0);
    for (auto& w : seqVel[(size_t) pat][(size_t) slot]) w.store (0);
}

void Engine::seqSetVelocity (int pat, int slot, int step, int level)
{
    if (pat < 0 || pat >= numPatterns || slot < 0 || slot >= numSlots || step < 0 || step >= maxSeqSteps) return;
    level = juce::jlimit (0, 3, level);
    const juce::uint64 bit = (juce::uint64) 1 << (step & 63);
    auto& v = seqVel[(size_t) pat][(size_t) slot];
    const size_t w = (size_t) (step >> 6);
    if (level & 1) v[w].fetch_or (bit); else v[w].fetch_and (~bit);           // niži bit
    if (level & 2) v[w + 2].fetch_or (bit); else v[w + 2].fetch_and (~bit);   // viši bit
}

int Engine::seqGetVelocity (int pat, int slot, int step) const
{
    if (pat < 0 || pat >= numPatterns || slot < 0 || slot >= numSlots || step < 0 || step >= maxSeqSteps) return 0;
    const auto& v = seqVel[(size_t) pat][(size_t) slot];
    const size_t w = (size_t) (step >> 6);
    const int b = step & 63;
    return (int) ((v[w].load() >> b) & 1) | (int) (((v[w + 2].load() >> b) & 1) << 1);
}

juce::String Engine::seqVelToHex (int pat, int slot) const
{
    juce::String h;
    for (const auto& w : seqVel[(size_t) pat][(size_t) slot]) h << juce::String::toHexString ((juce::int64) w.load()).paddedLeft ('0', 16);
    return h;
}

void Engine::seqVelFromHex (int pat, int slot, const juce::String& hex)
{
    if (hex.length() != 64) return;
    for (int i = 0; i < 4; ++i) seqVel[(size_t) pat][(size_t) slot][(size_t) i].store ((juce::uint64) hex.substring (i * 16, i * 16 + 16).getHexValue64());
}
void Engine::seqClearPattern (int pat) { for (int s = 0; s < numSlots; ++s) seqClearSlot (pat, s); }

void Engine::seqClearAll()
{
    for (int p = 0; p < numPatterns; ++p) { seqClearPattern (p); patLen[(size_t) p].store (16); }
    for (auto& x : song) x.store (-1);
}

void Engine::seqSelectPattern (int pat)
{
    pat = juce::jlimit (0, numPatterns - 1, pat);
    if (seqRunning.load() && ! songMode.load()) queuedPat.store (pat);  // mijenja se na kraju patterna
    else { playPat.store (pat); queuedPat.store (-1); }
}

int Engine::nextSongSlot (int from) const
{
    // sljedeće popunjeno mjesto u pjesmi (pjesma se vrti ukrug); -1 ako je pjesma prazna
    for (int k = 0; k < songLen; ++k)
    {
        const int i = (from + k) % songLen;
        if (song[(size_t) i].load() >= 0) return i;
    }
    return -1;
}

void Engine::seqPlay (bool on)
{
    if (on) seqRestart.store (true);
    seqRunning.store (on);
    if (! on) queuedPat.store (-1);
}

void Engine::seqRecordHit (int slot)
{
    if (! seqRunning.load()) return;
    const int pat = playPat.load();
    const int len = patLen[(size_t) pat].load();
    const int cur = seqCur.load();
    const bool next = seqFrac.load() >= 0.5f;
    const int step = next ? (cur + 1) % len : cur;
    seqSetStep (pat, slot, step, true);
    seqSetVelocity (pat, slot, step, 0);   // snimljeni udarac: puna jačina
    if (next) seqSkip[(size_t) slot].store (step); // udarac je već odsviran
}

juce::String Engine::seqSlotToHex (int pat, int slot) const
{
    const auto& b = seqBits[(size_t) pat][(size_t) slot];
    return juce::String::toHexString ((juce::int64) b[0].load()).paddedLeft ('0', 16)
         + juce::String::toHexString ((juce::int64) b[1].load()).paddedLeft ('0', 16);
}

void Engine::seqSlotFromHex (int pat, int slot, const juce::String& hex)
{
    if (hex.length() != 32) return;
    seqBits[(size_t) pat][(size_t) slot][0].store ((juce::uint64) hex.substring (0, 16).getHexValue64());
    seqBits[(size_t) pat][(size_t) slot][1].store ((juce::uint64) hex.substring (16).getHexValue64());
}

void Engine::seqTick()
{
    // početak patterna: pjesma ide na sljedeće mjesto, ili se uključuje pattern koji čeka
    if (seqNext == 0)
    {
        if (songMode.load())
        {
            const int i = nextSongSlot (seqFirst ? 0 : songPos.load() + 1);
            if (i >= 0) { songPos.store (i); playPat.store (song[(size_t) i].load()); }
        }
        else if (queuedPat.load() >= 0) { playPat.store (queuedPat.load()); queuedPat.store (-1); }
        seqFirst = false;
    }
    const int pat = playPat.load();
    const int len = patLen[(size_t) pat].load();
    const int step = seqNext % len;
    const double spb = sampleRate.load() * 60.0 / juce::jlimit (20.0, 400.0, seqBpm.load()) / 4.0; // šesnaestinke
    const bool silentSong = songMode.load() && nextSongSlot (0) < 0;  // prazna pjesma ne svira ništa
    for (int s = 0; s < numSlots && ! silentSong; ++s)
    {
        if (! seqGetStep (pat, s, step)) continue;
        if (seqSkip[(size_t) s].load() == step) { seqSkip[(size_t) s].store (-1); continue; }
        const auto& ss = seqSlots[(size_t) s];
        if (ss.smp == nullptr) continue;
        startVoiceLocked (s, ss.smp, ss.opts);
        voices[(size_t) s].vel = velocityGain (seqGetVelocity (pat, s, step));
        if (ss.gated) voices[(size_t) s].stopAfter = (int) spb;
    }
    seqCur.store (step);
    seqNext = (step + 1) % len;
    seqCountdown += spb;
}

void Engine::stop (int slot)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    if (voices[(size_t) slot].active) voices[(size_t) slot].release = true;
}

void Engine::stopAll()
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    for (auto& v : voices) if (v.active) v.release = true;
}

void Engine::setLoop (int slot, bool loop)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    voices[(size_t) slot].loop = loop;
}

void Engine::removeSample (const SampleData* s)
{
    const juce::SpinLock::ScopedLockType sl (voiceLock);
    for (size_t i = 0; i < voices.size(); ++i)
        if (voices[i].smp.get() == s) { voices[i].active = false; voices[i].smp = nullptr; playing[i].store (false); }
}


bool Engine::setComputerInput (bool on)
{
    if (on)
    {
        if (! LoopbackCapture::isAvailable() || ! loopback.start()) { pcInput.store (false); return false; }
        pcInput.store (true);
        return true;
    }
    pcInput.store (false);
    loopback.stop();
    return true;
}

// ---------------- snimanje ----------------
void Engine::writeRec (const float* L, const float* R, int n, juce::AbstractFifo& fifo, std::vector<float>& ringL, std::vector<float>& ringR)
{
    const auto w = fifo.write (n);
    if (w.blockSize1 > 0) { std::copy (L, L + w.blockSize1, ringL.data() + w.startIndex1); std::copy (R, R + w.blockSize1, ringR.data() + w.startIndex1); }
    if (w.blockSize2 > 0) { std::copy (L + w.blockSize1, L + w.blockSize1 + w.blockSize2, ringL.data() + w.startIndex2); std::copy (R + w.blockSize1, R + w.blockSize1 + w.blockSize2, ringR.data() + w.startIndex2); }
}

void Engine::startRecording()
{
    recL.clear(); recR.clear();
    devFifo.reset(); pcFifo.reset();
    // s računala se snima ulaz s računala, osim kad je SOURCE uključen (tada se snima cijeli izlaz)
    const bool fromPc = pcInput.load() && ! source.load();
    recFromPc.store (fromPc);
    recRate = fromPc ? loopback.getSampleRate() : sampleRate.load();
    recL.reserve ((size_t) (recRate * 30)); recR.reserve ((size_t) (recRate * 30));
    recording.store (true);
}

void Engine::drainRecording()
{
    auto& fifo = recFromPc.load() ? pcFifo : devFifo;
    auto& rl = recFromPc.load() ? pcRingL : devRingL;
    auto& rr = recFromPc.load() ? pcRingR : devRingR;
    const int n = fifo.getNumReady();
    if (n <= 0) return;
    const auto r = fifo.read (n);
    recL.insert (recL.end(), rl.begin() + r.startIndex1, rl.begin() + r.startIndex1 + r.blockSize1);
    recR.insert (recR.end(), rr.begin() + r.startIndex1, rr.begin() + r.startIndex1 + r.blockSize1);
    if (r.blockSize2 > 0)
    {
        recL.insert (recL.end(), rl.begin() + r.startIndex2, rl.begin() + r.startIndex2 + r.blockSize2);
        recR.insert (recR.end(), rr.begin() + r.startIndex2, rr.begin() + r.startIndex2 + r.blockSize2);
    }
}

double Engine::recordedSeconds() const { return (double) recL.size() / recRate; }

juce::AudioBuffer<float> Engine::stopRecording (double& srOut)
{
    recording.store (false);
    drainRecording();
    srOut = recRate;
    juce::AudioBuffer<float> b (2, (int) recL.size());
    if (! recL.empty())
    {
        b.copyFrom (0, 0, recL.data(), (int) recL.size());
        b.copyFrom (1, 0, recR.data(), (int) recR.size());
    }
    recL.clear(); recR.clear();
    return b;
}

// ---------------- obrada ----------------
void Engine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                               int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin (numSamples - done, (int) tmpL.size());
        const float* a = numIn > 0 && in[0] != nullptr ? in[0] + done : zero.data();
        const float* b = numIn > 1 && in[1] != nullptr ? in[1] + done : a;
        float* oL = numOut > 0 ? out[0] + done : tmpL.data();
        float* oR = numOut > 1 ? out[1] + done : tmpR.data();
        processBlock (a, b, oL, oR, n);
        done += n;
    }
    for (int c = 2; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);
}

void Engine::processBlock (const float* a, const float* b, float* outL, float* outR, int n)
{
    juce::FloatVectorOperations::clear (outL, n);
    juce::FloatVectorOperations::clear (outR, n);

    // ulaz (MIC / LINE IN) s REC LEVEL pojačanjem; kod ulaza s računala ulaz uređaja se ne koristi
    const bool pc = pcInput.load();
    const double g = inGain.load();
    float pk = 0;
    for (int k = 0; k < n; ++k)
    {
        inGainS += (g - inGainS) * 0.01;
        inL[(size_t) k] = pc ? 0.0f : (float) (a[k] * inGainS);
        inR[(size_t) k] = pc ? 0.0f : (float) (b[k] * inGainS);
        pk = juce::jmax (pk, std::abs (inL[(size_t) k]), std::abs (inR[(size_t) k]));
    }
    if (! pc)
    {
        float old = peak.load();
        while (pk > old && ! peak.compare_exchange_weak (old, pk)) {}
    }

    {
        const juce::SpinLock::ScopedLockType sl (voiceLock);
        // padovi + sekvencer: blok se dijeli na mjestima koraka (točno na uzorak)
        if (seqRestart.exchange (false)) { seqNext = 0; seqCountdown = 0; seqFirst = true; for (auto& k : seqSkip) k.store (-1); }
        int done = 0;
        while (done < n)
        {
            int seg = n - done;
            if (seqRunning.load())
            {
                if (seqCountdown <= 0.0) { seqTick(); continue; }
                seg = juce::jmin (seg, juce::jmax (1, (int) std::ceil (seqCountdown)));
            }
            renderVoices (outL + done, outR + done, seg);
            if (seqRunning.load())
            {
                seqCountdown -= seg;
                const double spb = sampleRate.load() * 60.0 / juce::jlimit (20.0, 400.0, seqBpm.load()) / 4.0;
                seqFrac.store ((float) juce::jlimit (0.0, 1.0, 1.0 - seqCountdown / spb));
            }
            done += seg;
        }
    }

    const bool src = source.load();
    if (src)
    {
        // SOURCE: ulaz kroz efekt trenutnog pada
        std::copy (inL.begin(), inL.begin() + n, sL.begin());
        std::copy (inR.begin(), inR.begin() + n, sR.begin());
        const int t = srcFxType.load();
        if (t != (int) Fx::None && t != (int) Fx::Time) srcFx.process (sL.data(), sR.data(), n, t, srcFxCtl.load(), sampleRate.load());
        for (int k = 0; k < n; ++k) { outL[k] += sL[(size_t) k]; outR[k] += sR[(size_t) k]; }
    }
    if (! src && monitor.load()) for (int k = 0; k < n; ++k) { outL[k] += inL[(size_t) k]; outR[k] += inR[(size_t) k]; }

    // snimanje: SOURCE = cijeli izlaz (resampling), inače čisti ulaz uređaja
    if (recording.load() && ! recFromPc.load())
        writeRec (src ? outL : inL.data(), src ? outR : inR.data(), n, devFifo, devRingL, devRingR);

    // glasnoća + limiter
    const double vol = volume.load();
    for (int k = 0; k < n; ++k)
    {
        volS += (vol - volS) * 0.002;
        float l = (float) (outL[k] * volS), r = (float) (outR[k] * volS);
        const float m = juce::jmax (std::abs (l), std::abs (r)) * limGain;
        if (m > 0.98f) limGain *= 0.98f / m;
        else limGain = juce::jmin (1.0f, limGain + 0.00005f);
        outL[k] = l * limGain; outR[k] = r * limGain;
    }
}

bool Engine::readVoice (const Voice& v, double pos, float& l, float& r) const
{
    const int span = v.end - v.start;
    if (v.loop) pos = v.start + std::fmod (std::fmod (pos - v.start, (double) span) + span, (double) span);
    else if (pos < v.start || pos >= v.end - 1) return false;
    const int i = (int) pos;
    const float f = (float) (pos - i);
    int j = i + 1;
    if (j >= v.end) j = v.loop ? v.start : i;
    const float* L = v.smp->buffer.getReadPointer (0);
    const float* R = v.smp->buffer.getReadPointer (v.smp->isStereo() ? 1 : 0);
    l = L[i] + (L[j] - L[i]) * f;
    r = R[i] + (R[j] - R[i]) * f;
    return true;
}

bool Engine::renderVoice (Voice& v, float* L, float* R, int n, bool stretch, double target)
{
    const int G = (int) (sampleRate.load() * 0.07), half = G / 2;
    const double dir = v.reverse ? -1.0 : 1.0;
    for (int k = 0; k < n; ++k)
    {
        if (v.stopAfter > 0 && --v.stopAfter == 0) v.release = true;
        if (v.release) { v.env -= 1.0f / 96.0f; if (v.env <= 0) return false; }
        else if (v.env < 1) v.env = juce::jmin (1.0f, v.env + 1.0f / 48.0f);

        if (! v.loop && (v.tl < v.start || v.tl >= v.end)) return false;

        float l = 0, r = 0;
        if (! stretch)
        {
            readVoice (v, v.tl, l, r);
            v.tl += dir * v.step;
            v.grainPhase = 0; v.aStart = v.bStart = v.tl;
        }
        else
        {
            // granularni time-stretch: dvije glave pomaknute za pola zrna, sin² prozori
            const int pA = v.grainPhase, pB = (v.grainPhase + half) % G;
            if (pA == 0) v.aStart = v.tl;
            if (pB == 0) v.bStart = v.tl;
            const double wA = std::pow (std::sin (juce::MathConstants<double>::pi * pA / G), 2.0);
            const double wB = std::pow (std::sin (juce::MathConstants<double>::pi * pB / G), 2.0);
            float al, ar, bl, br;
            if (readVoice (v, v.aStart + dir * pA * v.step, al, ar)) { l += (float) (al * wA); r += (float) (ar * wA); }
            if (readVoice (v, v.bStart + dir * pB * v.step, bl, br)) { l += (float) (bl * wB); r += (float) (br * wB); }
            v.grainPhase = (v.grainPhase + 1) % G;
            v.tl += dir * v.timeRatio * v.step;
        }
        if (v.loop)
        {
            const double span = v.end - v.start;
            if (v.tl >= v.end) v.tl -= span;
            else if (v.tl < v.start) v.tl += span;
        }
        L[k] = l * v.env * v.vel;
        R[k] = r * v.env * v.vel;
    }
    v.timeRatio += (target - v.timeRatio) * juce::jmin (1.0, n / 2048.0);
    return true;
}

void Engine::renderVoices (float* outL, float* outR, int n)
{
    const double sr = sampleRate.load();
    for (size_t s = 0; s < voices.size(); ++s)
    {
        auto& v = voices[s];
        auto& fx = slotFx[s];
        const int type = slotFxType[s].load();
        const double c = slotFxCtl[s].load();
        if (! v.active && fx.tail <= 0) continue;

        std::fill (vL.begin(), vL.begin() + n, 0.0f);
        std::fill (vR.begin(), vR.begin() + n, 0.0f);
        if (v.active)
        {
            const bool stretch = type == (int) Fx::Time;
            const double target = stretch ? std::pow (2.0, (c - 0.5) * 2.0) : 1.0;
            if (! renderVoice (v, vL.data(), vR.data(), n, stretch, target))
            {
                v.active = false; v.smp = nullptr; playing[s].store (false);
                fx.tail = type == (int) Fx::Delay ? (int) (sr * 3.5) : 0; // rep jeke
            }
            else positions[s].store (v.tl);
        }
        else fx.tail -= n;

        // efekt samo ovog pada
        if (type != (int) Fx::None && type != (int) Fx::Time)
            fx.process (vL.data(), vR.data(), n, type, c, sr);
        else fx.tail = 0;

        // glasnoća samo ovog pada (izglađena), nakon efekta pa utječe i na rep jeke
        const double gt = slotGain[s].load();
        double& gs = slotGainS[s];
        for (int k = 0; k < n; ++k)
        {
            gs += (gt - gs) * 0.003;
            outL[k] += (float) (vL[(size_t) k] * gs); outR[k] += (float) (vR[(size_t) k] * gs);
        }
    }
}

// ---------------- jedinica efekata ----------------
void FxUnit::prepare (double sr)
{
    dlL.assign ((size_t) (sr * 2.1) + 2, 0); dlR.assign (dlL.size(), 0); dlW = 0; dlTime = 0.3 * sr;
    psL.assign (16384, 0); psR.assign (16384, 0); psW = 0; psD = 0;
    psWin = (int) std::round (sr * 0.05);
    reset();
}

void FxUnit::reset()
{
    std::fill (dlL.begin(), dlL.end(), 0.0f); std::fill (dlR.begin(), dlR.end(), 0.0f);
    std::fill (psL.begin(), psL.end(), 0.0f); std::fill (psR.begin(), psR.end(), 0.0f);
    f1[0] = f1[1] = f2[0] = f2[1] = 0;
    tail = 0;
}

void FxUnit::svfCoef (double fc, double k, double sr)
{
    fc = juce::jmin (fc, sr * 0.45);
    const double g = std::tan (juce::MathConstants<double>::pi * fc / sr);
    fa1 = 1.0 / (1.0 + g * (g + k));
    fa2 = g * fa1;
    fa3 = g * fa2;
}

void FxUnit::process (float* L, float* R, int n, int t, double c0, double sr)
{
    if (dlL.empty()) return;
    if (t != active) { const int keepTail = tail; reset(); tail = keepTail; active = t; ctlS = c0; }

    auto svf = [this] (double* st, double x, double& low, double& band)
    {
        const double v3 = x - st[1];
        const double v1 = fa1 * st[0] + fa2 * v3;
        const double v2 = st[1] + fa2 * st[0] + fa3 * v3;
        st[0] = 2 * v1 - st[0];
        st[1] = 2 * v2 - st[1];
        low = v2; band = v1;
    };

    for (int k = 0; k < n; ++k)
    {
        ctlS += (c0 - ctlS) * 0.002;
        const double c = ctlS;
        const double x = L[k], y = R[k];
        switch ((Fx) t)
        {
            case Fx::Filter1:
            {
                if ((k & 15) == 0) svfCoef (40.0 * std::pow (2.0, c * 9.0), 0.22, sr);
                double lo, bd;
                svf (f1, x, lo, bd); L[k] = (float) lo;
                svf (f2, y, lo, bd); R[k] = (float) lo;
                break;
            }
            case Fx::Filter2:
            {
                if ((k & 15) == 0) svfCoef (60.0 * std::pow (2.0, c * 8.0), 0.18, sr);
                double lo, bd;
                svf (f1, x, lo, bd); L[k] = (float) (bd * 0.6);
                svf (f2, y, lo, bd); R[k] = (float) (bd * 0.6);
                break;
            }
            case Fx::RingMod:
            {
                const double f = 20.0 * std::pow (2.0, c * 8.0);
                rmPhase += twoPi * f / sr;
                if (rmPhase > twoPi) rmPhase -= twoPi;
                const double m = std::sin (rmPhase);
                L[k] = (float) (x * m); R[k] = (float) (y * m);
                break;
            }
            case Fx::Delay:
            {
                const int size = (int) dlL.size();
                const double target = (0.02 + c * c * 1.48) * sr;
                dlTime += (target - dlTime) * 0.0005;
                double rp = dlW - dlTime;
                if (rp < 0) rp += size;
                const int i = (int) rp; const double f = rp - i; const int j = (i + 1) % size;
                const double dl = dlL[(size_t) i] + (dlL[(size_t) j] - dlL[(size_t) i]) * f;
                const double dr = dlR[(size_t) i] + (dlR[(size_t) j] - dlR[(size_t) i]) * f;
                dlL[(size_t) dlW] = (float) (x + dl * 0.5);
                dlR[(size_t) dlW] = (float) (y + dr * 0.5);
                dlW = (dlW + 1) % size;
                L[k] = (float) (x + dl * 0.6); R[k] = (float) (y + dr * 0.6);
                break;
            }
            case Fx::Pitch:
            {
                const double ratio = std::pow (2.0, (c - 0.5) * 24.0 / 12.0);
                const int N = (int) psL.size();
                const double W = psWin;
                psL[(size_t) psW] = (float) x; psR[(size_t) psW] = (float) y;
                psD += 1.0 - ratio;
                while (psD < 0) psD += W;
                while (psD >= W) psD -= W;
                const double d1 = psD, d2 = std::fmod (psD + W / 2, W);
                double ol = 0, orr = 0;
                for (int h = 0; h < 2; ++h)
                {
                    const double d = h ? d2 : d1;
                    const double gg = std::pow (std::sin (juce::MathConstants<double>::pi * d / W), 2.0);
                    double rp = psW - d - 1;
                    while (rp < 0) rp += N;
                    const int i = (int) rp; const double f = rp - i; const int j = (i + 1) % N;
                    ol  += (psL[(size_t) i] + (psL[(size_t) j] - psL[(size_t) i]) * f) * gg;
                    orr += (psR[(size_t) i] + (psR[(size_t) j] - psR[(size_t) i]) * f) * gg;
                }
                psW = (psW + 1) % N;
                L[k] = (float) ol; R[k] = (float) orr;
                break;
            }
            case Fx::Time:
            case Fx::None:
            default: break;
        }
    }
}
} // namespace rk
