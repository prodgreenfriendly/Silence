#include "Editor.h"

SilenceLook::SilenceLook()
{
    setColour (juce::TextButton::textColourOffId, theme::text);
    setColour (juce::TextButton::textColourOnId, theme::screen);
    setColour (juce::ComboBox::backgroundColourId, theme::screen);
    setColour (juce::ComboBox::outlineColourId, theme::edge);
    setColour (juce::ComboBox::textColourId, theme::text);
    setColour (juce::PopupMenu::backgroundColourId, theme::panel);
    setColour (juce::Label::textColourId, theme::text);
    setColour (juce::Slider::textBoxTextColourId, theme::dim);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

void SilenceLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (2.0f);
    const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
    const bool big = b.getProperties()["big"], lit = b.getToggleState() || big;
    const float depth = 4.0f, sink = down ? 3.0f : 0.0f;
    const auto face = r.withTrimmedBottom (depth).translated (0.0f, sink);
    const auto top = (lit ? accent : theme::edge).brighter (over ? 0.2f : 0.0f);

    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (0.0f, 2.0f), 8.0f);
    g.setColour ((lit ? accent : theme::edge).darker (0.9f));
    g.fillRoundedRectangle (face.translated (0.0f, depth - sink), 8.0f);
    g.setGradientFill ({ top.brighter (0.15f), 0, face.getY(), top.darker (0.3f), 0, face.getBottom(), false });
    g.fillRoundedRectangle (face, 8.0f);
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawHorizontalLine ((int) face.getY() + 1, face.getX() + 6.0f, face.getRight() - 6.0f);
    if (! lit)
    {
        g.setColour (accent);
        g.fillEllipse (face.getX() + 6.0f, face.getCentreY() - 2.5f, 5.0f, 5.0f);
    }
}

void SilenceLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    const bool big = b.getProperties()["big"];
    g.setColour (b.getToggleState() || big ? theme::screen : theme::text);
    g.setFont (juce::Font (juce::FontOptions (big ? 18.0f : 13.0f, big ? juce::Font::bold : juce::Font::plain)));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (10, 2).translated (0, down ? 1 : -2),
                      juce::Justification::centred, 1);
}

void SilenceLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float from, float to, juce::Slider& s)
{
    const auto box = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float radius = juce::jmin (box.getWidth(), box.getHeight()) * 0.5f - 3.0f;
    const auto c = box.getCentre();
    const float angle = from + pos * (to - from);
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, radius, radius, 0, from, to, true);
    value.addCentredArc (c.x, c.y, radius, radius, 0, from, angle, true);
    g.setColour (theme::screen);
    g.strokePath (track, juce::PathStrokeType (4.0f));
    g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
    g.strokePath (value, juce::PathStrokeType (4.0f));

    const auto cap = juce::Rectangle<float> (radius * 1.45f, radius * 1.45f).withCentre (c);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (cap.translated (0.0f, 4.0f));
    g.setGradientFill ({ juce::Colour (0xff8b9ab8), cap.getX(), cap.getY(), theme::screen, cap.getRight(), cap.getBottom(), false });
    g.fillEllipse (cap);
    g.setGradientFill ({ theme::panel.darker (0.3f), cap.getX(), cap.getY(), theme::edge.brighter (0.25f), cap.getRight(), cap.getBottom(), false });
    g.fillEllipse (cap.reduced (radius * 0.16f));
    g.setColour (theme::text);
    g.drawLine ({ c.getPointOnCircumference (radius * 0.2f, angle), c.getPointOnCircumference (radius * 0.55f, angle) }, 2.5f);
}

WaveView::WaveView (SilenceProcessor& p) : processor (p)
{
    addAndMakeVisible (bar);
    bar.setAutoHide (false);
    bar.addListener (this);
    refresh();
}

void WaveView::refresh()
{
    auto next = processor.getClip();
    const bool newAudio = next.audio != clip.audio;
    const bool newLength = next.length() != clip.length();
    clip = std::move (next);
    if (newLength)
    {
        anchor = head = juce::jmin (head, clip.length());
        setView (0, clip.length());
    }
    if (newAudio || newLength) redraw(); else repaint();
}

void WaveView::setView (double start, double length)
{
    const double total = juce::jmax (1, clip.length());
    viewLength = juce::jlimit (juce::jmin (64.0, total), total, length);
    viewStart = juce::jlimit (0.0, total - viewLength, start);
    bar.setRangeLimits (0, total, juce::dontSendNotification);
    bar.setCurrentRange (viewStart, viewLength, juce::dontSendNotification);
    redraw();
}

void WaveView::zoomAll()        { setView (0, clip.length()); }
void WaveView::zoomSelection()  { if (selEnd() > selStart()) setView (selStart(), selEnd() - selStart()); }
void WaveView::selectAll()      { anchor = 0; head = clip.length(); repaint(); }
void WaveView::scrollBarMoved (juce::ScrollBar*, double start) { setView (start, viewLength); }
void WaveView::resized()        { bar.setBounds (getLocalBounds().removeFromBottom (10)); cache = {}; }

float WaveView::xFor (double sample) const
{
    return (float) ((sample - viewStart) / viewLength * area().getWidth());
}

int WaveView::sampleAt (float x) const
{
    return juce::jlimit (0, clip.length(), (int) std::round (viewStart + (double) x / juce::jmax (1, area().getWidth()) * viewLength));
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    getParentComponent()->grabKeyboardFocus();
    if (view3d) return;
    head = sampleAt (e.position.x);
    if (! e.mods.isShiftDown()) anchor = head;
    if (e.mods.isPopupMenu()) processor.toggleMarker (head);
    repaint();
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (view3d) return;
    head = sampleAt (e.position.x);
    repaint();
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int at = sampleAt (e.position.x);
    anchor = 0;
    head = clip.length();
    for (int m : clip.markers)
    {
        if (m <= at) anchor = m;
        else { head = m; break; }
    }
    repaint();
}

void WaveView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (clip.length() == 0) return;
    if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        setView (viewStart - (double) (w.deltaX + w.deltaY) * viewLength * 0.5, viewLength);
    else
    {
        const double fraction = (double) e.position.x / juce::jmax (1, area().getWidth());
        const double pivot = viewStart + fraction * viewLength;
        const double length = juce::jlimit (64.0, juce::jmax (64.0, (double) clip.length()), viewLength * std::pow (2.0, (double) -w.deltaY * 1.5));
        setView (pivot - fraction * length, length);
    }
}

// Waterfall: time goes from the front to the back, frequency from left to right
void WaveView::render3D (juce::Graphics& g, int w, int h)
{
    constexpr int size = 1024, slices = 48, points = 120;
    juce::dsp::FFT fft (10);
    std::vector<float> data (size * 2);
    const float depthX = (float) w * 0.18f, depthY = (float) h * 0.55f, width = (float) w - depthX - 30.0f;

    for (int s = slices - 1; s >= 0; --s)
    {
        const float z = (float) s / (float) (slices - 1);
        const int centre = (int) (viewStart + (s + 0.5) / slices * viewLength);
        std::fill (data.begin(), data.end(), 0.0f);
        for (int i = 0; i < size; ++i)
        {
            const int at = centre - size / 2 + i;
            if (at >= 0 && at < clip.length())
                data[(size_t) i] = clip.audio->getSample (0, at) * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / size));
        }
        fft.performFrequencyOnlyForwardTransform (data.data());

        const float left = 15.0f + z * depthX, base = (float) h - 18.0f - z * depthY;
        juce::Path line;
        line.startNewSubPath (left, base);
        for (int i = 0; i < points; ++i)
        {
            const float f = (float) i / (float) (points - 1);
            const int bin = juce::jlimit (1, size / 2, (int) std::pow ((float) (size / 2), f));
            const float db = juce::Decibels::gainToDecibels (data[(size_t) bin] / (size / 4), -100.0f);
            line.lineTo (left + f * width, base - juce::jlimit (0.0f, 1.0f, (db + 90.0f) / 90.0f) * (float) h * 0.38f);
        }
        line.lineTo (left + width, base);
        line.closeSubPath();
        const auto colour = theme::process.interpolatedWith (theme::mark, z);
        g.setColour (theme::screen.interpolatedWith (colour, 0.22f * (1.0f - z) + 0.05f));
        g.fillPath (line);
        g.setColour (colour.withAlpha (1.0f - 0.6f * z));
        g.strokePath (line, juce::PathStrokeType (1.3f));
    }
    g.setColour (theme::dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("graves", 15, h - 16, 60, 14, juce::Justification::left);
    g.drawText ("agudos", (int) width - 45, h - 16, 60, 14, juce::Justification::right);
}

void WaveView::render (juce::Graphics& g, int w, int h)
{
    g.setGradientFill ({ theme::screen, 0.0f, 0.0f, juce::Colour (0xff141d30), 0.0f, (float) h, false });
    g.fillAll();
    g.setColour (theme::grid);
    for (int i = 1; i < 16; ++i) g.drawVerticalLine (i * w / 16, 0.0f, (float) h);
    for (int i = 1; i < 8; ++i)  g.drawHorizontalLine (i * h / 8, 0.0f, (float) w);
    if (clip.length() == 0) return;
    if (view3d) { render3D (g, w, h); return; }

    const int channels = clip.audio->getNumChannels();
    const float laneHeight = (float) h / (float) channels;
    for (int ch = 0; ch < channels; ++ch)
    {
        const float middle = laneHeight * ((float) ch + 0.5f), scale = laneHeight * 0.45f;
        std::vector<juce::Range<float>> columns;
        for (int x = 0; x < w; ++x)
        {
            const int a = (int) (viewStart + x * viewLength / w);
            const int b = juce::jmin (clip.length(), juce::jmax (a + 2, (int) (viewStart + (x + 1) * viewLength / w) + 1));
            if (a >= clip.length()) break;
            const auto range = clip.audio->findMinMax (ch, a, b - a);
            const float top = middle - juce::jlimit (-1.0f, 1.0f, range.getEnd()) * scale;
            const float bottom = middle - juce::jlimit (-1.0f, 1.0f, range.getStart()) * scale;
            columns.push_back ({ top, juce::jmax (top + 1.0f, bottom) });
        }
        // Extruded sides first, lit face on top
        for (int depth = 7; depth > 0; --depth)
        {
            g.setColour (theme::process.darker (0.8f + 0.2f * (float) depth));
            for (size_t x = 0; x < columns.size(); ++x)
                g.fillRect ((float) x + (float) depth, columns[x].getStart() + (float) depth, 1.0f, columns[x].getLength());
        }
        g.setGradientFill ({ theme::process.brighter (0.6f), 0.0f, middle - scale,
                             theme::noise, 0.0f, middle + scale, false });
        for (size_t x = 0; x < columns.size(); ++x)
            g.fillRect ((float) x, columns[x].getStart(), 1.0f, columns[x].getLength());
        g.setColour (theme::edge);
        g.drawHorizontalLine ((int) middle, 0.0f, (float) w);
    }
}

void WaveView::paint (juce::Graphics& g)
{
    const auto a = area();
    if (cache.isNull() && ! a.isEmpty())
    {
        cache = juce::Image (juce::Image::RGB, a.getWidth(), a.getHeight(), true);
        juce::Graphics ig (cache);
        render (ig, a.getWidth(), a.getHeight());
    }
    g.drawImageAt (cache, 0, 0);
    g.reduceClipRegion (a);
    const float h = (float) a.getHeight();

    if (processor.recState != RecState::idle)
    {
        const bool armed = processor.recState == RecState::armed;
        g.setColour (theme::screen.withAlpha (0.85f));
        g.fillRect (a);
        g.setColour (theme::record);
        g.setFont (juce::FontOptions (22.0f));
        g.drawText (armed ? tr8 ("Esperando señal…") : tr8 ("Grabando"), a, juce::Justification::centred);
        return;
    }
    if (clip.length() == 0)
    {
        g.setColour (theme::dim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText (tr8 ("Pulsa Grabar o arrastra aquí un archivo de audio"), a, juce::Justification::centred);
        return;
    }
    if (view3d) return;
    if (selEnd() > selStart())
    {
        g.setColour (theme::edit.withAlpha (0.22f));
        g.fillRect (xFor (selStart()), 0.0f, xFor (selEnd()) - xFor (selStart()), h);
    }
    g.setColour (theme::mark);
    g.setFont (juce::FontOptions (11.0f));
    for (int i = 0; i < clip.markers.size(); ++i)
    {
        const float x = xFor (clip.markers[i]);
        g.fillRect (x, 0.0f, 1.0f, h);
        g.drawText (juce::String (i + 1), (int) x + 3, 2, 30, 12, juce::Justification::left);
    }
    g.setColour (theme::edit);
    g.fillRect (xFor (head), 0.0f, 1.0f, h);
    if (processor.playing)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (xFor (processor.playPosition), 0.0f, 1.5f, h);
    }
}

SilenceEditor::SilenceEditor (SilenceProcessor& p) : AudioProcessorEditor (p), processor (p), wave (p)
{
    setLookAndFeel (&look);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (wave);

    auto top = [this] (const char* name, const char* tip, juce::Colour c, std::function<void()> f)
    {
        auto* b = &add (name, tip, c, std::move (f));
        header.push_back (b);
        return b;
    };
    recordButton = top ("Grabar", "Graba lo que llega al canal (R)", theme::record, [this] { toggleRecord(); });
    top ("Parar", "Detiene la grabación y la reproducción", theme::dim, [this] { processor.stopAll(); });
    playButton = top ("Play", "Reproduce la selección o todo (Espacio)", theme::process, [this] { togglePlay(); });
    loopButton = top ("Bucle", "Repite sin parar", theme::process, [this] { processor.looping = loopButton->getToggleState(); });
    loopButton->setClickingTogglesState (true);
    loopButton->setToggleState (processor.looping, juce::dontSendNotification);
    top ("Abrir", "Abre un archivo de audio", theme::dim, [this] { open(); });

    mode.addItemList ({ "Al pulsar", tr8 ("Al entrar señal"), "Al dar Play en FL" }, 1);
    mode.setSelectedId ((int) processor.recMode.load() + 1, juce::dontSendNotification);
    mode.onChange = [this] { processor.recMode = (RecMode) (mode.getSelectedId() - 1); };
    mode.setTooltip (tr8 ("Cuándo empieza a grabar"));
    addAndMakeVisible (mode);

    auto knob = [this] (juce::Slider& s, juce::Colour c, double lo, double hi, const char* suffix,
                        const char* tip, std::atomic<float>& target)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
        s.setRange (lo, hi, hi <= 1.0 && lo >= 0.0 ? 0.01 : 0.1);
        s.setValue (target.load(), juce::dontSendNotification);
        s.setTextValueSuffix (suffix);
        s.setTooltip (tr8 (tip));
        s.setColour (juce::Slider::rotarySliderFillColourId, c);
        s.onValueChange = [&s, &target] { target = (float) s.getValue(); };
        addAndMakeVisible (s);
    };
    knob (threshold, theme::record, -72.0, 0.0, " dB", "Nivel que dispara la grabación", processor.thresholdDb);
    knob (amount, theme::noise, 0.0, 1.0, "", "Fuerza: cuánto ruido se quita", processor.denoiseAmount);
    knob (ceiling, theme::edit, -24.0, 0.0, " dB", "Techo: ningún pico pasará de este nivel", processor.ceilingDb);
    knob (gain, theme::process, -36.0, 36.0, " dB", "Volumen que aplica el botón Ganancia", processor.gainDb);

    // The three cards: noise, peaks, result
    noiseButton = &add ("Quitar ruido", "Limpia el ruido de fondo de la selección o de todo", theme::noise, [this] { removeNoise(); });
    noiseButton->getProperties().set ("big", true);
    learnButton = &add ("Aprender de la selección", "Opcional: selecciona solo ruido para afinar el resultado", theme::noise, [this]
    {
        processor.learnNoise (wave.selStart(), wave.selEnd());
        say (processor.hasNoiseProfile() ? "Ruido aprendido. Ahora pulsa Quitar ruido." : "Selecciona al menos 0,1 s que sea solo ruido.");
    });
    peaksButton = &add ("Quitar picos", "Baja solo los picos que superen el techo", theme::edit, [this] { removePeaks(); });
    peaksButton->getProperties().set ("big", true);
    undoButton = &add ("Deshacer", "Ctrl+Z", theme::dim, [this] { processor.undo(); });
    redoButton = &add ("Rehacer", "Ctrl+Y", theme::dim, [this] { processor.redo(); });
    saveButton = &add ("Guardar WAV", "Guarda la selección o todo", theme::dim, [this] { saveAs(); });

    toolsButton = &add ("Más herramientas", "Muestra u oculta la edición avanzada", theme::mark, [this] { resized(); repaint(); });
    toolsButton->setClickingTogglesState (true);
    viewButton = &add ("Vista 3D", "Muestra el sonido como un paisaje de frecuencias", theme::mark,
                       [this] { wave.set3D (viewButton->getToggleState()); });
    viewButton->setClickingTogglesState (true);

    auto tool = [this] (const char* name, const char* tip, juce::Colour c, std::function<void()> f)
    {
        tools.push_back (&add (name, tip, c, std::move (f)));
    };
    tool ("Cortar", "Ctrl+X", theme::edit, [this] { run (Op::cut); });
    tool ("Copiar", "Ctrl+C", theme::edit, [this] { run (Op::copy); });
    tool ("Pegar", "Ctrl+V", theme::edit, [this] { run (Op::paste); });
    tool ("Borrar", "Elimina la selección (Supr)", theme::edit, [this] { run (Op::erase); });
    tool ("Recortar", "Se queda solo con la selección", theme::edit, [this] { run (Op::trim); });
    tool ("Silenciar", "Deja en silencio la selección", theme::edit, [this] { run (Op::silence); });
    tool ("Todo", "Selecciona todo (Ctrl+A)", theme::edit, [this] { wave.selectAll(); });
    tool ("Zoom sel.", "Amplía la selección", theme::dim, [this] { wave.zoomSelection(); });
    tool ("Ver todo", "Muestra el audio completo", theme::dim, [this] { wave.zoomAll(); });
    tool ("Normalizar", "Sube el volumen al máximo sin saturar", theme::process, [this] { run (Op::normalise); });
    tool ("Ganancia", "Aplica el volumen del mando", theme::process, [this] { run (Op::gain); });
    tool ("Fade in", "Entrada suave", theme::process, [this] { run (Op::fadeIn); });
    tool ("Fade out", "Salida suave", theme::process, [this] { run (Op::fadeOut); });
    tool ("Invertir", "Reproduce al revés", theme::process, [this] { run (Op::reverse); });
    tool ("Quitar DC", "Centra la onda", theme::process, [this] { run (Op::removeDc); });
    tool ("Fase", "Invierte la polaridad", theme::process, [this] { run (Op::invert); });
    tool ("Marcar", "Pone o quita una marca (M)", theme::mark, [this] { processor.toggleMarker (wave.selStart()); });
    tool ("Auto slice", "Marca cada golpe", theme::mark, [this] { processor.autoSlice(); });
    tool ("Sin marcas", "Borra las marcas", theme::mark, [this] { processor.clearMarkers(); });

    drag.setButtonText ("Arrastrar a FL");
    drag.setColour (juce::TextButton::buttonOnColourId, theme::process);
    drag.getProperties().set ("big", true);
    drag.setTooltip (tr8 ("Arrastra este botón a la Playlist o al Channel Rack"));
    drag.setWantsKeyboardFocus (false);
    drag.onDragOut = [this] { dragOut(); };
    addAndMakeVisible (drag);

    for (auto* l : { &time, &status }) addAndMakeVisible (l);
    time.setJustificationType (juce::Justification::centredRight);
    time.setFont (juce::FontOptions (20.0f));
    status.setColour (juce::Label::textColourId, theme::dim);
    say ("1. Graba o arrastra un audio.  2. Quita ruido y picos.  3. Arrastra el resultado a FL.");

    processor.addChangeListener (this);
    startTimerHz (30);
    setResizable (true, true);
    setResizeLimits (980, 600, 1900, 1100);
    setSize (1040, 660);
}

SilenceEditor::~SilenceEditor()
{
    processor.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

juce::TextButton& SilenceEditor::add (const char* name, const char* tip, juce::Colour accent, std::function<void()> f)
{
    auto* b = buttons.add (new juce::TextButton (tr8 (name)));
    b->setTooltip (tr8 (tip));
    b->setColour (juce::TextButton::buttonOnColourId, accent);
    b->setWantsKeyboardFocus (false);
    b->onClick = std::move (f);
    addAndMakeVisible (b);
    return *b;
}

void SilenceEditor::removeNoise()
{
    if (processor.getClip().length() == 0) { say ("Primero graba o abre un audio."); return; }
    const bool learned = processor.hasNoiseProfile();
    run (Op::denoise);
    say (learned ? "Ruido quitado. Si no te convence, pulsa Deshacer y cambia la fuerza."
                 : "Ruido quitado de forma automática. Si suena apagado, pulsa Deshacer y baja la fuerza.");
}

void SilenceEditor::removePeaks()
{
    const auto c = processor.getClip();
    if (c.length() == 0) { say ("Primero graba o abre un audio."); return; }
    const bool selection = wave.selEnd() > wave.selStart();
    const int start = selection ? wave.selStart() : 0, end = selection ? wave.selEnd() : c.length();
    if (c.audio->getMagnitude (start, end - start) <= juce::Decibels::decibelsToGain (processor.ceilingDb.load()))
    {
        say ("No hay picos por encima del techo. Bájalo para recortar más.");
        return;
    }
    run (Op::limit);
    say ("Picos controlados.");
}

void SilenceEditor::paint (juce::Graphics& g)
{
    g.setGradientFill ({ theme::panel, 0.0f, 0.0f, theme::back.darker (0.4f), 0.0f, (float) getHeight(), false });
    g.fillAll();
    g.setFont (juce::Font (juce::FontOptions (30.0f, juce::Font::italic | juce::Font::bold)));
    for (int d = 5; d >= 0; --d)    // extruded title
    {
        g.setColour (d == 0 ? theme::text : theme::noise.darker (0.6f + 0.25f * (float) d));
        g.drawText ("Silence", 16 + d, 10 + d, 130, 44, juce::Justification::centredLeft);
    }

    const char* names[] = { "Ruido de fondo", "Picos altos", "Resultado" };
    for (size_t i = 0; i < cards.size(); ++i)
    {
        const auto r = cards[i].toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.4f));
        g.fillRoundedRectangle (r.translated (0.0f, 5.0f), 12.0f);
        g.setGradientFill ({ theme::edge, 0.0f, r.getY(), theme::panel.darker (0.2f), 0.0f, r.getBottom(), false });
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (juce::Colours::white.withAlpha (0.1f));
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
        g.setColour (theme::text);
        g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        g.drawText (names[i], cards[i].reduced (12, 6).removeFromTop (18), juce::Justification::left);
    }
    const auto screen = wave.getBounds().toFloat().expanded (5.0f);
    g.setGradientFill ({ juce::Colours::black, 0.0f, screen.getY(), theme::edge.brighter (0.3f), 0.0f, screen.getBottom(), false });
    g.fillRoundedRectangle (screen, 8.0f);

    g.setColour (theme::screen);
    g.fillRoundedRectangle (meter.toFloat(), 4.0f);
    const float db = juce::Decibels::gainToDecibels (processor.peak.load(), -60.0f);
    g.setColour (db > -1.0f ? theme::record : theme::process);
    g.fillRoundedRectangle (meter.toFloat().withWidth ((float) meter.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f)), 4.0f);
}

void SilenceEditor::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    auto top = r.removeFromTop (60);
    top.removeFromLeft (130);
    for (auto* b : header) b->setBounds (top.removeFromLeft (76).reduced (1, 10));
    top.removeFromLeft (8);
    mode.setBounds (top.removeFromLeft (145).reduced (0, 15));
    threshold.setBounds (top.removeFromLeft (72));
    meter = top.removeFromLeft (110).withSizeKeepingCentre (100, 10);
    time.setBounds (top);
    r.removeFromTop (6);

    status.setBounds (r.removeFromBottom (24));
    const bool open = toolsButton->getToggleState();
    for (auto* t : tools) t->setVisible (open);
    gain.setVisible (open);
    if (open)
    {
        auto area = r.removeFromBottom (76);
        gain.setBounds (area.removeFromRight (80));
        const int columns = 10;
        for (int i = 0; i < (int) tools.size(); ++i)
            tools[(size_t) i]->setBounds (area.getX() + (i % columns) * area.getWidth() / columns,
                                          area.getY() + (i / columns) * 38, area.getWidth() / columns, 38);
    }
    auto bar = r.removeFromBottom (38);
    toolsButton->setBounds (bar.removeFromLeft (170));
    viewButton->setBounds (bar.removeFromRight (120));
    r.removeFromBottom (8);

    auto row = r.removeFromBottom (138);
    const int width = row.getWidth() / 3;
    for (size_t i = 0; i < cards.size(); ++i)
        cards[i] = (i < 2 ? row.removeFromLeft (width) : row).reduced (4, 2);
    auto inside = [this] (size_t i) { return cards[i].reduced (10, 6).withTrimmedTop (22); };

    auto noise = inside (0);
    amount.setBounds (noise.removeFromRight (86));
    noiseButton->setBounds (noise.removeFromTop (58));
    learnButton->setBounds (noise.withTrimmedTop (6).removeFromTop (34));
    auto peaks = inside (1);
    ceiling.setBounds (peaks.removeFromRight (86));
    peaksButton->setBounds (peaks.withSizeKeepingCentre (peaks.getWidth(), 58));
    auto result = inside (2);
    drag.setBounds (result.removeFromTop (58));
    result = result.withTrimmedTop (6).removeFromTop (34);
    const int third = result.getWidth() / 3;
    undoButton->setBounds (result.removeFromLeft (third));
    redoButton->setBounds (result.removeFromLeft (third));
    saveButton->setBounds (result);

    r.removeFromBottom (8);
    wave.setBounds (r.reduced (5));
}

void SilenceEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    mode.setSelectedId ((int) processor.recMode.load() + 1, juce::dontSendNotification);
    threshold.setValue (processor.thresholdDb, juce::dontSendNotification);
    gain.setValue (processor.gainDb, juce::dontSendNotification);
    amount.setValue (processor.denoiseAmount, juce::dontSendNotification);
    ceiling.setValue (processor.ceilingDb, juce::dontSendNotification);
    loopButton->setToggleState (processor.looping, juce::dontSendNotification);
    wave.refresh();
}

void SilenceEditor::timerCallback()
{
    const auto state = processor.recState.load();
    recordButton->setToggleState (state != RecState::idle, juce::dontSendNotification);
    playButton->setToggleState (processor.playing, juce::dontSendNotification);

    const auto c = processor.getClip();
    const double seconds = state == RecState::recording ? processor.recordedSamples / juce::jmax (1.0, processor.getSampleRate())
                         : processor.playing ? processor.playPosition / c.rate
                         : (wave.selEnd() > wave.selStart() ? wave.selEnd() - wave.selStart() : c.length()) / c.rate;
    time.setText (juce::String ((int) seconds / 60) + ":" + juce::String (std::fmod (seconds, 60.0), 3).paddedLeft ('0', 6),
                  juce::dontSendNotification);
    if (processor.overflowed.exchange (false)) say ("Se perdió audio durante la grabación: el equipo iba saturado.");
    repaint (meter);
    wave.repaint();
}

void SilenceEditor::togglePlay()
{
    if (processor.playing) processor.playing = false;
    else processor.play (wave.selStart(), wave.selEnd());
}

void SilenceEditor::toggleRecord()
{
    if (processor.recState == RecState::idle) processor.record();
    else processor.stopAll();
    wave.repaint();
}

bool SilenceEditor::keyPressed (const juce::KeyPress& key)
{
    const int code = key.getKeyCode();
    if (key.getModifiers().isCommandDown())
    {
        if (code == 'Z') processor.undo();
        else if (code == 'Y') processor.redo();
        else if (code == 'X') run (Op::cut);
        else if (code == 'C') run (Op::copy);
        else if (code == 'V') run (Op::paste);
        else if (code == 'A') wave.selectAll();
        else return false;
        return true;
    }
    if (key == juce::KeyPress::spaceKey)  { togglePlay(); return true; }
    if (key == juce::KeyPress::deleteKey) { run (Op::erase); return true; }
    if (code == 'R') { toggleRecord(); return true; }
    if (code == 'M') { processor.toggleMarker (wave.selStart()); return true; }
    return false;
}

bool SilenceEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() > 0 && juce::File (files[0]).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
}

void SilenceEditor::filesDropped (const juce::StringArray& files, int, int)
{
    say (processor.load (juce::File (files[0])) ? "Audio cargado." : "No se pudo abrir ese archivo (máximo 30 minutos).");
}

void SilenceEditor::open()
{
    chooser = std::make_unique<juce::FileChooser> ("Abrir audio", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& c)
        {
            if (c.getResult().existsAsFile()) filesDropped ({ c.getResult().getFullPathName() }, 0, 0);
        });
}

void SilenceEditor::saveAs()
{
    chooser = std::make_unique<juce::FileChooser> ("Guardar WAV",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Silence.wav"), "*.wav");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                          | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& c)
        {
            if (c.getResult() == juce::File()) return;
            say (processor.save (c.getResult().withFileExtension ("wav"), wave.selStart(), wave.selEnd())
                     ? "Guardado." : "No se pudo guardar el archivo.");
        });
}

void SilenceEditor::dragOut()
{
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Silence/Arrastrados");
    folder.createDirectory();
    const auto file = folder.getNonexistentChildFile ("Silence_" + juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S"), ".wav");
    if (processor.save (file, wave.selStart(), wave.selEnd()))
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
    else
        say ("No hay audio que arrastrar.");
}

juce::AudioProcessorEditor* SilenceProcessor::createEditor() { return new SilenceEditor (*this); }
