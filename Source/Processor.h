#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

using Audio = std::shared_ptr<const juce::AudioBuffer<float>>;

struct Clip
{
    Audio audio;
    double rate = 44100.0;
    juce::Array<int> markers;
    int length() const { return audio != nullptr ? audio->getNumSamples() : 0; }
};

enum class Op { cut, copy, paste, erase, trim, normalise, gain, fadeIn, fadeOut, reverse, silence, removeDc, invert, denoise, limit };
enum class RecMode { now, onInput, onPlay };
enum class RecState { idle, armed, recording };

class SilenceProcessor : public juce::AudioProcessor,
                         public juce::ChangeBroadcaster,
                         private juce::Timer
{
public:
    SilenceProcessor();
    ~SilenceProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                        { return true; }
    const juce::String getName() const override            { return "Silence"; }
    bool acceptsMidi() const override                      { return false; }
    bool producesMidi() const override                     { return false; }
    double getTailLengthSeconds() const override           { return 0.0; }
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override                  {}
    const juce::String getProgramName (int) override       { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Message thread API
    Clip getClip() const;
    void apply (Op, int start, int end);
    void undo();
    void redo();
    void toggleMarker (int position);
    void autoSlice();
    void clearMarkers();
    void learnNoise (int start, int end);
    bool hasNoiseProfile() const          { return ! noiseProfile.empty(); }
    bool load (const juce::File&);
    bool save (const juce::File&, int start, int end) const;

    void record();
    void stopAll();
    void play (int start, int end);
    void finishRecordingIfAny();

    std::atomic<RecState> recState { RecState::idle };
    std::atomic<RecMode> recMode { RecMode::now };
    std::atomic<bool> playing { false }, looping { false }, overflowed { false };
    std::atomic<double> playPosition { 0.0 };
    std::atomic<float> thresholdDb { -48.0f }, gainDb { 0.0f }, denoiseAmount { 0.7f }, ceilingDb { -6.0f }, peak { 0.0f };
    std::atomic<int> recordedSamples { 0 };

private:
    void timerCallback() override;
    void drainFifo();
    void commit (Audio, double rate, juce::Array<int> markers);
    void publish (const Clip&);

    mutable juce::CriticalSection docLock;    // document (never taken by the audio thread)
    juce::SpinLock audioLock;                 // hand-over to the audio thread
    Clip clip;
    std::vector<Clip> undoStack, redoStack;
    Audio playing_;                           // guarded by audioLock
    double playingRate = 44100.0;
    int playStart = 0, playEnd = 0;
    juce::AudioBuffer<float> clipboard;
    std::vector<float> noiseProfile;

    juce::AbstractFifo fifo { 1 };
    juce::AudioBuffer<float> fifoData, take;
    int takeLength = 0;
    double hostRate = 44100.0;
    std::atomic<bool> stopRequested { false };
    bool sawTransport = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SilenceProcessor)
};
