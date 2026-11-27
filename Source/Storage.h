#pragma once
// RK-717 — datoteke: WAV/MP3/… učitavanje, WAV zapis, mape s podacima.
#include <juce_audio_formats/juce_audio_formats.h>

namespace rk
{
/** Documents/RK-717 (stvara se po potrebi). */
juce::File dataDir();
/** Documents/RK-717/Samples — semplovi banaka A–D kao WAV. */
juce::File samplesDir();
/** Učitava bilo koju podržanu audio datoteku (WAV, AIFF, FLAC, OGG, MP3). */
bool readAudio (const juce::File& f, juce::AudioBuffer<float>& out, double& sr, juce::String& error);
/** Zapisuje 16-bitni WAV. */
bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& buf, double sr, int bits = 16);
} // namespace rk
