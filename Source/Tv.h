#pragma once
// RK-717 — stari CRT televizor na stolu: kanal 1 = valni oblik pada, kanal 2 = step sekvencer.
#include <juce_gui_basics/juce_gui_basics.h>
#include "Engine.h"
#include <functional>

namespace rk
{
struct TvState
{
    bool power = true;
    int channel = 0;                 // 0 = WAVE, 1 = SEQ
    // WAVE
    SampleData::Ptr sample;
    juce::String padName, info;
    int markStart = -1, markEnd = -1;
    bool markOn = false;
    double playPos = -1;
    // SEQ
    int len = 16, page = 0, curStep = -1;
    bool playing = false, rec = false;
    double bpm = 120;
    char bank = 'A';
    int curRow = 0;
    std::array<juce::String, 8> rowNames;
    std::array<bool, 8> rowHas {};
    /** -1 = korak isključen, inače jačina 0 (puna) … 3 (najtiše) */
    std::function<int (int row, int step)> getStep;
    // patterni i pjesma
    int editPat = 0, playPat = 0, queuedPat = -1;
    bool songMode = false;
    std::array<int, 32> song {};
    int songPos = -1;
    std::array<int, 8> patLen {};
    std::array<bool, 8> patHas {};
    // Ctrl + povlačenje u pjesmi: kopija patterna s mjesta dragFrom na mjesto dragOver
    int dragFrom = -1, dragOver = -1;
    // OSD (npr. VOLUME traka)
    juce::String osd;
    float osdLevel = -1;
};

enum class TvHit
{
    None, Power, Menu, VolDown, VolUp, ChDown, ChUp, Standby,
    SeqPlay, SeqRec, SeqClear, SeqLen, SeqBpmDown, SeqBpmUp, SeqPagePrev, SeqPageNext, SeqCell, SeqRow, SeqPage,
    SongSlot
};

class Tv
{
public:
    /** front = prednja strana kućišta (1000 × 660 jedinica televizora) u koordinatama prozora */
    void setFront (juce::Rectangle<float> front) { fr = front; }
    juce::Rectangle<float> getFront() const { return fr; }
    /** cijeli televizor sa sjenom (za ponovno crtanje) */
    juce::Rectangle<int> getArea() const;
    /** samo staklo ekrana (za česta osvježavanja) */
    juce::Rectangle<int> getScreenArea() const;

    /** kućište, tipke, zvučnik, postolje i sjena — crta se jednom u sliku stola */
    void paintCabinet (juce::Graphics& g, bool flat = false) const;   // flat: ugrađen u panel (bez gornje plohe i postolja)
    /** ekran (sadržaj, sjaj stakla) i lampica */
    void paintScreen (juce::Graphics& g, const TvState& s);

    TvHit hitTest (juce::Point<float> p, int channel, bool songMode, int& a, int& b) const;
    /** boja patterna P1–P8 (ista na televizoru i u izborniku) */
    static juce::Colour patternColour (int pat);

private:
    juce::Point<float> pt (float x, float y) const { return { fr.getX() + x * k(), fr.getY() + y * k() }; }
    juce::Rectangle<float> rc (float x, float y, float w, float h) const { return { fr.getX() + x * k(), fr.getY() + y * k(), w * k(), h * k() }; }
    float k() const { return fr.getWidth() / 1000.0f; }
    juce::Point<float> toLocal (juce::Point<float> p) const { return { (p.x - fr.getX()) / k(), (p.y - fr.getY()) / k() }; }

    void paintWave (juce::Graphics& g, const TvState& s, juce::Rectangle<float> scr);
    void paintSeq (juce::Graphics& g, const TvState& s, juce::Rectangle<float> scr);
    void paintSong (juce::Graphics& g, const TvState& s, juce::Rectangle<float> scr);

    juce::Rectangle<float> fr { 0, 0, 1000, 660 };

    // predmemorija valnog oblika
    const SampleData* peakFor = nullptr;
    int peakCols = 0;
    std::vector<float> peakMin, peakMax;
};
} // namespace rk
