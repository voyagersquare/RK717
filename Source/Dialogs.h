#pragma once
// RK-717 — prozori: AUDIO / ASIO postavke, MIDI postavke, upute, memorijska kartica.
#include <juce_audio_utils/juce_audio_utils.h>
#include <functional>

namespace rk
{
class MainComponent;
void showAudioSettings (juce::AudioDeviceManager& dm, std::function<void()> onChange);
void showMidiSettings (MainComponent& mc);
void showHelp();
/** action: 1 = nova kartica (mb), 2 = spremi u datoteku, 3 = učitaj iz datoteke, 4 = izvadi */
void showCardDialog (bool inserted, int mb, double usedSec, double capSec, std::function<void (int action, int mb)> cb);
} // namespace rk
