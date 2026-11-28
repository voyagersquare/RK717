// RK-717 — testovi audio jezgre bez sučelja (cmake -DRK717_BUILD_TESTS=ON)
#include "Engine.h"
#include <cstdio>
#include <cmath>

using namespace rk;

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static juce::AudioBuffer<float> sine (double sr, double sec, double hz, int ch = 2)
{
    juce::AudioBuffer<float> b (ch, (int) (sr * sec));
    for (int c = 0; c < ch; ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (c, i, (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * hz * i / sr)));
    return b;
}

struct Run
{
    Engine& e; std::vector<float> inL, inR, L, R; int block;
    Run (Engine& en, int bs = 256) : e (en), inL ((size_t) bs), inR ((size_t) bs), L ((size_t) bs), R ((size_t) bs), block (bs) {}
    /** obradi n blokova, vrati RMS izlaza i provjeri da nema NaN/Inf */
    double blocks (int n, bool* bad = nullptr)
    {
        double sum = 0; long cnt = 0;
        for (int b = 0; b < n; ++b)
        {
            e.processBlock (inL.data(), inR.data(), L.data(), R.data(), block);
            for (int i = 0; i < block; ++i)
            {
                if (! std::isfinite (L[(size_t) i]) || ! std::isfinite (R[(size_t) i])) { if (bad) *bad = true; }
                sum += L[(size_t) i] * L[(size_t) i]; ++cnt;
            }
        }
        return std::sqrt (sum / (double) cnt);
    }
};

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000;

    // ---- kvaliteta i memorija ----
    {
        auto src = sine (sr, 1.0, 440);
        auto hifi = makeSample (src, sr, Quality::HiFi, true, "a");
        auto lofi = makeSample (src, sr, Quality::LoFi2, false, "b");
        CHECK (hifi->isStereo() && ! lofi->isStereo());
        CHECK (std::abs (hifi->cost() - 2.0) < 0.01);      // 1 s stereo = 2 s HI-FI mono
        CHECK (std::abs (lofi->cost() - 32.0 / 260.0) < 0.001);   // 1 s mono LO-FI 2 (SP-202: 32 s HI-FI = 4:20 LO-FI 2)
        CHECK (std::abs (32.0 * qualityTimeFactor (Quality::Standard) - 65.0) < 0.01);
        CHECK (std::abs (32.0 * qualityTimeFactor (Quality::LoFi1) - 130.0) < 0.01);
        CHECK (std::abs (32.0 * qualityTimeFactor (Quality::LoFi2) - 260.0) < 0.01);
        // LO-FI 2: sample&hold po 8 uzoraka
        const float* d = lofi->buffer.getReadPointer (0);
        CHECK (d[1000] == d[1001] && d[1000] == d[1007]);
        // 8-bitna kvantizacija
        CHECK (std::abs (d[1000] * 128.0f - std::round (d[1000] * 128.0f)) < 1e-4f);
    }
    // ---- BPM ----
    CHECK (std::abs (guessBpm ((int) (sr * 2.0), sr) - 120.0) < 0.01); // 2 s = 4 dobe pri 120
    CHECK (std::abs (guessBpm ((int) (sr * 1.5), sr) - 80.0) < 0.01);
    CHECK (guessBpm (100, sr) == 0);

    Engine e;
    e.prepare (sr, 512);
    e.setVolume (1.0f);
    Run run (e);

    auto smp = makeSample (sine (sr, 0.5, 220), sr, Quality::HiFi, true, "s");

    // ---- one shot: svira pa sam stane ----
    e.play (0, smp, {});
    CHECK (e.isPlaying (0));
    CHECK (run.blocks (10) > 0.1);
    run.blocks (100);
    CHECK (! e.isPlaying (0));
    CHECK (run.blocks (5) < 1e-6);

    // ---- loop + stop ----
    PlayOptions lo; lo.loop = true;
    e.play (1, smp, lo);
    run.blocks (200);
    CHECK (e.isPlaying (1));
    e.stop (1);
    run.blocks (4);
    CHECK (! e.isPlaying (1));

    // ---- reverse i start/end točke ----
    PlayOptions rv; rv.reverse = true; rv.start = 1000; rv.end = 5000;
    e.play (2, smp, rv);
    run.blocks (1);
    CHECK (e.position (2) < 5000 && e.position (2) > 1000);
    run.blocks (30);
    CHECK (! e.isPlaying (2));

    // ---- svi efekti (na padu 3): zvuk prolazi, bez NaN ----
    for (int f = 1; f <= 6; ++f)
    {
        for (float c : { 0.0f, 0.5f, 1.0f })
        {
            e.setSlotFx (3, (Fx) f, c);
            e.play (3, smp, lo);
            bool bad = false;
            const double rms = run.blocks (100, &bad);
            CHECK (! bad);
            if (rms <= 0.01) std::printf ("  (tiho: efekt %d, control %.1f, rms %.4f)\n", f, c, rms);
            CHECK (rms > 0.01 || ((f == (int) Fx::Filter1 || f == (int) Fx::Filter2) && c != 0.5f));
            CHECK (rms < 2.0);
            e.stop (3); run.blocks (4);
        }
    }
    e.setSlotFx (3, Fx::None, 0.5f);
    run.blocks (200); // rep jeke

    // ---- TIME na padu 4: tempo se mijenja (pozicija napreduje brže) ----
    {
        e.setSlotFx (4, Fx::Time, 1.0f);   // 2× brže
        e.play (4, smp, lo);
        run.blocks (10);
        const double p0 = e.position (4);
        run.blocks (10);
        const double adv = e.position (4) - p0;
        CHECK (adv > 256 * 10 * 1.7 || adv < 0); // ~2× brže (ili omotano u petlji)
        e.stop (4); run.blocks (4);
        e.setSlotFx (4, Fx::None, 0.5f);
    }

    // ---- glasnoća po padu: pad 0 na pola, pad 1 nepromijenjen ----
    {
        auto peakOf = [&] (Engine& en, int slot)
        {
            std::vector<float> zi (256, 0.0f), l (256), r (256);
            en.play (slot, smp, {});
            float pk = 0;
            for (int b = 0; b < 40; ++b) { en.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256); if (b > 4) for (auto v : l) pk = std::max (pk, std::abs (v)); }
            en.stopAll();
            for (int b = 0; b < 4; ++b) en.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
            return pk;
        };
        Engine a; a.prepare (sr, 512); a.setVolume (0.5f);
        Engine b; b.prepare (sr, 512); b.setVolume (0.5f);
        b.setSlotGain (0, 0.5f);
        for (int i = 0; i < 4; ++i) { std::vector<float> zi (256, 0.0f), l (256), r (256); b.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256); }
        const float full = peakOf (a, 0), half = peakOf (b, 0);
        CHECK (std::abs (half / full - 0.5f) < 0.02f);
        CHECK (std::abs (peakOf (b, 1) - peakOf (a, 1)) < 1e-6f);
    }

    // ---- efekt jednog pada NE utječe na drugi pad ----
    {
        auto renderPad = [&] (Engine& en, int slot)
        {
            std::vector<float> zi (256, 0.0f), l (256), r (256), out;
            en.play (slot, smp, {});
            for (int b = 0; b < 40; ++b)
            {
                en.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
                out.insert (out.end(), l.begin(), l.end());
            }
            en.stopAll();
            for (int b = 0; b < 4; ++b) en.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
            return out;
        };
        Engine a; a.prepare (sr, 512); a.setVolume (0.5f);
        Engine b; b.prepare (sr, 512); b.setVolume (0.5f);
        b.setSlotFx (0, Fx::Pitch, 1.0f);      // pitch +12 samo na padu 0 (npr. kick)
        const auto clean = renderPad (a, 1);   // pad 1 bez efekta
        const auto other = renderPad (b, 1);   // pad 1 dok pad 0 ima PITCH
        double diff = 0;
        for (size_t i = 0; i < clean.size(); ++i) diff = std::max (diff, (double) std::abs (clean[i] - other[i]));
        CHECK (diff < 1e-6);
        // a pad 0 se stvarno mijenja
        const auto p0 = renderPad (b, 0), p0clean = renderPad (a, 0);
        double d0 = 0;
        for (size_t i = 0; i < p0.size(); ++i) d0 = std::max (d0, (double) std::abs (p0[i] - p0clean[i]));
        CHECK (d0 > 0.01);
        // sekvencer: pad bez efekta zvuči isto bez obzira na efekt drugog pada
        std::array<SeqSlot, numSlots> slots; slots[1].smp = smp;
        a.setSeqSlots (slots); b.setSeqSlots (slots);
        for (auto* en : { &a, &b }) { en->seqSetStep (0, 1, 0, true); en->seqSetBpm (120); en->seqPlay (true); }
        std::vector<float> zi (256, 0.0f), la (256), ra (256), lb (256), rb (256);
        double sd = 0;
        for (int k = 0; k < 60; ++k)
        {
            a.processBlock (zi.data(), zi.data(), la.data(), ra.data(), 256);
            b.processBlock (zi.data(), zi.data(), lb.data(), rb.data(), 256);
            for (int i = 0; i < 256; ++i) sd = std::max (sd, (double) std::abs (la[(size_t) i] - lb[(size_t) i]));
        }
        CHECK (sd < 1e-6);
    }

    // ---- snimanje s ulaza ----
    {
        for (int i = 0; i < run.block; ++i) { run.inL[(size_t) i] = 0.25f; run.inR[(size_t) i] = -0.25f; }
        e.setInGain (1.0f);
        e.startRecording();
        run.blocks (100);
        double rsr = 0;
        auto rec = e.stopRecording (rsr);
        CHECK (rsr == sr);
        CHECK (rec.getNumSamples() == 100 * run.block);
        CHECK (std::abs (rec.getSample (0, 500) - 0.25f) < 0.01f);
        CHECK (std::abs (rec.getSample (1, 500) + 0.25f) < 0.01f);
        // SOURCE: snima se izlaz (resampling)
        e.setSource (true);
        e.startRecording();
        run.blocks (10);
        rec = e.stopRecording (rsr);
        CHECK (rec.getNumSamples() == 10 * run.block);
        e.setSource (false);
        std::fill (run.inL.begin(), run.inL.end(), 0.0f); std::fill (run.inR.begin(), run.inR.end(), 0.0f);
    }

    // ---- limiter: izlaz nikad preko 1 ----
    {
        auto loud = makeSample (sine (sr, 0.5, 100), sr, Quality::HiFi, true, "l");
        for (int s = 0; s < 8; ++s) e.play (s, loud, lo);
        e.setVolume (1.4f);
        run.blocks (50);
        float mx = 0;
        for (int b = 0; b < 50; ++b)
        {
            e.processBlock (run.inL.data(), run.inR.data(), run.L.data(), run.R.data(), run.block);
            for (auto v : run.L) mx = std::max (mx, std::abs (v));
        }
        CHECK (mx <= 1.0f);
        e.stopAll(); run.blocks (4);
    }

    // ---- brisanje sempla dok svira ----
    e.play (5, smp, lo);
    e.removeSample (smp.get());
    CHECK (! e.isPlaying (5));
    run.blocks (4);

    // ---- step sekvencer: koraci točno na uzorak ----
    {
        Engine q;
        q.prepare (sr, 512);
        auto hit = makeSample (sine (sr, 0.02, 1000), sr, Quality::HiFi, false, "h");
        std::array<SeqSlot, numSlots> slots;
        slots[0].smp = hit;
        q.setSeqSlots (slots);
        q.seqSetLength (0, 16);
        q.seqSetBpm (120.0);              // šesnaestinka = 48000 * 60 / 120 / 4 = 6000 uzoraka
        q.seqSetStep (0, 0, 0, true);
        q.seqSetStep (0, 0, 2, true);
        CHECK (q.seqGetStep (0, 0, 2) && ! q.seqGetStep (0, 0, 1));
        q.seqPlay (true);
        std::vector<float> zi (64, 0.0f), l (64), r (64);
        int firstOn = -1, secondOn = -1; bool wasPlaying = false;
        for (int i = 0; i < 20000 / 64; ++i)
        {
            q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 64);
            const bool p = q.isPlaying (0);
            if (p && ! wasPlaying) { if (firstOn < 0) firstOn = i * 64; else if (secondOn < 0) secondOn = i * 64; }
            wasPlaying = p;
        }
        CHECK (firstOn == 0);
        CHECK (secondOn >= 12000 - 64 && secondOn <= 12000);  // korak 3 = 2 × 6000 uzoraka
        // spremanje uzorka u heks i natrag
        const auto hex = q.seqSlotToHex (0, 0);
        Engine q2; q2.seqSlotFromHex (0, 0, hex);
        CHECK (q2.seqGetStep (0, 0, 0) && q2.seqGetStep (0, 0, 2) && ! q2.seqGetStep (0, 0, 3));
        q2.seqSetStep (0, 0, 127, true);
        CHECK (q2.seqGetStep (0, 0, 127) && q2.seqSlotToHex (0, 0).length() == 32);
        q.seqPlay (false);
    }

    // ---- patterni i pjesma ----
    {
        auto hit = makeSample (sine (sr, 0.01, 1000), sr, Quality::HiFi, false, "h");
        auto runUntil = [&] (Engine& en, int samples, std::vector<std::pair<int, int>>& starts)
        {
            // bilježi (uzorak, pad) kad pad počne svirati
            std::vector<float> zi (64, 0.0f), l (64), r (64);
            std::array<bool, numSlots> was {};
            for (int i = 0; i < samples / 64; ++i)
            {
                en.processBlock (zi.data(), zi.data(), l.data(), r.data(), 64);
                for (int sl = 0; sl < 2; ++sl) { const bool p = en.isPlaying (sl); if (p && ! was[(size_t) sl]) starts.push_back ({ i * 64, sl }); was[(size_t) sl] = p; }
            }
        };
        std::array<SeqSlot, numSlots> slots; slots[0].smp = hit; slots[1].smp = hit;
        // P1: pad 0 na koraku 1; P2: pad 1 na koraku 1; oba 16 koraka (6000 uzoraka po koraku pri 120 BPM)
        Engine q; q.prepare (sr, 512); q.setSeqSlots (slots); q.seqSetBpm (120);
        q.seqSetStep (0, 0, 0, true); q.seqSetStep (1, 1, 0, true);
        CHECK (q.seqPatternHasSteps (0) && q.seqPatternHasSteps (1) && ! q.seqPatternHasSteps (2));
        // pjesma: P2, prazno, P1  → svira P2 pa P1 (prazno se preskače), pa opet ukrug
        q.songSetSlot (0, 1); q.songSetSlot (2, 0);
        q.setSongMode (true);
        q.seqPlay (true);
        std::vector<std::pair<int, int>> st;
        runUntil (q, 16 * 6000 * 3 + 1000, st);
        CHECK (st.size() >= 3);
        if (st.size() >= 3)
        {
            CHECK (st[0].first == 0 && st[0].second == 1);           // P2 prvi
            CHECK (st[1].first == 96000 && st[1].second == 0);       // pa P1 nakon 16 koraka
            CHECK (st[2].first == 192000 && st[2].second == 1);      // pa opet P2 (pjesma ukrug)
        }
        q.seqPlay (false);

        // pattern koji se odabere dok svira mijenja se tek na kraju trenutnog patterna
        Engine w; w.prepare (sr, 512); w.setSeqSlots (slots); w.seqSetBpm (120);
        w.seqSetStep (0, 0, 0, true); w.seqSetStep (1, 1, 0, true);
        w.seqSelectPattern (0);
        w.seqPlay (true);
        std::vector<std::pair<int, int>> st2;
        runUntil (w, 20000, st2);
        w.seqSelectPattern (1);
        CHECK (w.seqQueuedPattern() == 1 && w.seqPlayingPattern() == 0);
        runUntil (w, 96000, st2);
        CHECK (w.seqPlayingPattern() == 1 && w.seqQueuedPattern() == -1);
        CHECK (st2.size() >= 2 && st2.back().second == 1);
    }

    // ---- velocity koraka: 127 / 96 / 64 / 32 ----
    {
        auto tone = makeSample (sine (sr, 0.05, 500), sr, Quality::HiFi, false, "t");
        std::array<SeqSlot, numSlots> slots; slots[0].smp = tone;
        auto peakAtLevel = [&] (int level)
        {
            Engine q; q.prepare (sr, 512); q.setVolume (0.5f); q.setSeqSlots (slots); q.seqSetBpm (120);
            q.seqSetStep (0, 0, 0, true); q.seqSetVelocity (0, 0, 0, level);
            CHECK (q.seqGetVelocity (0, 0, 0) == level);
            q.seqPlay (true);
            std::vector<float> zi (256, 0.0f), l (256), r (256);
            float pk = 0;
            for (int b = 0; b < 8; ++b) { q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256); for (auto v : l) pk = std::max (pk, std::abs (v)); }
            return pk;
        };
        const float full = peakAtLevel (0);
        CHECK (std::abs (peakAtLevel (1) / full - 96.0f / 127.0f) < 0.02f);
        CHECK (std::abs (peakAtLevel (2) / full - 64.0f / 127.0f) < 0.02f);
        CHECK (std::abs (peakAtLevel (3) / full - 32.0f / 127.0f) < 0.02f);
        // spremanje jačine u heks i natrag, i brisanje
        Engine a; a.seqSetStep (3, 5, 70, true); a.seqSetVelocity (3, 5, 70, 2); a.seqSetVelocity (3, 5, 1, 3);
        Engine b; b.seqVelFromHex (3, 5, a.seqVelToHex (3, 5));
        CHECK (b.seqGetVelocity (3, 5, 70) == 2 && b.seqGetVelocity (3, 5, 1) == 3 && b.seqGetVelocity (3, 5, 2) == 0);
        a.seqClearSlot (3, 5);
        CHECK (a.seqGetVelocity (3, 5, 70) == 0 && ! a.seqGetStep (3, 5, 70));
    }

    // ---- polifonija: najviše 4 zvuka, utiša se najstariji ----
    {
        Engine q; q.prepare (sr, 512);
        auto longS = makeSample (sine (sr, 2.0, 300), sr, Quality::HiFi, false, "l");
        std::vector<float> zi (256, 0.0f), l (256), r (256);
        for (int sl = 0; sl < 6; ++sl) { q.play (sl, longS, {}); q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256); }
        for (int b = 0; b < 4; ++b) q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
        int n = 0; for (int sl = 0; sl < numSlots; ++sl) n += q.isPlaying (sl) ? 1 : 0;
        CHECK (n == maxPolyphony);
        CHECK (! q.isPlaying (0) && ! q.isPlaying (1));               // najstariji su utišani
        CHECK (q.isPlaying (2) && q.isPlaying (5));
        // ponovno pokretanje istog pada ne krade drugi glas
        q.play (5, longS, {});
        for (int b = 0; b < 4; ++b) q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
        CHECK (q.isPlaying (2) && q.isPlaying (3) && q.isPlaying (4) && q.isPlaying (5));
        // preslušavanje se ne broji
        q.play (previewSlot, longS, {});
        for (int b = 0; b < 4; ++b) q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
        CHECK (q.isPlaying (2) && q.isPlaying (previewSlot));
    }

    // ---- Mute Groups: ista grupa reže, bez grupe ne reže ----
    {
        Engine q; q.prepare (sr, 512);
        auto longS = makeSample (sine (sr, 2.0, 300), sr, Quality::HiFi, false, "l");
        std::vector<float> zi (256, 0.0f), l (256), r (256);
        auto blocks = [&] (int n) { for (int b = 0; b < n; ++b) q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256); };
        q.setSlotMuteGroup (0, 3); q.setSlotMuteGroup (1, 3);   // pad 0 i 1 u grupi 3
        q.play (0, longS, {}); blocks (4);
        q.play (2, longS, {}); blocks (4);                       // pad 2 bez grupe: ne reže
        CHECK (q.isPlaying (0) && q.isPlaying (2));
        q.play (1, longS, {}); blocks (4);                       // pad 1 iz grupe 3 reže pad 0
        CHECK (! q.isPlaying (0) && q.isPlaying (1) && q.isPlaying (2));
        q.setSlotMuteGroup (3, 5); q.play (3, longS, {}); blocks (4);   // druga grupa ne reže grupu 3
        CHECK (q.isPlaying (1) && q.isPlaying (3));
    }

    // ---- sekvencer: LOOP pad se vrti i nakon kraja sempla, GATE pad svira jedan korak ----
    {
        auto shortS = makeSample (sine (sr, 0.5, 300), sr, Quality::HiFi, false, "k");
        std::array<SeqSlot, numSlots> slots;
        slots[0].smp = shortS; slots[0].opts.loop = true;            // LOOP
        slots[1].smp = shortS; slots[1].gated = true;                // GATE
        Engine q; q.prepare (sr, 512); q.setSeqSlots (slots); q.seqSetBpm (60);   // korak = 0.25 s
        q.seqSetLength (0, 32);
        q.seqSetStep (0, 0, 0, true); q.seqSetStep (0, 1, 0, true);
        q.seqPlay (true);
        std::vector<float> zi (256, 0.0f), l (256), r (256);
        for (int b = 0; b < (int) (sr * 2.0 / 256); ++b) q.processBlock (zi.data(), zi.data(), l.data(), r.data(), 256);
        CHECK (q.isPlaying (0));    // LOOP pad i nakon 2 s (sempl traje 0.5 s)
        CHECK (! q.isPlaying (1));  // GATE pad je stao nakon jednog koraka
        q.seqPlay (false); q.stopAll();
    }

    std::printf (failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURE(S)\n", failures);
    return failures == 0 ? 0 : 1;
}
