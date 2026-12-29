#include "../Source/Editor.h"
#include "../Source/Dsp.h"
#include <iostream>

static int failures = 0;
#define CHECK(x) do { if (! (x)) { std::cerr << "FAIL line " << __LINE__ << ": " #x "\n"; ++failures; } } while (false)

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    SilenceProcessor p;
    p.setRateAndBufferSizeDetails (48000, 480);
    p.prepareToPlay (48000, 480);
    juce::MidiBuffer midi;
    juce::Random random (1);

    // Record one second: noise first, then tone over noise
    p.record();
    for (int block = 0; block < 100; ++block)
    {
        juce::AudioBuffer<float> b (2, 480);
        for (int i = 0; i < 480; ++i)
        {
            const float tone = block >= 50 ? 0.5f * std::sin (0.05f * (float) (block * 480 + i)) : 0.0f;
            const float v = tone + 0.01f * (random.nextFloat() - 0.5f);
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }
        p.processBlock (b, midi);
    }
    p.stopAll();
    CHECK (p.getClip().length() == 48000);

    const auto before = p.getClip().audio->getRMSLevel (0, 0, 20000);
    p.learnNoise (0, 20000);
    p.apply (Op::denoise, 0, 0);
    CHECK (p.getClip().audio->getRMSLevel (0, 0, 20000) < before * 0.5f);
    CHECK (p.getClip().audio->getRMSLevel (0, 30000, 10000) > 0.3f);

    p.apply (Op::normalise, 0, 0);
    CHECK (std::abs (p.getClip().audio->getMagnitude (0, 48000) - 1.0f) < 0.001f);
    p.apply (Op::copy, 0, 1000);
    p.apply (Op::paste, 48000, 48000);
    CHECK (p.getClip().length() == 49000);
    p.apply (Op::cut, 0, 1000);
    CHECK (p.getClip().length() == 48000);
    p.undo();
    CHECK (p.getClip().length() == 49000);
    p.redo();
    p.apply (Op::trim, 0, 40000);
    CHECK (p.getClip().length() == 40000);
    p.apply (Op::silence, 0, 100);
    CHECK (p.getClip().audio->getMagnitude (0, 100) <= 0.0f);
    p.autoSlice();
    CHECK (p.getClip().markers.size() >= 1);

    // Project state round trip
    juce::MemoryBlock state;
    p.getStateInformation (state);
    SilenceProcessor q;
    q.setStateInformation (state.getData(), (int) state.getSize());
    CHECK (q.getClip().length() == 40000);
    CHECK (q.getClip().markers == p.getClip().markers);
    CHECK (std::abs (q.getClip().audio->getSample (0, 30000) - p.getClip().audio->getSample (0, 30000)) < 1.0e-7f);

    // WAV round trip with slice points
    const auto file = juce::File::createTempFile (".wav");
    CHECK (p.save (file, 0, 0));
    CHECK (q.load (file));
    CHECK (q.getClip().length() == 40000);
    CHECK (q.getClip().markers == p.getClip().markers);
    file.deleteFile();

    // Peak removal brings a spike under the ceiling and leaves distant audio alone
    {
        juce::AudioBuffer<float> b (1, 48000);
        for (int i = 0; i < 48000; ++i) b.setSample (0, i, 0.2f * std::sin (0.05f * (float) i));
        b.setSample (0, 1000, 1.0f);
        dsp::limit (b, 0, 48000, 48000.0, 0.5f);
        CHECK (b.getMagnitude (0, 48000) <= 0.5001f);
        CHECK (std::abs (b.getSample (0, 40000) - 0.2f * std::sin (0.05f * 40000.0f)) < 1.0e-4f);
    }
    // One-click noise removal without a learned profile
    {
        SilenceProcessor n;
        n.prepareToPlay (48000, 480);
        n.record();
        for (int block = 0; block < 100; ++block)
        {
            juce::AudioBuffer<float> b (2, 480);
            for (int i = 0; i < 480; ++i)
            {
                const float v = (block >= 50 ? 0.5f * std::sin (0.05f * (float) i) : 0.0f) + 0.01f * (random.nextFloat() - 0.5f);
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
            n.processBlock (b, midi);
        }
        n.stopAll();
        const float noisy = n.getClip().audio->getRMSLevel (0, 0, 20000);
        n.apply (Op::denoise, 0, 0);
        CHECK (n.getClip().audio->getRMSLevel (0, 0, 20000) < noisy * 0.5f);
        CHECK (n.getClip().audio->getRMSLevel (0, 30000, 10000) > 0.3f);
    }

    // Playback
    p.play (30000, 35000);
    juce::AudioBuffer<float> out (2, 480);
    out.clear();
    p.processBlock (out, midi);
    CHECK (out.getMagnitude (0, 480) > 0.1f);

    // Triggered recording ignores the leading silence
    p.recMode = RecMode::onInput;
    p.record();
    juce::AudioBuffer<float> in (2, 480);
    in.clear();
    p.processBlock (in, midi);
    in.setSample (0, 100, 0.5f);
    p.processBlock (in, midi);
    p.stopAll();
    CHECK (p.getClip().length() == 380);
    p.undo();

    if (argc > 1)
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
        const juce::File png (juce::String::fromUTF8 (argv[1]));
        png.deleteFile();
        juce::FileOutputStream stream (png);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    }
    std::cout << (failures == 0 ? "All tests passed\n" : "Tests failed\n");
    return failures == 0 ? 0 : 1;
}
