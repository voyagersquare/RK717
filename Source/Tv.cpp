#include "Tv.h"
#include "Face.h"

namespace rk
{
using R = juce::Rectangle<float>;
using C = juce::Colour;

// ---- raspored tipki na bradi televizora (jedinice televizora) ----
struct TvButton { TvHit hit; float x, y, r; };
static const TvButton tvButtons[] {
    { TvHit::Menu, 366, 640, 8 }, { TvHit::VolDown, 396, 640, 8 }, { TvHit::VolUp, 418, 640, 8 },
    { TvHit::ChDown, 448, 640, 8 }, { TvHit::ChUp, 470, 640, 8 }, { TvHit::Standby, 506, 640, 11 },
    { TvHit::Power, 566, 640, 12 } };

static const R glassLocal (95, 92, 810, 470);

// ---- raspored sekvencera na ekranu (jedinice unutar stakla) ----
struct SeqBox { TvHit hit; R r; };
static const SeqBox seqBoxes[] {
    { TvHit::SeqPlay, { 14, 52, 86, 32 } }, { TvHit::SeqRec, { 106, 52, 70, 32 } }, { TvHit::SeqClear, { 182, 52, 70, 32 } },
    { TvHit::SeqLen, { 258, 52, 98, 32 } }, { TvHit::SeqBpmDown, { 368, 52, 32, 32 } }, { TvHit::SeqBpmUp, { 514, 52, 32, 32 } },
    { TvHit::SeqPagePrev, { 560, 52, 32, 32 } }, { TvHit::SeqPageNext, { 704, 52, 32, 32 } } };
static constexpr float gridX = 124, gridY = 96, rowH = 39.5f, cellW = 42.1f, labelX = 14;

juce::Rectangle<int> Tv::getArea() const
{
    return rc (-60, -70, 1120, 830).getSmallestIntegerContainer();
}

juce::Rectangle<int> Tv::getScreenArea() const
{
    return rc (glassLocal.getX() - 4, glassLocal.getY() - 4, glassLocal.getWidth() + 8, glassLocal.getHeight() + 8).getSmallestIntegerContainer()
        .getUnion (rc (522, 629, 24, 24).getSmallestIntegerContainer());
}

// =========================================================================================
void Tv::paintCabinet (juce::Graphics& g, bool flat) const
{
    const float K = k();
    if (! flat) {

    // sjena na stolu
    {
        juce::Path sh; sh.addRoundedRectangle (rc (-20, 540, 1040, 170), 60 * K);
        juce::DropShadow (C (0xc0000000), juce::roundToInt (36 * K), { juce::roundToInt (14 * K), juce::roundToInt (16 * K) }).drawForPath (g, sh);
    }
    // postolje
    {
        auto b = rc (205, 636, 618, 64);
        g.setGradientFill (juce::ColourGradient (C (0xff2a2b2e), 0, b.getY(), C (0xff121214), 0, b.getBottom(), false));
        g.fillRoundedRectangle (b, 16 * K);
        g.setColour (C (0x22ffffff)); g.drawLine (b.getX() + 14 * K, b.getY() + 6 * K, b.getRight() - 14 * K, b.getY() + 6 * K, 1.0f);
    }
    // gornja ploha (gledamo malo odozgo i slijeva)
    {
        juce::Path top;
        top.startNewSubPath (pt (40, 6)); top.lineTo (pt (960, 6));
        top.quadraticTo (pt (996, 6), pt (992, -14)); top.lineTo (pt (986, -34));
        top.quadraticTo (pt (982, -42), pt (958, -42)); top.lineTo (pt (150, -42));
        top.quadraticTo (pt (122, -42), pt (104, -30)); top.lineTo (pt (22, -6));
        top.quadraticTo (pt (4, 4), pt (40, 6)); top.closeSubPath();
        g.setGradientFill (juce::ColourGradient (C (0xff4c4d52), pt (500, -42).x, pt (500, -42).y, C (0xff3a3b3f), pt (500, 6).x, pt (500, 6).y, false));
        g.fillPath (top);
        // ogrebotine i trošenost kao na slici
        juce::Random rnd (2024);
        for (int i = 0; i < 26; ++i)
        {
            const float x = 260.0f + rnd.nextFloat() * 300.0f, y = -30.0f + rnd.nextFloat() * 28.0f;
            g.setColour (C (0xffb9b9be).withAlpha (0.08f + rnd.nextFloat() * 0.14f));
            g.drawLine (pt (x, y).x, pt (x, y).y, pt (x + 2 + rnd.nextFloat() * 10, y + rnd.nextFloat() * 8).x, pt (x + 2, y + rnd.nextFloat() * 8).y, 1.2f);
        }
        g.setColour (C (0x30ffffff)); g.strokePath (top, juce::PathStrokeType (1.0f));
    }
    } // ! flat
    // prednja strana kućišta
    {
        auto f = rc (0, 0, 1000, 660);
        g.setGradientFill (juce::ColourGradient (C (0xff4d4e53), 0, f.getY(), C (0xff2c2d30), 0, f.getBottom(), false));
        g.fillRoundedRectangle (f, 46 * K);
        g.setGradientFill (juce::ColourGradient (C (0x28ffffff), f.getX(), f.getY(), C (0x00ffffff), f.getX() + 300 * K, f.getY() + 400 * K, false));
        g.fillRoundedRectangle (f, 46 * K);
        g.setColour (C (0x40ffffff)); g.drawRoundedRectangle (f.reduced (1.0f), 46 * K, 1.4f);
        g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, f.getBottom() - 80 * K, C (0x90000000), 0, f.getBottom(), false));
        g.drawRoundedRectangle (f.reduced (1.5f), 46 * K, 3.0f);
    }
    // okvir oko ekrana: stepenica prema unutra
    {
        auto o = rc (30, 30, 940, 556);
        g.setColour (C (0x40000000)); g.drawRoundedRectangle (o.translated (0, 2 * K), 40 * K, 3 * K);
        g.setGradientFill (juce::ColourGradient (C (0xff46474b), 0, o.getY(), C (0xff2e2f32), 0, o.getBottom(), false));
        g.fillRoundedRectangle (o, 40 * K);
        g.setColour (C (0x35ffffff)); g.drawRoundedRectangle (o, 40 * K, 1.2f);
    }
    // udubljenje ekrana
    {
        auto r = rc (62, 64, 876, 524);
        g.setGradientFill (juce::ColourGradient (C (0xff0d0d0f), 0, r.getY(), C (0xff222326), 0, r.getBottom(), false));
        g.fillRoundedRectangle (r, 36 * K);
        g.setColour (C (0x25ffffff)); g.drawLine (r.getX() + 40 * K, r.getBottom() - 1, r.getRight() - 40 * K, r.getBottom() - 1, 1.0f);
    }
    // ---- brada: AV utičnice, natpis, tipke, zvučnik ----
    {
        auto av = rc (246, 600, 74, 30);
        g.setColour (C (0xff141416)); g.fillRoundedRectangle (av, 6 * K);
        g.setColour (C (0x30ffffff)); g.drawRoundedRectangle (av.translated (0, 1), 6 * K, 1.0f);
        g.setColour (C (0xff0a0a0b)); g.fillEllipse (rc (254, 608, 10, 14));
        const C rca[2] { C (0xffe8c33a), C (0xffd8a032) };
        for (int i = 0; i < 2; ++i)
        {
            auto c = pt (279.0f + i * 24.0f, 615.0f);
            g.setColour (rca[i]); g.fillEllipse (c.x - 9 * K, c.y - 9 * K, 18 * K, 18 * K);
            g.setColour (rca[i].darker (0.5f)); g.drawEllipse (c.x - 9 * K, c.y - 9 * K, 18 * K, 18 * K, 1.0f);
            g.setColour (C (0xff1a1a1a)); g.fillEllipse (c.x - 4 * K, c.y - 4 * K, 8 * K, 8 * K);
            g.setColour (C (0x80ffffff)); g.fillEllipse (c.x - 6 * K, c.y - 7 * K, 5 * K, 3 * K);
        }
        // natpis iznad reda tipki (kao na slici)
        g.setColour (C (0xffd8d8dc));
        g.setFont (faceFont (17.0f * K).withExtraKerningFactor (0.14f));
        g.drawText ("RK-TV", rc (380, 592, 150, 20), juce::Justification::centred);

        g.setColour (C (0xffb0b0b6));
        g.setFont (faceFont (7.5f * K, false));
        g.drawText ("MENU", rc (346, 617, 40, 9), juce::Justification::centred);
        g.drawText (juce::CharPointer_UTF8 ("\xe2\x80\x93  VOL  +"), rc (382, 617, 50, 9), juce::Justification::centred);
        g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xbc  CH  \xe2\x96\xb2"), rc (434, 617, 50, 9), juce::Justification::centred);
        g.drawText ("STAND BY", rc (514, 612, 44, 8), juce::Justification::centred);
        g.drawText ("& TIMER", rc (514, 620, 44, 8), juce::Justification::centred);
        g.drawText ("POWER", rc (548, 617, 40, 9), juce::Justification::centred);

        for (const auto& b : tvButtons)
        {
            auto c = pt (b.x, b.y);
            const float r = b.r * K;
            g.setColour (C (0x90000000)); g.fillEllipse (c.x - r + 1, c.y - r + 2, r * 2, r * 2);
            g.setColour (C (0xff111113)); g.fillEllipse (c.x - r - 1.5f * K, c.y - r - 1.5f * K, r * 2 + 3 * K, r * 2 + 3 * K);
            g.setGradientFill (juce::ColourGradient (C (0xff4a4b50), c.x - r * 0.5f, c.y - r * 0.6f, C (0xff1c1d20), c.x + r, c.y + r, true));
            g.fillEllipse (c.x - r, c.y - r, r * 2, r * 2);
            if (b.hit == TvHit::Power)
            {
                juce::Path p;
                p.addCentredArc (c.x, c.y + 0.5f * K, r * 0.45f, r * 0.45f, 0, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
                g.setColour (C (0xff9a9aa0));
                g.strokePath (p, juce::PathStrokeType (1.3f * K));
                g.drawLine (c.x, c.y - r * 0.6f, c.x, c.y - r * 0.05f, 1.3f * K);
            }
        }
        // zvučnik
        auto sp = rc (604, 596, 236, 48);
        g.setColour (C (0xff1c1d20)); g.fillRoundedRectangle (sp, 10 * K);
        g.setColour (C (0x30ffffff)); g.drawRoundedRectangle (sp.translated (0, 1), 10 * K, 1.0f);
        g.setColour (C (0xff0b0b0c));
        for (float y = sp.getY() + 5 * K; y < sp.getBottom() - 3 * K; y += 4.5f * K)
            for (float x = sp.getX() + 6 * K + (std::fmod ((y - sp.getY()) / (4.5f * K), 2.0f) > 0.5f ? 2.2f * K : 0.0f); x < sp.getRight() - 4 * K; x += 4.5f * K)
                g.fillEllipse (x, y, 2.0f * K, 2.0f * K);
    }
}

// =========================================================================================
static void crtText (juce::Graphics& g, const juce::String& t, R r, float h, C c, juce::Justification j = juce::Justification::centredLeft)
{
    g.setFont (faceFont (h));
    g.setColour (c.withAlpha (0.25f));
    g.drawText (t, r.translated (0.6f, 0.0f).expanded (1.0f, 0), j, false);
    g.setColour (c);
    g.drawText (t, r, j, false);
}

void Tv::paintScreen (juce::Graphics& g, const TvState& s)
{
    const float K = k();
    auto glass = rc (glassLocal.getX(), glassLocal.getY(), glassLocal.getWidth(), glassLocal.getHeight());
    juce::Path gp; gp.addRoundedRectangle (glass, 34 * K);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (gp);
        if (! s.power)
        {
            g.setGradientFill (juce::ColourGradient (C (0xff59625e), glass.getX(), glass.getY(), C (0xff2e3532), glass.getRight(), glass.getBottom(), false));
            g.fillRect (glass);
        }
        else
        {
            g.fillAll (C (0xff040806));
            g.setGradientFill (juce::ColourGradient (C (0xff0c1a12), glass.getCentreX(), glass.getCentreY(), C (0xff020403), glass.getX(), glass.getY(), true));
            g.fillRect (glass);
            if (s.songMode) paintSong (g, s, glass);
            else if (s.channel == 0) paintWave (g, s, glass); else paintSeq (g, s, glass);

            // OSD (VOLUME / kanal)
            if (s.osd.isNotEmpty())
            {
                auto o = R (glass.getX() + 40 * K, glass.getBottom() - 86 * K, glass.getWidth() - 80 * K, 30 * K);
                crtText (g, s.osd, o.removeFromLeft (180 * K), 22 * K, C (0xff7dff9a));
                if (s.osdLevel >= 0)
                    for (int i = 0; i < 30; ++i)
                    {
                        g.setColour (i < juce::roundToInt (s.osdLevel * 30) ? C (0xff7dff9a) : C (0xff1d3a25));
                        g.fillRect (o.getX() + i * (o.getWidth() / 30.0f), o.getY() + 6 * K, o.getWidth() / 30.0f - 3 * K, o.getHeight() - 12 * K);
                    }
            }
            // CRT: linije, vinjeta
            g.setColour (C (0x30000000));
            for (float y = glass.getY(); y < glass.getBottom(); y += juce::jmax (2.0f, 3.0f * K))
                g.fillRect (glass.getX(), y, glass.getWidth(), juce::jmax (1.0f, 1.0f * K));
        }
        juce::ColourGradient vig (C (0x00000000), glass.getCentreX(), glass.getCentreY(), C (0xb0000000), glass.getX() - 40 * K, glass.getY() - 40 * K, true);
        vig.addColour (0.6, C (0x00000000));
        g.setGradientFill (vig);
        g.fillRect (glass);

        // odsjaji na izbočenom staklu (kao na slici: svjetlo sobe i bijeli predmet)
        g.setGradientFill (juce::ColourGradient (C (0x30ffffff), glass.getX(), glass.getY(), C (0x00ffffff), glass.getX() + 260 * K, glass.getY() + 200 * K, false));
        g.fillRect (glass);
        juce::Path arc; arc.addCentredArc (pt (560, 470).x, pt (560, 470).y, 190 * K, 90 * K, 0, -1.9f, -0.3f, true);
        g.setColour (C (0x18ffffff)); g.strokePath (arc, juce::PathStrokeType (10 * K));
        g.setColour (C (0x0cffffff));
        g.fillRoundedRectangle (rc (430, 500, 190, 52), 10 * K);
        g.setGradientFill (juce::ColourGradient (C (0x14ffffff), pt (300, 520).x, pt (300, 520).y, C (0x00ffffff), pt (300, 420).x, pt (300, 420).y, false));
        g.fillEllipse (rc (110, 420, 420, 160));
    }
    // rub stakla
    g.setColour (C (0xa0000000)); g.strokePath (gp, juce::PathStrokeType (3.0f * K));
    g.setColour (C (0x30ffffff)); g.drawRoundedRectangle (glass.expanded (2 * K), 36 * K, 1.0f);

    // lampica STAND BY: crvena kad je ekran ugašen, zelena kad radi
    auto lc = pt (534, 641);
    const C led = s.power ? C (0xff4dff70) : C (0xffff3020);
    g.setColour (led.withAlpha (0.35f)); g.fillEllipse (lc.x - 6 * K, lc.y - 6 * K, 12 * K, 12 * K);
    g.setColour (led); g.fillEllipse (lc.x - 2.6f * K, lc.y - 2.6f * K, 5.2f * K, 5.2f * K);
}

// ---------------- kanal 1: valni oblik ----------------
void Tv::paintWave (juce::Graphics& g, const TvState& s, R scr)
{
    const float K = k();
    auto L = [&] (float x, float y, float w, float h) { return R (scr.getX() + x * K, scr.getY() + y * K, w * K, h * K); };
    const C green (0xff7dff9a), dim (0xff2f6b40);
    crtText (g, "CH 01  WAVE", L (30, 14, 300, 30), 24 * K, green);
    crtText (g, s.padName, L (330, 14, 450, 30), 22 * K, C (0xffffd080), juce::Justification::centredRight);

    auto area = L (30, 56, 750, 330);
    g.setColour (dim.withAlpha (0.6f));
    g.drawLine (area.getX(), area.getCentreY(), area.getRight(), area.getCentreY(), 1.0f);
    for (int i = 1; i < 8; ++i) g.drawLine (area.getX() + area.getWidth() * i / 8, area.getY(), area.getX() + area.getWidth() * i / 8, area.getBottom(), 0.5f);

    if (s.sample == nullptr)
    {
        crtText (g, "NO SAMPLE", area, 30 * K, green, juce::Justification::centred);
        return;
    }
    const auto* smp = s.sample.get();
    const int cols = juce::jmax (16, (int) area.getWidth());
    if (peakFor != smp || peakCols != cols)
    {
        peakFor = smp; peakCols = cols;
        peakMin.assign ((size_t) cols, 0); peakMax.assign ((size_t) cols, 0);
        const int n = smp->length();
        for (int c = 0; c < cols; ++c)
        {
            const int a = (int) ((juce::int64) n * c / cols), b = juce::jmax (a + 1, (int) ((juce::int64) n * (c + 1) / cols));
            float mn = 0, mx = 0;
            for (int ch = 0; ch < smp->buffer.getNumChannels(); ++ch)
            {
                auto r = juce::FloatVectorOperations::findMinAndMax (smp->buffer.getReadPointer (ch, a), juce::jmin (b, n) - a);
                mn = juce::jmin (mn, r.getStart()); mx = juce::jmax (mx, r.getEnd());
            }
            peakMin[(size_t) c] = mn; peakMax[(size_t) c] = mx;
        }
    }
    const float mid = area.getCentreY(), half = area.getHeight() * 0.47f;
    auto xOf = [&] (double pos) { return area.getX() + (float) (pos / smp->length()) * area.getWidth(); };
    // označeni dio (MARK): START i END
    if (s.markStart >= 0 && s.markEnd > s.markStart)
    {
        g.setColour (C (s.markOn ? 0x30ff8a3a : 0x14ff8a3a));
        g.fillRect (R (xOf (s.markStart), area.getY(), xOf (s.markEnd) - xOf (s.markStart), area.getHeight()));
    }
    juce::Path wave;
    for (int c = 0; c < cols; ++c)
    {
        const float x = area.getX() + (float) c * area.getWidth() / (float) cols;
        wave.addRectangle (x, mid - peakMax[(size_t) c] * half, juce::jmax (1.0f, area.getWidth() / (float) cols), juce::jmax (1.0f, (peakMax[(size_t) c] - peakMin[(size_t) c]) * half));
    }
    g.setColour (green.withAlpha (0.25f)); g.strokePath (wave, juce::PathStrokeType (3.0f * K));
    g.setColour (green); g.fillPath (wave);
    auto marker = [&] (int pos, const char* tag)
    {
        const float x = xOf (pos);
        g.setColour (C (0xffff8a3a));
        g.drawLine (x, area.getY(), x, area.getBottom(), 2.0f * K);
        juce::Path flag;
        flag.addTriangle (x, area.getY(), x + 14 * K, area.getY(), x, area.getY() + 14 * K);
        g.fillPath (flag);
        g.setFont (faceFont (14 * K));
        g.drawText (tag, R (x + 4 * K, area.getY() + 14 * K, 90 * K, 16 * K), juce::Justification::centredLeft, false);
    };
    if (s.markStart >= 0) marker (s.markStart, "START");
    if (s.markEnd > s.markStart) marker (s.markEnd, "END");
    if (s.playPos >= 0)
    {
        g.setColour (C (0xffffffff));
        g.drawLine (xOf (s.playPos), area.getY(), xOf (s.playPos), area.getBottom(), 2.0f * K);
    }
    crtText (g, s.info, L (30, 398, 750, 30), 20 * K, green);
}

// ---------------- kanal 2: step sekvencer ----------------
void Tv::paintSeq (juce::Graphics& g, const TvState& s, R scr)
{
    const float K = k();
    auto L = [&] (R r) { return R (scr.getX() + r.getX() * K, scr.getY() + r.getY() * K, r.getWidth() * K, r.getHeight() * K); };
    const C green (0xff7dff9a), dim (0xff1f4a2c), red (0xffff4a3a), amber (0xffffd080);
    crtText (g, "CH 02  PATTERN", L ({ 30, 14, 230, 30 }), 24 * K, green);
    crtText (g, "P" + juce::String (s.editPat + 1), L ({ 236, 14, 60, 30 }), 26 * K, patternColour (s.editPat));
    if (s.playing && s.playPat != s.editPat)
        crtText (g, juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6 P")) + juce::String (s.playPat + 1), L ({ 300, 14, 90, 30 }), 20 * K, patternColour (s.playPat));
    if (s.queuedPat >= 0)
        crtText (g, juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x92 P")) + juce::String (s.queuedPat + 1), L ({ 390, 14, 90, 30 }), 20 * K, patternColour (s.queuedPat));
    crtText (g, "BANK " + juce::String::charToString ((juce::juce_wchar) s.bank), L ({ 560, 14, 220, 30 }), 22 * K, amber, juce::Justification::centredRight);

    auto box = [&] (R r, const juce::String& t, bool on, C col)
    {
        auto b = L (r);
        g.setColour (on ? col.withAlpha (0.85f) : dim.withAlpha (0.7f));
        g.fillRoundedRectangle (b, 4 * K);
        g.setColour (on ? C (0xff020403) : green);
        g.setFont (faceFont (17 * K));
        g.drawText (t, b, juce::Justification::centred, false);
    };
    box (seqBoxes[0].r, s.playing ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xa0 STOP")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6 PLAY")), s.playing, green);
    box (seqBoxes[1].r, juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8f REC")), s.rec, red);
    box (seqBoxes[2].r, "CLR", false, green);
    box (seqBoxes[3].r, "LEN " + juce::String (s.len), false, green);
    box (seqBoxes[4].r, "<", false, green);
    crtText (g, "BPM " + juce::String (s.bpm, 1), L ({ 404, 52, 108, 32 }), 18 * K, amber, juce::Justification::centred);
    box (seqBoxes[5].r, ">", false, green);
    const int pages = juce::jmax (1, s.len / 16);
    box (seqBoxes[6].r, "<", false, green);
    crtText (g, "PAGE " + juce::String (s.page + 1) + "/" + juce::String (pages), L ({ 592, 52, 112, 32 }), 17 * K, green, juce::Justification::centred);
    box (seqBoxes[7].r, ">", false, green);

    // mreža: 8 redova (padovi trenutne banke) × 16 koraka trenutne stranice
    for (int row = 0; row < 8; ++row)
    {
        const float y = gridY + row * rowH;
        auto lr = L ({ labelX, y, gridX - labelX - 6, rowH - 5 });
        if (row == s.curRow) { g.setColour (C (0x30ffd080)); g.fillRect (lr); }
        crtText (g, juce::String::charToString ((juce::juce_wchar) s.bank) + juce::String (row + 1) + " " + s.rowNames[(size_t) row].substring (0, 7), lr,
                 15 * K, s.rowHas[(size_t) row] ? green : dim.brighter (0.6f));
        for (int c = 0; c < 16; ++c)
        {
            const int step = s.page * 16 + c;
            auto cr = L ({ gridX + c * cellW, y, cellW - 5, rowH - 5 });
            const int lvl = s.getStep ? s.getStep (row, step) : -1;
            const bool on = lvl >= 0;
            const bool beat = (c % 4) == 0;
            g.setColour (beat ? C (0xff173a22) : C (0xff0f2617));
            g.fillRect (cr);
            if (on)
            {
                // jačina koraka: svjetlina ćelije + bijeli stupić (puna = cijela visina)
                const float a = 1.0f - 0.22f * (float) lvl;
                g.setColour (green.withAlpha (a));
                g.fillRect (cr);
                g.setColour (green.withAlpha (0.3f * a)); g.drawRect (cr.expanded (1.5f * K), 1.5f * K);
                const float h = cr.getHeight() * (4 - lvl) / 4.0f;
                g.setColour (C (0xe0ffffff));
                g.fillRect (R (cr.getRight() - 6 * K, cr.getBottom() - h, 3.5f * K, h));
            }
            if (step == s.curStep) { g.setColour (C (0x80ffffff)); g.fillRect (cr); }
        }
    }
    // stranice i trenutni korak
    for (int p = 0; p < pages; ++p)
    {
        auto pr = L ({ gridX + p * 84.0f, 422, 78, 26 });
        const bool playingHere = s.curStep >= 0 && s.curStep / 16 == p;
        g.setColour (p == s.page ? green : (playingHere ? C (0xff3a7a4a) : dim));
        g.fillRect (pr);
        g.setColour (p == s.page ? C (0xff020403) : green);
        g.setFont (faceFont (15 * K));
        g.drawText (juce::String (p * 16 + 1) + "-" + juce::String (p * 16 + 16), pr, juce::Justification::centred, false);
    }
    crtText (g, s.curStep >= 0 ? juce::String (s.curStep + 1).paddedLeft ('0', 3) : juce::String ("---"), L ({ labelX, 422, 100, 26 }), 18 * K, s.rec ? red : amber);
}

// ---------------- SONG: 32 mjesta za patterne ----------------
static constexpr float songX = 14, songY = 98, songW = 98, songH = 78;

juce::Colour Tv::patternColour (int pat)
{
    static const C cols[8] { C (0xffff9a4a), C (0xff4ad8ff), C (0xffffe04a), C (0xffc08aff),
                             C (0xff7dff9a), C (0xffff6aa8), C (0xff6a9aff), C (0xffffc070) };
    return cols[(size_t) juce::jlimit (0, 7, pat)];
}

void Tv::paintSong (juce::Graphics& g, const TvState& s, R scr)
{
    const float K = k();
    auto L = [&] (R r) { return R (scr.getX() + r.getX() * K, scr.getY() + r.getY() * K, r.getWidth() * K, r.getHeight() * K); };
    const C green (0xff7dff9a), dim (0xff1f4a2c), amber (0xffffd080);
    crtText (g, "SONG", L ({ 30, 14, 200, 30 }), 26 * K, amber);
    int steps = 0, used = 0;
    for (int i = 0; i < 32; ++i) if (s.song[(size_t) i] >= 0) { steps += s.patLen[(size_t) s.song[(size_t) i]]; ++used; }
    const double sec = steps * 60.0 / juce::jmax (1.0, s.bpm) / 4.0;
    crtText (g, juce::String (used) + " PAT   " + juce::String ((int) sec / 60) + ":" + juce::String ((int) sec % 60).paddedLeft ('0', 2),
             L ({ 420, 14, 360, 30 }), 20 * K, green, juce::Justification::centredRight);

    auto box = [&] (R r, const juce::String& t, bool on)
    {
        auto b = L (r);
        g.setColour (on ? green.withAlpha (0.85f) : dim.withAlpha (0.7f));
        g.fillRoundedRectangle (b, 4 * K);
        g.setColour (on ? C (0xff020403) : green);
        g.setFont (faceFont (17 * K));
        g.drawText (t, b, juce::Justification::centred, false);
    };
    box (seqBoxes[0].r, s.playing ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xa0 STOP")) : juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb6 PLAY")), s.playing);
    box (seqBoxes[2].r, "CLR", false);
    box (seqBoxes[4].r, "<", false);
    crtText (g, "BPM " + juce::String (s.bpm, 1), L ({ 404, 52, 108, 32 }), 18 * K, amber, juce::Justification::centred);
    box (seqBoxes[5].r, ">", false);

    for (int i = 0; i < 32; ++i)
    {
        const int row = i / 8, col = i % 8;
        auto r = L ({ songX + col * songW, songY + row * songH, songW - 6, songH - 8 });
        const int p = s.song[(size_t) i];
        const bool here = i == s.songPos;
        if (p >= 0)
        {
            const auto pc = patternColour (p);
            g.setColour (pc.withAlpha (here ? 0.95f : 0.55f));
            g.fillRoundedRectangle (r, 5 * K);
            g.setColour (C (0xff020403));
            g.setFont (faceFont (24 * K));
            g.drawText ("P" + juce::String (p + 1), r.withTrimmedTop (8 * K), juce::Justification::centred, false);
            g.setFont (faceFont (12 * K, false));
            g.drawText (juce::String (s.patLen[(size_t) p]), r.reduced (6 * K, 4 * K), juce::Justification::bottomRight, false);
        }
        else
        {
            g.setColour (dim.withAlpha (0.55f));
            g.fillRoundedRectangle (r, 5 * K);
            g.setColour (dim.brighter (0.8f));
            g.setFont (faceFont (22 * K, false));
            g.drawText ("+", r, juce::Justification::centred, false);
        }
        g.setColour (p >= 0 ? C (0xff020403) : green.withAlpha (0.7f));
        g.setFont (faceFont (12 * K));
        g.drawText (juce::String (i + 1).paddedLeft ('0', 2), r.reduced (6 * K, 4 * K), juce::Justification::topLeft, false);
        if (here) { g.setColour (C (0xffffffff)); g.drawRoundedRectangle (r.expanded (2 * K), 6 * K, 2.5f * K); }
        // Ctrl + povlačenje: izvor je označen, a cilj pokazuje prozirnu kopiju
        if (i == s.dragFrom)
        {
            juce::Path dash; dash.addRoundedRectangle (r.expanded (3 * K), 7 * K);
            juce::Path dashed; const float pat[] { 6 * K, 4 * K };
            juce::PathStrokeType (2.0f * K).createDashedStroke (dashed, dash, pat, 2);
            g.setColour (C (0xffffffff)); g.fillPath (dashed);
        }
        if (i == s.dragOver && s.dragFrom >= 0 && i != s.dragFrom)
        {
            const int dp = s.song[(size_t) s.dragFrom];
            if (dp >= 0)
            {
                g.setColour (patternColour (dp).withAlpha (0.55f));
                g.fillRoundedRectangle (r, 5 * K);
                g.setColour (C (0xffffffff));
                g.setFont (faceFont (24 * K));
                g.drawText ("+P" + juce::String (dp + 1), r.withTrimmedTop (8 * K), juce::Justification::centred, false);
                g.drawRoundedRectangle (r.expanded (2 * K), 6 * K, 2.5f * K);
            }
        }
    }
    crtText (g, juce::String (juce::CharPointer_UTF8 ("lijevi klik: izbor patterna   \xc2\xb7   desni klik: prazno   \xc2\xb7   Ctrl + povuci: kopija")), L ({ 30, 420, 750, 28 }), 15 * K, green.withAlpha (0.8f));
}

// =========================================================================================
TvHit Tv::hitTest (juce::Point<float> p, int channel, bool songMode, int& a, int& b) const
{
    const auto l = toLocal (p);
    a = b = -1;
    for (const auto& t : tvButtons)
        if (l.getDistanceFrom ({ t.x, t.y }) <= t.r + 4) return t.hit;
    if (! glassLocal.contains (l)) return TvHit::None;
    const auto q = l - glassLocal.getPosition();
    if (songMode)
    {
        for (int i : { 0, 2, 4, 5 })
            if (seqBoxes[i].r.contains (q)) return seqBoxes[i].hit;
        if (q.x >= songX && q.y >= songY && q.x < songX + 8 * songW && q.y < songY + 4 * songH)
        {
            a = (int) ((q.y - songY) / songH) * 8 + (int) ((q.x - songX) / songW);
            return TvHit::SongSlot;
        }
        return TvHit::None;
    }
    if (channel != 1) return TvHit::None;
    for (const auto& sb : seqBoxes)
        if (sb.r.contains (q)) return sb.hit;
    if (q.y >= gridY && q.y < gridY + 8 * rowH)
    {
        const int row = (int) ((q.y - gridY) / rowH);
        if (q.x >= labelX && q.x < gridX - 4) { a = row; return TvHit::SeqRow; }
        if (q.x >= gridX && q.x < gridX + 16 * cellW) { a = row; b = (int) ((q.x - gridX) / cellW); return TvHit::SeqCell; }
    }
    if (q.y >= 422 && q.y < 448 && q.x >= gridX) { a = (int) ((q.x - gridX) / 84.0f); return TvHit::SeqPage; }
    return TvHit::None;
}
} // namespace rk
