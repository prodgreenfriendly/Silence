#include "Processor.h"
#include "Dsp.h"

static constexpr int maxMinutes = 30;
static constexpr int64_t maxEmbeddedBytes = 64 * 1024 * 1024;
static constexpr int64_t maxUndoBytes = 512 * 1024 * 1024;

static juce::File silenceFolder (const char* sub)
{
    auto f = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("Silence").getChildFile (sub);
    f.createDirectory();
    return f;
}

SilenceProcessor::SilenceProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    startTimerHz (30);
}

SilenceProcessor::~SilenceProcessor() { stopTimer(); }

bool SilenceProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return out == l.getMainInputChannelSet()
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void SilenceProcessor::prepareToPlay (double rate, int)
{
    finishRecordingIfAny();
    const juce::ScopedLock sl (docLock);
    const juce::SpinLock::ScopedLockType al (audioLock);
    hostRate = rate;
    const int size = (int) (rate * 10.0);
    fifoData.setSize (2, size);
    fifo.setTotalSize (size);
}

static float hermite (const float* d, int n, double pos)
{
    const int i = (int) pos;
    const float t = (float) (pos - i);
    const float a = d[juce::jmax (0, i - 1)], b = d[i], c = d[juce::jmin (n - 1, i + 1)], e = d[juce::jmin (n - 1, i + 2)];
    const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * e, c3 = 0.5f * (e - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
}

void SilenceProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, getTotalNumInputChannels(), buffer.getNumChannels());
    if (numSamples == 0 || numChannels == 0) return;

    const float level = buffer.getMagnitude (0, numSamples);
    peak = juce::jmax (level, peak.load() * 0.92f);

    auto state = recState.load();
    if (state != RecState::idle)
    {
        int offset = 0;
        bool transport = false;
        if (auto* head = getPlayHead())
            if (auto position = head->getPosition())
                transport = position->getIsPlaying();

        if (state == RecState::armed)
        {
            bool go = recMode.load() == RecMode::now;
            if (recMode.load() == RecMode::onPlay) go = transport;
            if (recMode.load() == RecMode::onInput)
            {
                const float threshold = juce::Decibels::decibelsToGain (thresholdDb.load());
                for (; offset < numSamples && ! go; ++offset)
                    for (int ch = 0; ch < numChannels; ++ch)
                        go = go || std::abs (buffer.getSample (ch, offset)) >= threshold;
                if (go) --offset;
            }
            if (go)
            {
                auto expected = RecState::armed;
                if (recState.compare_exchange_strong (expected, RecState::recording))
                    state = RecState::recording;
                sawTransport = transport;
            }
        }

        if (state == RecState::recording)
        {
            if (recMode.load() == RecMode::onPlay && sawTransport && ! transport)
                stopRequested = true;
            else
            {
                const int wanted = numSamples - offset;
                const auto scope = fifo.write (wanted);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const int source = juce::jmin (ch, numChannels - 1);
                    if (scope.blockSize1 > 0)
                        fifoData.copyFrom (ch, scope.startIndex1, buffer, source, offset, scope.blockSize1);
                    if (scope.blockSize2 > 0)
                        fifoData.copyFrom (ch, scope.startIndex2, buffer, source, offset + scope.blockSize1, scope.blockSize2);
                }
                if (scope.blockSize1 + scope.blockSize2 < wanted) overflowed = true;
            }
        }
    }

    if (! playing.load()) return;
    const juce::SpinLock::ScopedTryLockType lock (audioLock);
    if (! lock.isLocked() || playing_ == nullptr) return;

    const int total = playing_->getNumSamples();
    const int end = juce::jmin (playEnd, total);
    const double step = playingRate / hostRate;
    double pos = playPosition.load();

    for (int i = 0; i < numSamples; ++i)
    {
        if (pos >= end)
        {
            if (looping.load() && end > playStart) pos = playStart;
            else { playing = false; break; }
        }
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.addSample (ch, i, hermite (playing_->getReadPointer (juce::jmin (ch, playing_->getNumChannels() - 1)), total, pos));
        pos += step;
    }
    playPosition = pos;
}

void SilenceProcessor::drainFifo()
{
    const juce::ScopedLock sl (docLock);
    const int ready = fifo.getNumReady();
    if (ready == 0) return;

    const int limit = (int) (hostRate * 60.0 * maxMinutes);
    if (takeLength + ready > take.getNumSamples())
        take.setSize (2, juce::jmax (takeLength + ready, take.getNumSamples() * 2, (int) hostRate * 30), true, true);

    const auto scope = fifo.read (ready);
    for (int ch = 0; ch < 2; ++ch)
    {
        if (scope.blockSize1 > 0) take.copyFrom (ch, takeLength, fifoData, ch, scope.startIndex1, scope.blockSize1);
        if (scope.blockSize2 > 0) take.copyFrom (ch, takeLength + scope.blockSize1, fifoData, ch, scope.startIndex2, scope.blockSize2);
    }
    takeLength += ready;
    recordedSamples = takeLength;
    if (takeLength >= limit) stopRequested = true;
}

void SilenceProcessor::timerCallback()
{
    drainFifo();
    if (stopRequested.exchange (false)) finishRecordingIfAny();
}

void SilenceProcessor::record()
{
    stopAll();
    const juce::ScopedLock sl (docLock);
    fifo.reset();
    takeLength = 0;
    recordedSamples = 0;
    overflowed = false;
    stopRequested = false;
    recState = RecState::armed;
}

void SilenceProcessor::finishRecordingIfAny()
{
    if (recState.exchange (RecState::idle) == RecState::idle) return;
    drainFifo();
    const juce::ScopedLock sl (docLock);
    if (takeLength > 0)
    {
        auto result = std::make_shared<juce::AudioBuffer<float>> (2, takeLength);
        for (int ch = 0; ch < 2; ++ch) result->copyFrom (ch, 0, take, ch, 0, takeLength);
        commit (result, hostRate, {});
    }
    take.setSize (0, 0);
    takeLength = 0;
}

void SilenceProcessor::stopAll()
{
    playing = false;
    finishRecordingIfAny();
}

void SilenceProcessor::play (int start, int end)
{
    finishRecordingIfAny();
    const juce::SpinLock::ScopedLockType al (audioLock);
    if (playing_ == nullptr) return;
    const bool selection = end > start;
    playStart = selection ? start : 0;
    playEnd = selection ? end : playing_->getNumSamples();
    playPosition = (double) (selection ? start : juce::jlimit (0, playEnd, start));
    playing = true;
}

Clip SilenceProcessor::getClip() const
{
    const juce::ScopedLock sl (docLock);
    return clip;
}

void SilenceProcessor::publish (const Clip& c)
{
    Audio old;     // released here, outside the spin lock, never on the audio thread
    {
        const juce::SpinLock::ScopedLockType al (audioLock);
        old = std::move (playing_);
        playing_ = c.audio;
        playingRate = c.rate;
        playEnd = c.length();
        playStart = 0;
        playing = false;
    }
    sendChangeMessage();
}

void SilenceProcessor::commit (Audio audio, double rate, juce::Array<int> markers)
{
    undoStack.push_back (clip);
    redoStack.clear();
    int64_t bytes = 0;
    for (auto& c : undoStack) bytes += (int64_t) c.length() * 8;
    while (undoStack.size() > 1 && (undoStack.size() > 40 || bytes > maxUndoBytes))
    {
        bytes -= (int64_t) undoStack.front().length() * 8;
        undoStack.erase (undoStack.begin());
    }
    clip = { std::move (audio), rate, std::move (markers) };
    publish (clip);
}

void SilenceProcessor::undo()
{
    const juce::ScopedLock sl (docLock);
    if (undoStack.empty()) return;
    redoStack.push_back (clip);
    clip = undoStack.back();
    undoStack.pop_back();
    publish (clip);
}

void SilenceProcessor::redo()
{
    const juce::ScopedLock sl (docLock);
    if (redoStack.empty()) return;
    undoStack.push_back (clip);
    clip = redoStack.back();
    redoStack.pop_back();
    publish (clip);
}

void SilenceProcessor::apply (Op op, int start, int end)
{
    finishRecordingIfAny();
    const juce::ScopedLock sl (docLock);
    const int length = clip.length();
    start = juce::jlimit (0, length, start);
    end = juce::jlimit (0, length, end);
    const bool selection = end > start;

    // Structural edits
    if (op == Op::copy || op == Op::cut || op == Op::erase || op == Op::trim || op == Op::paste)
    {
        if (op != Op::paste && ! selection) return;
        if (op == Op::copy || op == Op::cut)
        {
            clipboard.setSize (clip.audio->getNumChannels(), end - start);
            for (int ch = 0; ch < clipboard.getNumChannels(); ++ch)
                clipboard.copyFrom (ch, 0, *clip.audio, ch, start, end - start);
            if (op == Op::copy) return;
        }
        if (op == Op::paste && clipboard.getNumSamples() == 0) return;

        const int channels = length > 0 ? clip.audio->getNumChannels() : clipboard.getNumChannels();
        const int removed = end - start;
        const int inserted = op == Op::paste ? clipboard.getNumSamples() : 0;
        const int newLength = op == Op::trim ? removed : length - removed + inserted;
        auto result = std::make_shared<juce::AudioBuffer<float>> (channels, newLength);
        juce::Array<int> markers;

        for (int ch = 0; ch < channels; ++ch)
        {
            if (op == Op::trim) { result->copyFrom (ch, 0, *clip.audio, ch, start, removed); continue; }
            if (start > 0) result->copyFrom (ch, 0, *clip.audio, ch, 0, start);
            if (inserted > 0)
                result->copyFrom (ch, start, clipboard, juce::jmin (ch, clipboard.getNumChannels() - 1), 0, inserted);
            if (length > end) result->copyFrom (ch, start + inserted, *clip.audio, ch, end, length - end);
        }
        for (int m : clip.markers)
        {
            if (op == Op::trim) { if (m >= start && m < end) markers.add (m - start); }
            else if (m < start) markers.add (m);
            else if (m >= end) markers.add (m - removed + inserted);
        }
        commit (result, clip.rate, markers);
        return;
    }

    // In-place processing: selection, or everything when nothing is selected
    if (length == 0) return;
    if (! selection) { start = 0; end = length; }
    const int count = end - start;
    auto result = std::make_shared<juce::AudioBuffer<float>> (*clip.audio);

    if (op == Op::normalise)
    {
        const float m = result->getMagnitude (start, count);
        if (m > 0.0f) result->applyGain (start, count, 1.0f / m);
    }
    if (op == Op::gain)    result->applyGain (start, count, juce::Decibels::decibelsToGain (gainDb.load()));
    if (op == Op::fadeIn)  result->applyGainRamp (start, count, 0.0f, 1.0f);
    if (op == Op::fadeOut) result->applyGainRamp (start, count, 1.0f, 0.0f);
    if (op == Op::reverse) result->reverse (start, count);
    if (op == Op::silence) result->clear (start, count);
    if (op == Op::invert)  result->applyGain (start, count, -1.0f);
    if (op == Op::denoise)
    {
        // Without a learned profile, the quietest moments are taken as the noise
        const auto profile = noiseProfile.empty() ? dsp::autoProfile (*clip.audio) : noiseProfile;
        if (profile.empty()) return;
        dsp::denoise (*result, start, end, profile, denoiseAmount.load());
    }
    if (op == Op::limit)
        dsp::limit (*result, start, end, clip.rate, juce::Decibels::decibelsToGain (ceilingDb.load()));
    if (op == Op::removeDc)
        for (int ch = 0; ch < result->getNumChannels(); ++ch)
        {
            auto* d = result->getWritePointer (ch, start);
            double sum = 0.0;
            for (int i = 0; i < count; ++i) sum += d[i];
            juce::FloatVectorOperations::add (d, (float) (-sum / count), count);
        }
    commit (result, clip.rate, clip.markers);
}

void SilenceProcessor::toggleMarker (int position)
{
    const juce::ScopedLock sl (docLock);
    if (clip.length() == 0) return;
    const int near = (int) (clip.rate * 0.01);
    for (int i = 0; i < clip.markers.size(); ++i)
        if (std::abs (clip.markers[i] - position) <= near) { clip.markers.remove (i); sendChangeMessage(); return; }
    clip.markers.add (juce::jlimit (0, clip.length() - 1, position));
    clip.markers.sort();
    sendChangeMessage();
}

void SilenceProcessor::autoSlice()
{
    const juce::ScopedLock sl (docLock);
    if (clip.length() == 0) return;
    clip.markers = dsp::onsets (*clip.audio, clip.rate);
    sendChangeMessage();
}

void SilenceProcessor::clearMarkers()
{
    const juce::ScopedLock sl (docLock);
    clip.markers.clear();
    sendChangeMessage();
}

void SilenceProcessor::learnNoise (int start, int end)
{
    const juce::ScopedLock sl (docLock);
    if (clip.length() == 0) return;
    noiseProfile = dsp::noiseProfile (*clip.audio, juce::jmax (0, start), juce::jmin (end, clip.length()));
    sendChangeMessage();
}

bool SilenceProcessor::load (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0
        || reader->lengthInSamples > (juce::int64) (reader->sampleRate * 60.0 * maxMinutes))
        return false;

    auto audio = std::make_shared<juce::AudioBuffer<float>> (juce::jmin (2, (int) reader->numChannels), (int) reader->lengthInSamples);
    if (! reader->read (audio.get(), 0, audio->getNumSamples(), 0, true, true)) return false;

    juce::Array<int> markers;
    for (int i = 0; i < reader->metadataValues.getValue ("NumCuePoints", "0").getIntValue(); ++i)
        markers.add (reader->metadataValues.getValue ("Cue" + juce::String (i) + "Offset", "0").getIntValue());
    markers.sort();

    stopAll();
    const juce::ScopedLock sl (docLock);
    commit (audio, reader->sampleRate, markers);
    return true;
}

// 32-bit float WAV; markers travel as cue points (slices)
bool SilenceProcessor::save (const juce::File& file, int start, int end) const
{
    const auto c = getClip();
    if (c.length() == 0) return false;
    if (end <= start) { start = 0; end = c.length(); }

    juce::StringPairArray meta;
    int cues = 0;
    for (int m : c.markers)
        if (m >= start && m < end)
        {
            const auto p = "Cue" + juce::String (cues++);
            meta.set (p + "Identifier", juce::String (cues));
            meta.set (p + "Order", juce::String (m - start));
            meta.set (p + "Offset", juce::String (m - start));
            meta.set (p + "ChunkID", juce::String (0x61746164));   // "data"
        }
    meta.set ("NumCuePoints", juce::String (cues));

    juce::TemporaryFile temp (file);
    {
        auto stream = temp.getFile().createOutputStream();
        if (stream == nullptr) return false;
        juce::WavAudioFormat wav;
        std::unordered_map<juce::String, juce::String> values;
        for (const auto& key : meta.getAllKeys()) values[key] = meta[key];
        std::unique_ptr<juce::OutputStream> out = std::move (stream);
        auto writer = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}
                                                    .withSampleRate (c.rate)
                                                    .withNumChannels (c.audio->getNumChannels())
                                                    .withBitsPerSample (32)
                                                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)
                                                    .withMetadataValues (values));
        if (writer == nullptr) return false;
        if (! writer->writeFromAudioSampleBuffer (*c.audio, start, end - start)) return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

static juce::String contentName (const Clip& c)
{
    uint64_t hash = 1469598103934665603ull;      // FNV-1a
    auto add = [&hash] (const void* data, size_t bytes)
    {
        for (size_t i = 0; i < bytes; ++i)
            hash = (hash ^ static_cast<const uint8_t*> (data)[i]) * 1099511628211ull;
    };
    for (int ch = 0; ch < c.audio->getNumChannels(); ++ch)
        add (c.audio->getReadPointer (ch), (size_t) c.length() * sizeof (float));
    for (int m : c.markers) add (&m, sizeof (m));
    return juce::String::toHexString ((juce::int64) hash);
}

// The audio is stored inside the FL project; very long takes go to a WAV next to it
void SilenceProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    const auto c = getClip();
    juce::MemoryOutputStream out (dest, false);
    out.writeInt (0x534c4e32);
    out.writeFloat (ceilingDb);
    out.writeFloat (thresholdDb);
    out.writeFloat (gainDb);
    out.writeFloat (denoiseAmount);
    out.writeInt ((int) recMode.load());
    out.writeBool (looping);
    out.writeDouble (c.rate);
    out.writeInt (c.markers.size());
    for (int m : c.markers) out.writeInt (m);

    const int channels = c.length() > 0 ? c.audio->getNumChannels() : 0;
    const bool embed = (int64_t) c.length() * channels * 4 <= maxEmbeddedBytes;
    out.writeBool (embed);
    out.writeInt (channels);
    out.writeInt (c.length());
    if (embed)
    {
        juce::GZIPCompressorOutputStream zip (out, 1);
        for (int ch = 0; ch < channels; ++ch)
            zip.write (c.audio->getReadPointer (ch), (size_t) c.length() * sizeof (float));
    }
    else
    {
        // Name from the contents, so autosaves do not write a new file every time
        const auto file = silenceFolder ("Proyectos").getChildFile (contentName (c) + ".wav");
        if (! file.existsAsFile()) save (file, 0, 0);
        out.writeString (file.getFullPathName());
    }
}

void SilenceProcessor::setStateInformation (const void* data, int size)
{
    juce::MemoryInputStream in (data, (size_t) size, false);
    if (size < 8 || in.readInt() != 0x534c4e32) return;
    ceilingDb = in.readFloat();
    thresholdDb = in.readFloat();
    gainDb = in.readFloat();
    denoiseAmount = in.readFloat();
    recMode = (RecMode) juce::jlimit (0, 2, in.readInt());
    looping = in.readBool();

    Clip loaded;
    loaded.rate = in.readDouble();
    const int markers = in.readInt();
    for (int i = 0; i < markers && ! in.isExhausted(); ++i) loaded.markers.add (in.readInt());
    const bool embed = in.readBool();
    const int channels = in.readInt(), length = in.readInt();

    if (channels > 0 && channels <= 2 && length > 0 && loaded.rate > 0)
    {
        if (embed && (int64_t) length * channels * 4 <= maxEmbeddedBytes)
        {
            auto audio = std::make_shared<juce::AudioBuffer<float>> (channels, length);
            audio->clear();
            juce::GZIPDecompressorInputStream zip (in);
            for (int ch = 0; ch < channels; ++ch)
                zip.read (audio->getWritePointer (ch), length * (int) sizeof (float));
            loaded.audio = audio;
        }
        else if (! embed)
        {
            const auto markersCopy = loaded.markers;
            if (load (juce::File (in.readString())))
            {
                const juce::ScopedLock sl (docLock);
                clip.markers = markersCopy;
                undoStack.clear();
                sendChangeMessage();
            }
            return;
        }
    }

    const juce::ScopedLock sl (docLock);
    clip = loaded;
    undoStack.clear();
    redoStack.clear();
    publish (clip);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SilenceProcessor(); }
