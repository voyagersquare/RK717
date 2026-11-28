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
/** postavke izvoza pjesme */
struct ExportSettings
{
    bool wholeSong = true;       // false = samo trenutni pattern
    bool mp3 = false;            // false = WAV
    juce::File file;
    double sampleRate = 44100;
    int wavBits = 24;            // 16, 24, 32 (float)
    int mp3Kbps = 320;
    bool mono = false;
    int repeats = 1;
    double tailSec = 2.0;        // rep jeke / zvuka na kraju
    bool normalize = false;
    juce::String title, artist;
};
/** dijalog za izvoz (WAV / MP3); onExport se zove kad korisnik klikne Export */
void showExportDialog (const ExportSettings& defaults, bool mp3Available, int editPattern, bool songHasPatterns,
                       std::function<double (const ExportSettings&)> lengthSec, std::function<void (const ExportSettings&)> onExport);

/** action: 1 = nova kartica (mb), 2 = spremi u datoteku, 3 = učitaj iz datoteke, 4 = izvadi */
void showCardDialog (bool inserted, int mb, double usedSec, double capSec, std::function<void (int action, int mb)> cb);
} // namespace rk
