#pragma once
#include "Processor.h"

namespace theme
{
const juce::Colour back { 0xff151a24 }, panel { 0xff222a39 }, edge { 0xff3b475e }, screen { 0xff090d15 },
                   grid { 0xff1a2334 }, text { 0xffd5dde5 }, dim { 0xff8593a1 },
                   record { 0xffff6257 }, edit { 0xffffb648 }, process { 0xff4fd6c4 },
                   noise { 0xff6fb4ff }, mark { 0xffc79bff };
}
inline juce::String tr8 (const char* s) { return juce::String::fromUTF8 (s); }

class SilenceLook : public juce::LookAndFeel_V4
{
public:
    SilenceLook();
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
};

class WaveView : public juce::Component, private juce::ScrollBar::Listener
{
public:
    explicit WaveView (SilenceProcessor&);
    void refresh();
    void zoomAll();
    void zoomSelection();
    void selectAll();
    void set3D (bool b)         { view3d = b; redraw(); }
    int selStart() const        { return juce::jmin (anchor, head); }
    int selEnd() const          { return juce::jmax (anchor, head); }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void setView (double start, double length);
    void redraw()               { cache = {}; repaint(); }
    int sampleAt (float x) const;
    float xFor (double sample) const;
    juce::Rectangle<int> area() const { return getLocalBounds().withTrimmedBottom (12); }
    void render (juce::Graphics&, int w, int h);
    void render3D (juce::Graphics&, int w, int h);

    SilenceProcessor& processor;
    Clip clip;
    juce::ScrollBar bar { false };
    juce::Image cache;
    double viewStart = 0.0, viewLength = 1.0;
    int anchor = 0, head = 0;
    bool view3d = false;
};

class DragOut : public juce::TextButton
{
public:
    std::function<void()> onDragOut;
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! started && e.getDistanceFromDragStart() > 6 && onDragOut) { started = true; onDragOut(); }
    }
    void mouseUp (const juce::MouseEvent& e) override { started = false; juce::TextButton::mouseUp (e); }
private:
    bool started = false;
};

class SilenceEditor : public juce::AudioProcessorEditor,
                      public juce::FileDragAndDropTarget,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    explicit SilenceEditor (SilenceProcessor&);
    ~SilenceEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    juce::TextButton& add (const char* name, const char* tip, juce::Colour, std::function<void()>);
    void removeNoise();
    void removePeaks();
    void run (Op op)  { processor.apply (op, wave.selStart(), wave.selEnd()); }
    void open();
    void saveAs();
    void dragOut();
    void say (const char* message) { status.setText (tr8 (message), juce::dontSendNotification); }
    void togglePlay();
    void toggleRecord();

    SilenceProcessor& processor;
    SilenceLook look;
    WaveView wave;
    juce::OwnedArray<juce::TextButton> buttons;
    std::vector<juce::Component*> header, tools;
    std::array<juce::Rectangle<int>, 3> cards;
    juce::TextButton *recordButton = nullptr, *playButton = nullptr, *loopButton = nullptr, *viewButton = nullptr,
                     *toolsButton = nullptr, *noiseButton = nullptr, *learnButton = nullptr, *peaksButton = nullptr,
                     *undoButton = nullptr, *redoButton = nullptr, *saveButton = nullptr;
    DragOut drag;
    juce::ComboBox mode;
    juce::Slider threshold, gain, amount, ceiling;
    juce::Label time, status;
    juce::Rectangle<int> meter;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this };
};
