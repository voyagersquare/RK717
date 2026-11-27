#include "Storage.h"

namespace rk
{
juce::File dataDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("RK-717");
    d.createDirectory();
    return d;
}

juce::File samplesDir()
{
    auto d = dataDir().getChildFile ("Samples");
    d.createDirectory();
    return d;
}

bool readAudio (const juce::File& f, juce::AudioBuffer<float>& out, double& sr, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) { error = "Format nije podržan"; return false; }
    if (r->lengthInSamples <= 0 || r->lengthInSamples > (juce::int64) r->sampleRate * 60 * 20) { error = "Datoteka je prazna ili preduga"; return false; }
    const int ch = juce::jmin (2, (int) r->numChannels);
    out.setSize (ch, (int) r->lengthInSamples);
    r->read (&out, 0, (int) r->lengthInSamples, 0, true, ch > 1);
    sr = r->sampleRate;
    return true;
}

bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& buf, double sr, int bits)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), sr, (unsigned int) buf.getNumChannels(), bits, {}, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
}
} // namespace rk
