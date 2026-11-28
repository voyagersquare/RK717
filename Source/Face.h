#pragma once
// RK-717 — crtanje prednje ploče uređaja (u "jedinicama ploče" 480 × 680) i raspored kontrola.
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

namespace rk
{
enum Ctl
{
    CtlNone = 0,
    KnobVolume, KnobControl,
    FxPitch, FxTime, FxDelay, FxFilter1, FxFilter2, FxRingMod,
    ArrowDown, ArrowUp, Tap,
    Mode1, Mode2, Mode3, Mode4, Mode5,
    BtnDel, BtnRec, BtnMark, BtnCancel, BtnRemain, BtnAB, BtnCD,
    Pad1, Pad2, Pad3, Pad4, Pad5, Pad6, Pad7, Pad8,
    BtnHold, BtnSource,
    MemCard, Mic,
    SetPc, SetHelp, PowerSwitch,
    BtnSong, BtnPattern,
    CtlCount
};

struct FaceState
{
    bool power = false;
    juce::String display = "   ";
    std::array<bool, CtlCount> lit {};      // tipka svijetli
    std::array<bool, CtlCount> pressed {};  // tipka je pritisnuta
    std::array<bool, 8> padHas {};          // pad ima sempl
    char bank = 'A';
    bool bankBlink = false;
    // indikatori na zaslonu
    int quality = 0; bool stereo = true, gate = false, loop = false, reverse = false;
    float volume = 0.7f, control = 0.5f;
    bool peak = false, cardIn = false, inputActive = false, tapBeat = false;
    int muteGroup = 0;   // Mute Group trenutnog pada (0 = bez grupe)
};

class Face
{
public:
    static constexpr float W = 480.0f, H = 680.0f;

    Face();
    void paint (juce::Graphics& g, const FaceState& s);
    /** mjerilo slike u koju se crta (za predmemoriju kućišta) */
    void setRenderScale (float sc) { renderScale = sc; }
    Ctl hitTest (juce::Point<float> p) const;
    juce::Rectangle<float> bounds (Ctl c) const { return rects[(size_t) c]; }

private:
    void paintBody (juce::Graphics& g);
    void paintButton (juce::Graphics& g, Ctl c, const juce::String& text, int style, const FaceState& s, float fontH = 9.0f);
    void paintPad (juce::Graphics& g, int i, const FaceState& s);
    void paintKnob (juce::Graphics& g, juce::Point<float> c, float v);
    void paintSeg (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, bool on);

    std::array<juce::Rectangle<float>, CtlCount> rects;
    juce::Image speckle, bodyCache;
    float renderScale = 1.0f, bodyCacheScale = 0.0f;
};

juce::Font faceFont (float h, bool bold = true, bool italic = false);
} // namespace rk
