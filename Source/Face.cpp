#include "Face.h"
#include "BinaryData.h"

namespace rk
{
using R = juce::Rectangle<float>;
using C = juce::Colour;

namespace col
{
    const C body (0xff36373a), panel (0xff0d0d0e), red (0xffe8462a), redDim (0xff8f2a19),
            lcdOff (0xff3a2420), lcdOn (0xffff4a26), segOff (0xff2a120d), segOn (0xffff3f1c),
            legendOff (0xff4a4a4a), legendOn (0xffff5a30);
}

juce::Font faceFont (float h, bool bold, bool italic)
{
    // ugrađeni font (Liberation Sans, iste mjere kao Arial)
    static auto tBold = juce::Typeface::createSystemTypefaceFor (BinaryData::LiberationSansBold_ttf, (size_t) BinaryData::LiberationSansBold_ttfSize);
    static auto tReg  = juce::Typeface::createSystemTypefaceFor (BinaryData::LiberationSansRegular_ttf, (size_t) BinaryData::LiberationSansRegular_ttfSize);
    static auto tIt   = juce::Typeface::createSystemTypefaceFor (BinaryData::LiberationSansItalic_ttf, (size_t) BinaryData::LiberationSansItalic_ttfSize);
    const auto& tf = bold ? tBold : (italic ? tIt : tReg);
    return juce::Font (juce::FontOptions (tf).withHeight (h));
}

// više redova se crta red po red (drawFittedText s '\n' ruši JUCE 8.0.4)
static void lines (juce::Graphics& g, const juce::String& t, R r, juce::Justification j)
{
    const auto ls = juce::StringArray::fromLines (t);
    const float lh = g.getCurrentFont().getHeight() * 1.05f;
    const float total = lh * (float) ls.size();
    float y = j.testFlags (juce::Justification::top) ? r.getY()
            : j.testFlags (juce::Justification::bottom) ? r.getBottom() - total
            : r.getCentreY() - total * 0.5f;
    const auto hj = juce::Justification (j.getOnlyHorizontalFlags() | juce::Justification::verticallyCentred);
    for (const auto& l : ls)
    {
        if (l.isNotEmpty())
        {
            // sužavanje fonta kad red ne stane (bez drawFittedText — vidi gore)
            const auto f = g.getCurrentFont();
            const float w = juce::GlyphArrangement::getStringWidth (f, l);
            if (w > r.getWidth()) g.setFont (f.withHorizontalScale (f.getHorizontalScale() * r.getWidth() / w));
            g.drawText (l, R (r.getX(), y, r.getWidth(), lh), hj, false);
            g.setFont (f);
        }
        y += lh;
    }
}

static void text (juce::Graphics& g, const juce::String& t, R r, float h, C c, juce::Justification j = juce::Justification::centred, bool bold = true)
{
    g.setColour (c);
    g.setFont (faceFont (h, bold));
    lines (g, t, r, j);
}

static void glow (juce::Graphics& g, R r, float radius, float corner, C c)
{
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (c.withMultipliedAlpha (0.10f));
        g.fillRoundedRectangle (r.expanded (radius * i / 4.0f), corner + radius * i / 4.0f);
    }
}

Face::Face()
{
    auto set = [this] (Ctl c, float x, float y, float w, float h) { rects[(size_t) c] = { x, y, w, h }; };
    // gornji red: postavke
    set (SetPc, 22, 7, 58, 14); set (SetHelp, 92, 7, 58, 14);
    // ispod padova: SONG i PATTERN (iste tipke kao gornje)
    set (BtnSong, 56, 594, 62, 15); set (BtnPattern, 318, 594, 62, 15);
    set (PowerSwitch, 360, 8, 34, 11);
    // potenciometri
    set (KnobVolume, 54, 102, 54, 54);
    set (KnobControl, 370, 104, 54, 54);
    // efekti
    set (FxPitch, 160, 102, 52, 30); set (FxTime, 224, 102, 52, 30); set (FxDelay, 288, 102, 52, 30);
    set (FxFilter1, 160, 142, 52, 30); set (FxFilter2, 224, 142, 52, 30); set (FxRingMod, 288, 142, 52, 30);
    // zaslon
    set (ArrowDown, 220, 209, 43, 28); set (ArrowUp, 263, 209, 43, 28);
    set (Tap, 342, 198, 70, 52);
    const float mx[] { 52, 130, 204, 280, 356 };
    for (int i = 0; i < 5; ++i) set ((Ctl) (Mode1 + i), mx[i], 352, 60, 15);
    // funkcijske tipke
    const float fx[] { 44, 106, 166, 224, 284, 346, 400 };
    for (int i = 0; i < 7; ++i) set ((Ctl) (BtnDel + i), fx[i], 400, 46, 27);
    // padovi
    const float px[] { 40, 124, 208, 292 };
    for (int i = 0; i < 8; ++i) set ((Ctl) (Pad1 + i), px[i % 4], i < 4 ? 442.0f : 508.0f, 62, 52);
    set (BtnHold, 376, 442, 66, 50); set (BtnSource, 376, 508, 66, 50);
    set (MemCard, 200, 596, 100, 76);
    set (Mic, 400, 586, 50, 66);

    // točkice na kućištu (fiksno sjeme = uvijek isti uzorak)
    speckle = juce::Image (juce::Image::ARGB, 960, 1360, true);
    juce::Graphics sg (speckle);
    juce::Random rnd (717);
    for (int i = 0; i < 9000; ++i)
    {
        const float x = rnd.nextFloat() * 960, y = rnd.nextFloat() * 1360;
        const float sz = 0.8f + rnd.nextFloat() * 1.6f;
        const bool light = rnd.nextFloat() < 0.62f;
        sg.setColour (light ? C (0xffd8d8d4).withAlpha (0.25f + rnd.nextFloat() * 0.6f) : C (0xff121212).withAlpha (0.5f));
        sg.fillEllipse (x, y, sz, sz * (0.7f + rnd.nextFloat() * 0.6f));
    }
}

Ctl Face::hitTest (juce::Point<float> p) const
{
    for (int c = CtlCount - 1; c > CtlNone; --c)
    {
        auto r = rects[(size_t) c];
        if (c == KnobVolume || c == KnobControl) r = r.expanded (8);
        if (r.contains (p)) return (Ctl) c;
    }
    return CtlNone;
}

// ------------------------------------------------------------------------------------------
void Face::paintBody (juce::Graphics& g)
{
    R b (0, 0, W, H);
    juce::Path body; body.addRoundedRectangle (b, 14.0f);
    g.setGradientFill (juce::ColourGradient (C (0xff46474b), 0, 0, C (0xff2c2d30), 0, H, false));
    g.fillPath (body);
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (body);
        g.drawImage (speckle, b, juce::RectanglePlacement::stretchToFit);
        // svjetlo odozgo lijevo (kao lampa iznad stola) i tamniji donji desni dio
        g.setGradientFill (juce::ColourGradient (C (0x24ffffff), 60, 40, C (0x00ffffff), 380, 560, true));
        g.fillRect (b);
        g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, H * 0.55f, C (0x38000000), 0, H, false));
        g.fillRect (b);
    }
    // zaobljeni rub kućišta: svijetli gornji/lijevi, tamni donji/desni
    juce::Path rim; rim.addRoundedRectangle (b.reduced (1.5f), 13.0f);
    g.setGradientFill (juce::ColourGradient (C (0x55ffffff), 0, 0, C (0x00ffffff), 0, 60, false));
    g.strokePath (rim, juce::PathStrokeType (2.0f));
    g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, H - 80, C (0x90000000), 0, H, false));
    g.strokePath (rim, juce::PathStrokeType (3.0f));
    g.setColour (C (0x80000000)); g.drawRoundedRectangle (b.reduced (0.5f), 14.0f, 1.0f);
}

void Face::paintButton (juce::Graphics& g, Ctl c, const juce::String& t, int style, const FaceState& s, float fontH)
{
    auto r = rects[(size_t) c];
    const bool on = s.power && s.lit[(size_t) c];
    const bool down = s.pressed[(size_t) c];
    const float corner = style == 3 ? 3.0f : 4.0f;
    const float depth = style == 3 ? 2.5f : 3.5f;
    if (down) r = r.translated (0, depth - 1.0f);

    // meka sjena (svjetlo gore lijevo) i "debljina" gume
    const float lift = down ? 1.0f : depth;
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (C (0xff000000).withAlpha (0.12f));
        g.fillRoundedRectangle (r.translated (lift * 0.6f + 1.0f, lift + 1.5f).expanded ((float) i * 0.9f), corner + (float) i);
    }
    C side, top1, top2, txt;
    switch (style)
    {
        case 0: case 2: side = C (0xff74756d); top1 = C (0xffe2e3df); top2 = C (0xffc0c1bb); txt = C (0xff1b1b1b); break; // svijetla
        case 4:         side = C (0xff15181c); top1 = C (0xff4a515c); top2 = C (0xff343a43); txt = C (0xffe4e6ea); break; // SOURCE
        default:        side = C (0xff0b0b0c); top1 = C (0xff36373b); top2 = C (0xff222326); txt = col::red;      break; // tamna
    }
    if (on)
    {
        glow (g, r, 7.0f, corner, C (0xffff4a1a));
        if (style == 0 || style == 2) { top1 = C (0xffffd9cc); top2 = C (0xffffad93); side = C (0xff9a5442); }
        else { top1 = C (0xff6a281d); top2 = C (0xff3c1510); txt = C (0xffffc0a8); }
    }
    g.setColour (side); g.fillRoundedRectangle (r.translated (0, down ? 1.0f : depth), corner);
    g.setColour (side.darker (0.4f)); g.fillRoundedRectangle (r.translated (0, down ? 1.0f : depth).withTrimmedTop (r.getHeight() * 0.6f), corner);
    g.setGradientFill (juce::ColourGradient (top1, 0, r.getY(), top2, 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    g.setColour (C (0x40ffffff)); g.drawLine (r.getX() + corner, r.getY() + 0.7f, r.getRight() - corner, r.getY() + 0.7f, 0.9f);
    g.setGradientFill (juce::ColourGradient (C (0x22ffffff), r.getX(), r.getY(), C (0x00ffffff), r.getX() + r.getWidth() * 0.6f, r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    if (style == 5) { g.setColour (on ? C (0xffff6a3a) : C (0xff8a2a1a)); g.drawRoundedRectangle (r.reduced (1), corner, 2.0f); }
    if (t.isNotEmpty())
    {
        g.setColour (txt);
        g.setFont (faceFont (fontH));
        lines (g, t, r.reduced (2), juce::Justification::centred);
    }
}

void Face::paintPad (juce::Graphics& g, int i, const FaceState& s)
{
    const Ctl c = (Ctl) (Pad1 + i);
    auto r = rects[(size_t) c];
    const bool on = s.power && s.lit[(size_t) c];
    const bool down = s.pressed[(size_t) c];
    const float depth = 5.0f;
    if (down) r = r.translated (0, depth - 1.5f);
    const float lift = down ? 1.5f : depth;
    for (int k = 5; k >= 1; --k)
    {
        g.setColour (C (0xff000000).withAlpha (0.11f));
        g.fillRoundedRectangle (r.translated (lift * 0.7f + 1.5f, lift + 2.5f).expanded ((float) k * 1.2f), 5.0f + (float) k);
    }
    if (on) glow (g, r, 10.0f, 5, C (0xffff4a1a));
    const C sideC = on ? C (0xff8c4b3a) : C (0xff6f7068);
    g.setColour (sideC); g.fillRoundedRectangle (r.translated (0, lift), 5);
    g.setColour (sideC.darker (0.35f)); g.fillRoundedRectangle (r.translated (0, lift).withTrimmedTop (r.getHeight() * 0.55f), 5);
    const C t1 = on ? C (0xffffd6c7) : C (0xffe8e9e5), t2 = on ? C (0xffff9f80) : C (0xffc6c7c1);
    g.setGradientFill (juce::ColourGradient (t1, 0, r.getY(), t2, 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 5);
    g.setColour (C (0x70ffffff)); g.drawLine (r.getX() + 5, r.getY() + 0.8f, r.getRight() - 5, r.getY() + 0.8f, 1.2f);
    g.setGradientFill (juce::ColourGradient (C (0x30ffffff), r.getX(), r.getY(), C (0x00ffffff), r.getCentreX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, 5);
    g.setColour (C (0x30000000)); g.drawRoundedRectangle (r.reduced (0.4f), 5, 0.8f);
    if (s.padHas[(size_t) i])
    {
        g.setColour (C (0x55a02814));
        g.fillEllipse (r.getRight() - 9, r.getY() + 5, 4, 4);
    }
    g.setColour (C (0xff151515));
    g.setFont (faceFont (22.0f, false));
    g.drawText (juce::String (i + 1), r, juce::Justification::centred);
}

// potenciometar kao na originalu: crni rebrasti valjak, narančasta kapica i narančasta crta niz bok
void Face::paintKnob (juce::Graphics& g, juce::Point<float> c, float v)
{
    using MC = juce::MathConstants<float>;
    const float rad = 21.0f;      // polumjer valjka
    const float hgt = 11.0f;      // vidljiva visina boka (gledamo malo sprijeda)
    const float cap = rad * 0.66f;

    // skala: kratke narančaste crtice
    for (int i = 0; i <= 22; ++i)
    {
        const float a = juce::degreesToRadians (-135.0f + 270.0f * i / 22.0f);
        const float r0 = 34.0f, r1 = 38.0f;
        g.setColour (C (0xffff4a1e));
        g.drawLine (c.x + std::sin (a) * r0, c.y - std::cos (a) * r0, c.x + std::sin (a) * r1, c.y - std::cos (a) * r1, 1.8f);
    }

    // crna podloga (širi prsten oko dna)
    const float base = rad * 1.32f;
    g.setColour (C (0x70000000)); g.fillEllipse (c.x - base + 2, c.y - base + hgt * 0.6f + 3, base * 2, base * 2);
    g.setGradientFill (juce::ColourGradient (C (0xff2c2c30), c.x - base, c.y - base, C (0xff060607), c.x + base * 0.6f, c.y + base, true));
    g.fillEllipse (c.x - base, c.y - base + hgt * 0.55f, base * 2, base * 2);
    g.setColour (C (0x30ffffff)); g.drawEllipse (c.x - base, c.y - base + hgt * 0.55f, base * 2, base * 2, 0.8f);

    // sjena valjka na podlozi
    g.setColour (C (0x90000000)); g.fillEllipse (c.x - rad + 2, c.y - rad + hgt + 2, rad * 2, rad * 2);

    // bok valjka: rebra (vidi se donja polovica)
    {
        juce::Path side;
        side.addEllipse (c.x - rad, c.y - rad + hgt, rad * 2, rad * 2);
        side.addRectangle (c.x - rad, c.y, rad * 2, hgt);
        g.setColour (C (0xff0b0b0c)); g.fillPath (side);
        const int ribs = 24;
        for (int i = 0; i < ribs; ++i)
        {
            const float a0 = MC::pi * 0.5f + MC::pi * i / ribs, a1 = a0 + MC::pi / ribs;  // od desne do lijeve strane, preko prednje
            const float x0 = c.x + std::cos (a0) * rad, x1 = c.x + std::cos (a1) * rad;
            const float y0 = c.y + std::sin (a0) * rad, y1 = c.y + std::sin (a1) * rad;
            juce::Path rib;
            rib.startNewSubPath (x0, y0); rib.lineTo (x1, y1); rib.lineTo (x1, y1 + hgt); rib.lineTo (x0, y0 + hgt); rib.closeSubPath();
            // svjetlo s lijeva: lijeva rebra svjetlija, svako drugo rebro je utor
            const float light = juce::jlimit (0.0f, 1.0f, 0.5f - std::cos ((a0 + a1) * 0.5f) * 0.5f);
            const C base1 = (i & 1) ? C (0xff1d1d20) : C (0xff0d0d0e);
            g.setColour (base1.interpolatedWith (C (0xff5a5a60), light * ((i & 1) ? 0.55f : 0.2f)));
            g.fillPath (rib);
        }
        g.setGradientFill (juce::ColourGradient (C (0x00000000), 0, c.y, C (0x80000000), 0, c.y + rad + hgt, false));
        g.fillPath (side);
    }

    // gornja ploha valjka (crni rub oko kapice) s nazubljenim obodom
    for (int i = 0; i < 24; ++i)
    {
        juce::Path seg;
        const float a0 = MC::twoPi * i / 24.0f, a1 = a0 + MC::twoPi / 24.0f;
        seg.addPieSegment (c.x - rad, c.y - rad, rad * 2, rad * 2, a0, a1, 0.86f);
        const float light = 0.5f + 0.5f * std::cos (a0 + MC::pi * 0.3f);
        g.setColour (((i & 1) ? C (0xff2a2a2e) : C (0xff151517)).interpolatedWith (C (0xff707078), light * 0.35f));
        g.fillPath (seg);
    }
    const float ir = rad * 0.86f;
    g.setGradientFill (juce::ColourGradient (C (0xff38383d), c.x - ir * 0.5f, c.y - ir * 0.6f, C (0xff0c0c0e), c.x + ir * 0.6f, c.y + ir * 0.7f, true));
    g.fillEllipse (c.x - ir, c.y - ir, ir * 2, ir * 2);

    // narančasta crta pokazivača: preko vrha od kapice do ruba, pa niz bok ako je okrenuta prema nama
    const float ang = juce::degreesToRadians (-135.0f + 270.0f * v);
    const float sx = std::sin (ang), cy = -std::cos (ang);
    const C orange (0xffff5a1a);
    g.setColour (orange);
    g.drawLine (c.x + sx * cap * 0.9f, c.y + cy * cap * 0.9f, c.x + sx * rad, c.y + cy * rad, 3.0f);
    if (cy > 0.0f) // crta na boku valjka (vidljivom dijelu)
    {
        const float bx = c.x + sx * rad, by = c.y + cy * rad;
        g.setColour (orange.darker (0.15f));
        g.drawLine (bx, by, bx, by + hgt * juce::jmin (1.0f, cy * 1.6f), 3.0f);
    }

    // narančasta kapica: sjena, rub i sjajni vrh
    g.setColour (C (0x90000000)); g.fillEllipse (c.x - cap + 1, c.y - cap + 2, cap * 2, cap * 2);
    g.setColour (C (0xffc03c08)); g.fillEllipse (c.x - cap, c.y - cap + 1.2f, cap * 2, cap * 2);
    g.setGradientFill (juce::ColourGradient (C (0xffff9a5a), c.x - cap * 0.4f, c.y - cap * 0.5f, C (0xffef4a10), c.x + cap * 0.6f, c.y + cap * 0.8f, true));
    g.fillEllipse (c.x - cap, c.y - cap, cap * 2, cap * 2);
    g.setColour (C (0x50ffffff)); g.fillEllipse (c.x - cap * 0.55f, c.y - cap * 0.6f, cap * 0.7f, cap * 0.45f);
}

void Face::paintSeg (juce::Graphics& g, R r, const juce::String& str, bool on)
{
    static const char* polys[7] = {
        "5,1.5 19,1.5 16.5,4.5 7.5,4.5",
        "20.2,3.2 17.2,6 17.2,17.6 18.8,19 20.2,17.8",
        "20.2,22.2 18.8,21 17.2,22.4 17.2,34 20.2,36.8",
        "7.5,35.5 16.5,35.5 19,38.5 5,38.5",
        "3.8,22.2 5.2,21 6.8,22.4 6.8,34 3.8,36.8",
        "3.8,3.2 6.8,6 6.8,17.6 5.2,19 3.8,17.8",
        "6,20 7.5,18.5 16.5,18.5 18,20 16.5,21.5 7.5,21.5" };
    auto segsFor = [] (juce::juce_wchar ch) -> juce::String
    {
        switch (ch)
        {
            case '0': return "abcdef"; case '1': return "bc"; case '2': return "abdeg"; case '3': return "abcdg";
            case '4': return "bcfg"; case '5': return "acdfg"; case '6': return "acdefg"; case '7': return "abc";
            case '8': return "abcdefg"; case '9': return "abcdfg"; case '-': return "g"; case '_': return "d";
            case 'A': return "abcefg"; case 'b': return "cdefg"; case 'C': return "adef"; case 'c': return "deg";
            case 'd': return "bcdeg"; case 'E': return "adefg"; case 'F': return "aefg"; case 'G': return "acdef";
            case 'H': return "bcefg"; case 'h': return "cefg"; case 'i': return "c"; case 'I': return "ef";
            case 'J': return "bcde"; case 'L': return "def"; case 'n': return "ceg"; case 'o': return "cdeg";
            case 'O': return "abcdef"; case 'P': return "abefg"; case 'r': return "eg"; case 'S': return "acdfg";
            case 't': return "defg"; case 'U': return "bcdef"; case 'u': return "cde"; case 'y': return "bcdfg";
            default: return {};
        }
    };
    struct Ch { juce::juce_wchar c; bool dp; };
    juce::Array<Ch> chars;
    for (auto p = str.getCharPointer(); ! p.isEmpty(); ++p)
    {
        const auto c = *p;
        if (c == '.' && ! chars.isEmpty()) chars.getReference (chars.size() - 1).dp = true;
        else chars.add ({ c, false });
    }
    while (chars.size() < 3) chars.insert (0, { ' ', false });
    while (chars.size() > 3) chars.remove (0);

    for (int i = 0; i < 3; ++i)
    {
        const auto segs = on ? segsFor (chars[i].c) : juce::String();
        const auto tr = juce::AffineTransform::shear (-0.09f, 0).translated (r.getX() + i * 28.0f + 4.0f, r.getY());
        for (int s = 0; s < 7; ++s)
        {
            juce::Path p;
            auto pts = juce::StringArray::fromTokens (polys[s], " ", "");
            for (int k = 0; k < pts.size(); ++k)
            {
                const float x = pts[k].upToFirstOccurrenceOf (",", false, false).getFloatValue();
                const float y = pts[k].fromFirstOccurrenceOf (",", false, false).getFloatValue();
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            p.closeSubPath();
            p.applyTransform (tr);
            const bool lit = segs.containsChar ((juce::juce_wchar) ('a' + s));
            if (lit) { g.setColour (col::segOn.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (2.5f)); }
            g.setColour (lit ? col::segOn : col::segOff);
            g.fillPath (p);
        }
        const bool dp = on && chars[i].dp;
        g.setColour (dp ? col::segOn : col::segOff);
        g.fillEllipse (r.getX() + i * 28.0f + 4.0f + 22.3f - 1.5f - 37.5f * 0.09f, r.getY() + 37.5f - 1.5f, 3.0f, 3.0f);
    }
}

// ------------------------------------------------------------------------------------------
void Face::paint (juce::Graphics& g, const FaceState& s)
{
    // kućište s točkicama se ne mijenja: crta se jednom za svako mjerilo
    if (! bodyCache.isValid() || std::abs (bodyCacheScale - renderScale) > 0.0001f)
    {
        bodyCache = juce::Image (juce::Image::ARGB, juce::roundToInt (W * renderScale), juce::roundToInt (H * renderScale), true);
        juce::Graphics bg (bodyCache);
        bg.addTransform (juce::AffineTransform::scale (renderScale));
        paintBody (bg);
        bodyCacheScale = renderScale;
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (1.0f / renderScale));
        g.drawImageAt (bodyCache, 0, 0);
    }
    const auto red = col::red;

    // ---- gornji red: postavke + POWER ----
    paintButton (g, SetPc, {}, 3, s);    paintButton (g, SetHelp, {}, 3, s);
    const char* setLbl[] { "SNIMANJE\nS RA\xc4\x8c" "UNALA", "UPUTE" };
    for (int i = 0; i < 2; ++i)
    {
        auto r = rects[(size_t) (SetPc + i)];
        text (g, juce::CharPointer_UTF8 (setLbl[i]), R (r.getX() - 9, r.getBottom() + 2, r.getWidth() + 18, 21), 9.5f, red, juce::Justification::centredTop);
    }
    {
        auto r = rects[PowerSwitch];
        g.setColour (C (0xff111111)); g.fillRoundedRectangle (r, 3);
        auto knob = R (r.getX() + (s.power ? 18.0f : 2.0f), r.getY() + 1.5f, 14, 8);
        g.setGradientFill (juce::ColourGradient (C (0xff8a8a8a), 0, knob.getY(), C (0xff444444), 0, knob.getBottom(), false));
        g.fillRoundedRectangle (knob, 2);
        text (g, "OFF", R (r.getX() - 4, r.getBottom() + 2, 20, 8), 7.0f, red, juce::Justification::centredLeft);
        text (g, "ON", R (r.getRight() - 14, r.getBottom() + 2, 18, 8), 7.0f, red, juce::Justification::centredRight);
        g.setColour (red); g.drawLine (r.getX(), r.getBottom() + 10.5f, r.getRight(), r.getBottom() + 10.5f, 0.8f);
        text (g, "POWER", R (r.getX() - 6, r.getBottom() + 12, r.getWidth() + 12, 9), 7.5f, red);
        text (g, "DC IN 9V\n200mA", R (414, 8, 50, 18), 7.0f, red);
    }

    // ---- zaglavlje ----
    g.setColour (red);
    g.drawRoundedRectangle (21, 47, 16, 16, 2.0f, 2.5f);
    g.fillRoundedRectangle (25, 51, 8, 8, 1.0f);
    g.setFont (faceFont (28.0f).withHorizontalScale (1.12f));
    g.drawText ("RK", R (42, 40, 80, 30), juce::Justification::centredLeft);
    g.setFont (faceFont (21.0f, false, true));
    g.drawText ("Sampler", R (240, 42, 120, 26), juce::Justification::centredRight);
    g.setFont (faceFont (21.0f));
    g.drawText ("RK-717", R (368, 42, 92, 26), juce::Justification::centredLeft);

    // ---- VOLUME ----
    auto panel = [&g] (R r)
    {
        g.setColour (C (0x30ffffff)); g.fillRoundedRectangle (r.translated (0, 1), 6);
        g.setColour (col::panel); g.fillRoundedRectangle (r, 6);
    };
    panel (R (20, 72, 122, 112));
    text (g, "VOLUME", R (20, 76, 122, 14), 13.0f, red);
    paintKnob (g, rects[KnobVolume].getCentre(), s.volume);
    text (g, "MIN", R (30, 162, 24, 10), 8.5f, red);
    text (g, "MAX", R (108, 162, 26, 10), 8.5f, red);

    // ---- EFFECTS / CONTROL ----
    panel (R (148, 72, 312, 118));
    text (g, "EFFECTS", R (190, 76, 120, 14), 13.0f, red);
    text (g, "CONTROL", R (352, 76, 90, 14), 13.0f, red);
    g.setColour (col::redDim); g.fillRect (156.0f, 95.0f, 296.0f, 1.0f);
    paintButton (g, FxPitch, "PITCH", 0, s); paintButton (g, FxTime, "TIME", 0, s); paintButton (g, FxDelay, "DELAY", 0, s);
    paintButton (g, FxFilter1, "\nFILTER 1", 0, s); paintButton (g, FxFilter2, "\nFILTER 2", 0, s); paintButton (g, FxRingMod, "RING\nMOD", 0, s);
    // ikone filtara
    for (int i = 0; i < 2; ++i)
    {
        auto r = rects[(size_t) (FxFilter1 + i)].translated (0, s.pressed[(size_t) (FxFilter1 + i)] ? 1.0f : 0.0f);
        juce::Path p;
        const float x = r.getCentreX() - 13, y = r.getY() + 6;
        if (i == 0) { p.startNewSubPath (x, y + 2); p.lineTo (x + 17, y + 2); p.quadraticTo (x + 21, y - 1, x + 23, y + 8); p.lineTo (x + 27, y + 8); }
        else { p.startNewSubPath (x, y + 8); p.quadraticTo (x + 4, y + 8, x + 7, y + 2); p.lineTo (x + 19, y + 2); p.quadraticTo (x + 22, y - 1, x + 24, y + 8); p.lineTo (x + 27, y + 8); }
        g.setColour (C (0xff222222)); g.strokePath (p, juce::PathStrokeType (1.3f));
    }
    paintKnob (g, rects[KnobControl].getCentre(), s.control);
    {
        auto kc = rects[KnobControl].getCentre();
        text (g, juce::CharPointer_UTF8 ("\xe2\x80\x93"), R (kc.x - 36, kc.y + 26, 14, 12), 11.0f, red);
        text (g, "+", R (kc.x + 22, kc.y + 26, 14, 12), 11.0f, red);
        const bool pk = s.power && s.peak;
        if (pk) { g.setColour (C (0x88ff3a1a)); g.fillEllipse (366, 175, 13, 13); }
        text (g, "PEAK", R (334, 175, 30, 10), 8.0f, red, juce::Justification::centredLeft);
        juce::Path tri; tri.addTriangle (368, 185, 372.5f, 177, 377, 185);
        g.setColour (pk ? C (0xffff3a1a) : C (0xff5a1a10)); g.fillPath (tri);
        text (g, "REC\nLEVEL", R (380, 165, 36, 22), 9.0f, red);
    }

    // ---- zaslon ----
    {
        R d (20, 198, 440, 150);
        g.setColour (C (0x30ffffff)); g.fillRoundedRectangle (d.translated (0, 1.2f), 5);
        g.setColour (C (0xa0000000)); g.fillRoundedRectangle (d.translated (0, -1.0f), 5);
        g.setGradientFill (juce::ColourGradient (C (0xff16161a), 0, d.getY(), C (0xff070708), 0, d.getBottom(), false));
        g.fillRoundedRectangle (d, 5);
        text (g, "BPM", R (98, 206, 40, 16), 13.0f, red, juce::Justification::centredLeft);
        // Mute Group trenutnog pada (lijevo ispod BPM)
        {
            const bool on = s.power && s.muteGroup > 0;
            const juce::String t = "grp:" + (s.muteGroup > 0 ? juce::String (s.muteGroup) : juce::String ("-"));
            if (on) text (g, t, R (39, 226, 80, 20), 16.0f, col::legendOn.withAlpha (0.35f), juce::Justification::centredLeft);
            text (g, t, R (40, 227, 80, 18), 16.0f, on ? col::legendOn : col::legendOff, juce::Justification::centredLeft);
        }
        paintSeg (g, R (128, 206, 86, 40), s.display, s.power);
        paintButton (g, ArrowDown, juce::CharPointer_UTF8 ("\xe2\x96\xbc"), 1, s, 11.0f);
        paintButton (g, ArrowUp, juce::CharPointer_UTF8 ("\xe2\x96\xb2"), 1, s, 11.0f);
        g.setColour (C (0xff555555)); g.fillRect (263.0f, 214.0f, 1.0f, 18.0f);
        FaceState tapState = s;
        tapState.lit[Tap] = s.tapBeat;
        paintButton (g, Tap, "TAP", 5, tapState, 13.0f);
        g.setColour (col::redDim); g.fillRect (80.0f, 270.0f, 332.0f, 1.0f);
        g.setColour (C (0xff0b0b0c)); g.fillRect (182.0f, 262.0f, 126.0f, 16.0f);
        g.setColour (red); g.fillRoundedRectangle (186, 263, 42, 14, 2);
        text (g, "BANK", R (186, 263, 42, 14), 11.0f, C (0xff111111));
        for (int i = 0; i < 4; ++i)
        {
            const bool on = s.power && s.bank == 'A' + i && ! s.bankBlink;
            text (g, juce::String::charToString ((juce::juce_wchar) ('A' + i)), R (234.0f + i * 18.0f, 262, 14, 16), 13.0f, on ? col::lcdOn : col::lcdOff);
        }
        auto ind = [&] (const char* t, float x, float y, bool on)
        {
            on = on && s.power;
            if (on) text (g, t, R (x - 1, y - 1, 80, 12), 8.5f, col::legendOn.withAlpha (0.35f), juce::Justification::centredLeft);
            text (g, t, R (x, y, 80, 10), 8.5f, on ? col::legendOn : col::legendOff, juce::Justification::centredLeft);
        };
        ind ("HI-FI", 76, 284, s.quality == 0); ind ("STANDARD", 76, 300, s.quality == 1);
        ind ("LO-FI 1", 76, 316, s.quality == 2); ind ("LO-FI 2", 76, 332, s.quality == 3);
        ind ("MONO", 154, 316, ! s.stereo); ind ("STEREO", 154, 332, s.stereo);
        ind ("TRIGGER", 224, 316, ! s.gate); ind ("GATE", 224, 332, s.gate);
        ind ("LOOP", 298, 316, s.loop); ind ("ONE SHOT", 298, 332, ! s.loop);
        ind ("NORMAL", 368, 316, ! s.reverse); ind ("REVERSE", 368, 332, s.reverse);
    }
    // sjaj stakla preko zaslona: odraz svjetla i prozora, kao da se nešto ogleda u njemu
    {
        R d (20, 198, 440, 150);
        juce::Graphics::ScopedSaveState ss (g);
        juce::Path clip; clip.addRoundedRectangle (d, 5);
        g.reduceClipRegion (clip);
        for (auto c : { ArrowDown, ArrowUp, Tap }) g.excludeClipRegion (rects[(size_t) c].expanded (1.0f, 4.0f).toNearestInt());
        // široki dijagonalni odsjaj lampe
        g.setGradientFill (juce::ColourGradient (C (0x2effffff), d.getX(), d.getY(), C (0x00ffffff), d.getX() + 190, d.getY() + 150, false));
        g.fillRect (d);
        // odraz prozora: dvije kose svijetle trake
        juce::Path band1, band2;
        band1.addQuadrilateral (250, 198, 318, 198, 236, 348, 168, 348);
        band2.addQuadrilateral (332, 198, 352, 198, 270, 348, 250, 348);
        g.setGradientFill (juce::ColourGradient (C (0x1cffffff), 0, 198, C (0x05ffffff), 0, 348, false));
        g.fillPath (band1);
        g.setGradientFill (juce::ColourGradient (C (0x14ffffff), 0, 198, C (0x03ffffff), 0, 348, false));
        g.fillPath (band2);
        // mrlja svjetla gore desno
        g.setGradientFill (juce::ColourGradient (C (0x1affffff), 420, 206, C (0x00ffffff), 420, 266, true));
        g.fillEllipse (370, 186, 100, 60);
        // unutarnja sjena gornjeg ruba i svijetla linija donjeg ruba (udubljeno staklo)
        g.setGradientFill (juce::ColourGradient (C (0x90000000), 0, d.getY(), C (0x00000000), 0, d.getY() + 7, false));
        g.fillRect (d.withHeight (7));
        g.setColour (C (0x22ffffff)); g.drawLine (d.getX() + 6, d.getBottom() - 1.0f, d.getRight() - 6, d.getBottom() - 1.0f, 1.0f);
    }
    g.setColour (C (0x55ffffff)); g.drawLine (26, 198.6f, 454, 198.6f, 0.8f);

    for (int i = 0; i < 5; ++i) paintButton (g, (Ctl) (Mode1 + i), {}, 3, s);

    // ---- natpisi i funkcijske tipke ----
    text (g, "SAMPLING", R (94, 375, 72, 10), 8.5f, red); text (g, "START / STOP", R (94, 385, 72, 9), 7.5f, red);
    text (g, "START /", R (160, 375, 60, 10), 8.5f, red); text (g, "END POINT", R (160, 385, 60, 9), 7.5f, red);
    text (g, "CURRENT\nPAD", R (276, 374, 62, 22), 8.5f, red);
    text (g, "BANK", R (372, 372, 46, 11), 8.5f, red);
    g.setColour (red); g.fillRect (346.0f, 385.0f, 100.0f, 1.0f);
    text (g, "INT", R (352, 388, 34, 9), 8.0f, red); text (g, "CARD", R (404, 388, 40, 9), 8.0f, red);
    paintButton (g, BtnDel, "DEL", 2, s, 9.5f); paintButton (g, BtnRec, "REC", 2, s, 9.5f); paintButton (g, BtnMark, "MARK", 2, s, 9.5f);
    paintButton (g, BtnCancel, "CANCEL", 1, s, 8.5f); paintButton (g, BtnRemain, "REMAIN", 1, s, 8.5f);
    paintButton (g, BtnAB, "A/B", 1, s, 9.5f); paintButton (g, BtnCD, "C/D", 1, s, 9.5f);

    // ---- padovi ----
    for (int i = 0; i < 8; ++i) paintPad (g, i, s);
    paintButton (g, BtnHold, "HOLD", 1, s, 13.0f);
    paintButton (g, BtnSource, "SOURCE", 4, s, 11.0f);

    // ---- donji rub ----
    {
        // SONG / PATTERN: kad su uključeni, crveni svijetleći rub koji titra u ritmu (kao TAP)
        FaceState plain = s;
        plain.lit[BtnSong] = plain.lit[BtnPattern] = false;
        for (auto c : { BtnSong, BtnPattern })
        {
            paintButton (g, c, {}, 3, plain);
            if (! (s.power && s.lit[(size_t) c])) continue;
            auto r = rects[(size_t) c].translated (0, s.pressed[(size_t) c] ? 1.5f : 0.0f);
            if (s.tapBeat) glow (g, r, 8.0f, 3.0f, C (0xffff4a1a));
            g.setColour (s.tapBeat ? C (0xffff6a3a) : C (0xffc0361f));
            g.drawRoundedRectangle (r.reduced (0.8f), 3.0f, 2.0f);
            g.setColour (C (0xffff4a1a).withAlpha (s.tapBeat ? 0.35f : 0.15f));
            g.fillRoundedRectangle (r.reduced (2.0f), 2.0f);
        }
    }
    text (g, "SONG", R (rects[BtnSong].getX() - 10, rects[BtnSong].getBottom() + 4, rects[BtnSong].getWidth() + 20, 11), 9.5f, red);
    text (g, "PATTERN", R (rects[BtnPattern].getX() - 10, rects[BtnPattern].getBottom() + 4, rects[BtnPattern].getWidth() + 20, 11), 9.5f, red);
    text (g, "MEMORY CARD", R (190, 598, 120, 11), 9.0f, red);
    juce::Path tri; tri.addTriangle (245, 611, 255, 611, 250, 617);
    g.setColour (red); g.fillPath (tri);
    g.setColour (s.cardIn ? C (0xffc7a659) : C (0xff0b0b0b));
    g.fillRoundedRectangle (206, 664, 88, 5, 2);
    text (g, "MIC", R (400, 588, 50, 11), 9.0f, red);
    for (int i = 0; i < 9; ++i)
    {
        g.setColour (s.power && s.inputActive ? C (0xff2a1410) : C (0xff111111));
        g.fillRoundedRectangle (410, 604.0f + i * 5.0f, 30, 2.4f, 1.0f);
    }
}
} // namespace rk
