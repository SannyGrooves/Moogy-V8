#pragma once
// The controls added with Phases 4 to 21: lists and number boxes, the wave editor, the
// output meters, and the route sources, targets and cables (F10). Used only by the
// editor's .cpp files.
#include "ScreenWidgets.h"
#include "ui/RouteText.h"

#include <array>
#include <memory>
#include <vector>

namespace screen
{
    // A box showing one of several choices (or a small number of whole values). A click
    // opens the list; the wheel and the arrow keys step through it.
    class Choice final : public ParameterControl
    {
    public:
        using ParameterControl::ParameterControl;

        juce::Rectangle<int> boxArea() const
        {
            return item.label.empty() ? getLocalBounds() : getLocalBounds().withTrimmedTop (14);
        }

        void setLit (bool shouldBeLit)             // the arp or sequencer step now playing
        {
            if (lit != shouldBeLit)
            {
                lit = shouldBeLit;
                repaint();
            }
        }
        bool isLit() const noexcept                { return lit; }

        void paint (juce::Graphics& g) override
        {
            const float alpha = alphaForState();
            if (! item.label.empty())
                drawText (g, juce::String (item.label), getLocalBounds().removeFromTop (14),
                          (lit ? palette::accent : palette::quiet).withMultipliedAlpha (alpha), 12.0f,
                          juce::Justification::centred, lit);
            const auto box = boxArea().toFloat().reduced (1.0f);
            g.setColour (lit ? palette::accentDim : (isMouseOver() ? palette::control : palette::well));
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (lit ? palette::accent : palette::panelEdge);
            g.drawRoundedRectangle (box, 5.0f, 1.0f);
            drawText (g, valueText(), boxArea().reduced (4, 0), palette::text.withMultipliedAlpha (alpha), 12.0f);
            paintFocus (g);
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! getLocalBounds().contains (e.getPosition()) || e.mods.isPopupMenu())
                return;
            juce::PopupMenu menu;
            const auto& info = parameter->details();
            const int first = static_cast<int> (info.minimum), last = static_cast<int> (info.maximum);
            for (int v = first; v <= last; ++v)
                menu.addItem (v - first + 1, juce::String (ui::formatValue (info, static_cast<float> (v))), true,
                              static_cast<float> (v) == parameter->plainValue());
            juce::Component::SafePointer<Choice> safe (this);
            const int opened = index;
            auto* top = getParentComponent();
            if (top != nullptr)
                menu.setLookAndFeel (&top->getLookAndFeel());
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withParentComponent (top),
                                [safe, first, opened] (int chosen)
            {
                if (safe != nullptr && chosen > 0 && safe->index == opened)
                    safe->setValueAsGesture (static_cast<float> (first + chosen - 1));
            });
        }

    private:
        bool lit = false;
    };

    // A value to drag up or down, or click to type.
    class Number final : public DragControl
    {
    public:
        using DragControl::DragControl;

        juce::Rectangle<int> valueArea() const override
        {
            return item.label.empty() ? getLocalBounds() : getLocalBounds().withTrimmedTop (14);
        }

        void setLit (bool shouldBeLit)
        {
            if (lit != shouldBeLit)
            {
                lit = shouldBeLit;
                repaint();
            }
        }

        void paint (juce::Graphics& g) override
        {
            const float alpha = alphaForState();
            if (! item.label.empty())
                drawText (g, juce::String (item.label), getLocalBounds().removeFromTop (14),
                          (lit ? palette::accent : palette::quiet).withMultipliedAlpha (alpha), 12.0f,
                          juce::Justification::centred, lit);
            const auto box = valueArea().toFloat().reduced (1.0f);
            g.setColour (lit ? palette::accentDim : (isMouseOver() ? palette::control : palette::well));
            g.fillRoundedRectangle (box, 5.0f);
            drawText (g, valueText(), valueArea().reduced (3, 0), palette::text.withMultipliedAlpha (alpha), 12.0f);
            paintFocus (g);
        }

    private:
        bool lit = false;
    };

    // Amp level and pan: route targets with no knob of their own.
    class Tile final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit Tile (const ui::Item& i) : item (i)
        {
            setTooltip (juce::String (i.note));
            setTitle (juce::String (i.label));
            setComponentID (juce::String (i.key));
        }

        const ui::Item item;
        synth::ModDest destination() const noexcept
        {
            return item.key == "tile.pan" ? synth::ModDest::pan : synth::ModDest::ampLevel;
        }

        void setReading (const juce::String& next)     // empty: no voice
        {
            if (next != reading)
            {
                reading = next;
                setDescription (next);
                repaint();
            }
        }
        juce::String shownReading() const             { return reading; }

        void paint (juce::Graphics& g) override
        {
            g.setColour (palette::well);
            g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 5.0f);
            g.setColour (palette::panelEdge);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 5.0f, 1.0f);
            drawText (g, juce::String (item.label) + (reading.isEmpty() ? juce::String() : "  " + reading),
                      getLocalBounds().reduced (3, 0), reading.isEmpty() ? palette::quiet : palette::warning, 11.5f);
        }

    private:
        juce::String reading;
    };


    // The output multiband: how far each of its 16 bands is turned down now.
    class BandMeter final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit BandMeter (const ui::Item& i) : item (i)
        {
            setTooltip (juce::String (i.note));
            setTitle ("Multiband gain reduction");
            setComponentID (juce::String (i.key));
            shown.fill (0.0f);
        }

        const ui::Item item;
        static constexpr float fullScaleDb = 12.0f;
        static constexpr int bands = synth::numMultibandBands;

        // `known` false: no picture, so nothing is shown.
        void setReduction (bool isKnown, bool isOn, const std::array<float, bands>& db)
        {
            std::array<float, bands> next {};
            for (int b = 0; b < bands; ++b)
                next[static_cast<std::size_t> (b)] = isKnown ? std::round (db[static_cast<std::size_t> (b)] * 10.0f) / 10.0f : 0.0f;
            if (next != shown || isKnown != known || isOn != on)
            {
                shown = next;
                known = isKnown;
                on = isOn;
                setDescription (text());
                repaint();
            }
        }
        juce::String text() const
        {
            if (! known) return "Multiband: -";
            if (! on) return "Multiband: off";
            float most = 0.0f;
            for (float v : shown) most = juce::jmax (most, v);
            return most < 0.05f ? juce::String ("Multiband: 0 dB") : "Multiband: up to -" + juce::String (most, 1) + " dB";
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (palette::well);
            g.fillRoundedRectangle (area, 4.0f);
            const float column = area.getWidth() / static_cast<float> (bands);
            const float top = area.getY() + 6.0f, labelHeight = 18.0f;
            const float barHeight = area.getHeight() - 12.0f - 2.0f * labelHeight;
            for (int b = 0; b < bands; ++b)
            {
                const float x = area.getX() + column * static_cast<float> (b) + 6.0f;
                const float w = column - 12.0f;
                g.setColour (palette::control);
                g.fillRoundedRectangle (x, top + labelHeight, w, barHeight, 3.0f);
                const float db = shown[static_cast<std::size_t> (b)];
                if (known && on && db > 0.0f)
                {
                    // Gain reduction hangs down from the top, like a hardware meter.
                    g.setColour (palette::warning.withAlpha (0.75f));
                    g.fillRoundedRectangle (x, top + labelHeight, w, barHeight * juce::jmin (1.0f, db / fullScaleDb), 3.0f);
                }
                const juce::String value = ! known || ! on ? juce::String ("-")
                                           : (db < 0.05f ? juce::String ("0") : "-" + juce::String (db, 1));
                drawText (g, value, juce::Rectangle<float> (x - 4.0f, top, w + 8.0f, labelHeight).toNearestInt(),
                          db > 0.05f && on ? palette::warning : palette::quiet, 11.0f);
                const double hz = synth::MultibandLimiter::centreHz (b);
                const juce::String name = hz < 1000.0 ? juce::String (juce::roundToInt (hz)) : juce::String (hz / 1000.0, 1) + "k";
                drawText (g, name, juce::Rectangle<float> (x - 4.0f, top + labelHeight + barHeight, w + 8.0f, labelHeight).toNearestInt(),
                          palette::quiet, 11.0f);
            }
        }

    private:
        std::array<float, bands> shown {};
        bool known = false, on = true;
    };

    // The final output peak, in dBFS, drawn from -48 to +6 with a mark at 0 dBFS. There is no
    // limiter after the multiband, so the peak can pass 0 dBFS.
    class PeakMeter final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit PeakMeter (const ui::Item& i) : item (i)
        {
            setTooltip (juce::String (i.note));
            setTitle ("Output peak");
            setComponentID (juce::String (i.key));
        }

        const ui::Item item;
        static constexpr float floorDb = -48.0f, topDb = 6.0f;

        void setPeak (bool isKnown, float db)
        {
            const float next = isKnown ? std::round (juce::jmax (-100.0f, db) * 10.0f) / 10.0f : -101.0f;
            if (next != shown)
            {
                shown = next;
                setDescription (text());
                repaint();
            }
        }
        juce::String text() const
        {
            if (shown < -100.5f) return "Output peak: -";
            if (shown <= -99.95f) return "Output peak: silent";
            if (shown > 0.0f) return "Output peak: +" + juce::String (shown, 1) + " dBFS, over 0 dBFS";
            return "Output peak: " + juce::String (shown, 1) + " dBFS";
        }

        void paint (juce::Graphics& g) override
        {
            auto area = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (palette::well);
            g.fillRoundedRectangle (area, 4.0f);
            if (shown > floorDb)
            {
                const float share = juce::jlimit (0.0f, 1.0f, (shown - floorDb) / (topDb - floorDb));
                g.setColour ((shown > 0.0f ? palette::warning : palette::accent).withAlpha (0.55f));
                g.fillRoundedRectangle (area.withWidth (area.getWidth() * share), 4.0f);
            }
            const float zeroX = area.getX() + area.getWidth() * (-floorDb / (topDb - floorDb));
            g.setColour (palette::quiet);
            g.drawVerticalLine (juce::roundToInt (zeroX), area.getY(), area.getBottom());     // 0 dBFS
            drawText (g, text(), getLocalBounds(), palette::text, 11.5f);
        }

    private:
        float shown = -101.0f;
    };

    // F11: draws one cycle. A drag is applied when the button is let go, as one step.
    class WaveEditor final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        WaveEditor (const ui::Item& i, SynthProcessor& p, int oscillatorNumber)
            : item (i), oscillator (oscillatorNumber), synth (p)
        {
            setTooltip (juce::String (i.note));
            setTitle (juce::String (i.label));
            setComponentID (juce::String (i.key));
        }

        const ui::Item item;
        const int oscillator;

        void refresh (int layerNow, const synth::ParameterValues& values)
        {
            const std::string at = "l" + std::to_string (layerNow + 1) + "_osc" + std::to_string (oscillator + 1) + "_";
            const auto value = [&values, &at] (const char* name)
            {
                return values[static_cast<std::size_t> (synth::params::indexOf (at + name))];
            };
            const auto wave = synth.wave (layerNow, oscillator);
            const int nextType = juce::roundToInt (value ("type"));
            const int frames = wave != nullptr ? wave->frames() : 1;
            const int nextFrame = nextType == 2
                ? juce::roundToInt (value ("position") / 100.0f * static_cast<float> (frames - 1)) : 0;
            if (layerNow != layer || wave != shownWave || nextType != type || nextFrame != frame || ! drawnOnce)
            {
                layer = layerNow;
                shownWave = wave;
                type = nextType;
                frame = nextFrame;
                drawnOnce = true;
                editing = nullptr;
                repaint();
            }
        }

        int shownFrame() const noexcept               { return frame; }

        void mouseDown (const juce::MouseEvent& e) override
        {
            editing = std::make_shared<synth::WaveData> (shownWave != nullptr ? *shownWave : synth::sineWave());
            editLayer = layer;
            lastSample = -1;
            draw (e.position);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (editing != nullptr)
                draw (e.position);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            if (editing == nullptr)
                return;
            auto done = std::move (editing);
            editing = nullptr;
            // Drawing on an analog oscillator also switches it to Drawn.
            synth.setWave (editLayer, oscillator, std::move (done), type == 0 ? 1 : -1, "Draw wave");
            if (onChange != nullptr)
                onChange();
        }

        std::function<void()> onChange;

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat();
            g.setColour (palette::well);
            g.fillRoundedRectangle (area, 5.0f);
            g.setColour (palette::panelEdge);
            g.drawHorizontalLine (getHeight() / 2, 0.0f, area.getWidth());
            const synth::WaveData* data = editing != nullptr ? editing.get() : shownWave.get();
            juce::Path line;
            const int points = juce::jmax (2, getWidth());
            for (int x = 0; x < points; ++x)
            {
                const int sample = x * (synth::waveFrameSize - 1) / (points - 1);
                const float v = data != nullptr
                    ? static_cast<float> (data->samples[static_cast<std::size_t> (
                          juce::jmin (frame, data->frames() - 1) * synth::waveFrameSize + sample)]) / 32767.0f
                    : std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (sample) / synth::waveFrameSize);
                const float y = area.getHeight() * (0.5f - 0.46f * v);
                if (x == 0) line.startNewSubPath (0.0f, y);
                else line.lineTo (static_cast<float> (x), y);
            }
            g.setColour (type == 0 ? palette::faint : palette::accent);
            g.strokePath (line, juce::PathStrokeType (1.6f));
            if (type == 0)
                drawText (g, "Type is Analog: this wave is not playing. Drawing switches to Drawn.",
                          getLocalBounds().removeFromBottom (20), palette::quiet, 11.5f);
        }

    private:
        // Sets the samples from the last point to this one, in a straight line.
        void draw (juce::Point<float> at)
        {
            const int width = juce::jmax (2, getWidth()), height = juce::jmax (2, getHeight());
            const int sample = juce::jlimit (0, synth::waveFrameSize - 1,
                                             juce::roundToInt (at.x / static_cast<float> (width - 1) * (synth::waveFrameSize - 1)));
            const float v = juce::jlimit (-1.0f, 1.0f, (0.5f - at.y / static_cast<float> (height)) / 0.46f);
            const int from = lastSample < 0 ? sample : lastSample;
            const float fromValue = lastSample < 0 ? v : lastValue;
            const int base = juce::jmin (frame, editing->frames() - 1) * synth::waveFrameSize;
            const int step = sample >= from ? 1 : -1;
            for (int i = from; ; i += step)
            {
                const float t = sample == from ? 1.0f : static_cast<float> (i - from) / static_cast<float> (sample - from);
                editing->samples[static_cast<std::size_t> (base + i)]
                    = static_cast<std::int16_t> (juce::roundToInt ((fromValue + t * (v - fromValue)) * 32767.0f));
                if (i == sample)
                    break;
            }
            lastSample = sample;
            lastValue = v;
            repaint();
        }

        SynthProcessor& synth;
        std::shared_ptr<const synth::WaveData> shownWave;
        std::shared_ptr<synth::WaveData> editing;
        int layer = 0, editLayer = 0, type = 0, frame = 0, lastSample = -1;
        float lastValue = 0.0f;
        bool drawnOnce = false;
    };

    // F10: a route source. Dragged onto a control, it adds a route to it.
    class SourceChip final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        SourceChip (const ui::Item& i, synth::ModSource s) : item (i), source (s)
        {
            setTooltip (juce::String (ui::sourceLabel (s)) + ": drag onto a control to add a route to it");
            setTitle (juce::String (ui::sourceLabel (s)) + " route source. The Modulation page does the same by keyboard");
            setComponentID (juce::String (i.key));
            setRepaintsOnMouseActivity (true);
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }

        const ui::Item item;
        const synth::ModSource source;
        // Positions are in the parent's coordinates.
        std::function<void (synth::ModSource, juce::Point<int>)> onDrag, onDrop;

        void mouseDrag (const juce::MouseEvent& e) override
        {
            dragging = dragging || e.getDistanceFromDragStart() >= 4;
            if (dragging && onDrag != nullptr)
                onDrag (source, getPosition() + e.getPosition());
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (dragging && onDrop != nullptr)
                onDrop (source, getPosition() + e.getPosition());
            dragging = false;
        }

        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (isMouseOver() ? palette::accentDim : palette::control);
            g.fillRoundedRectangle (area, 10.0f);
            drawText (g, juce::String (item.label), getLocalBounds(), palette::text, 11.0f);
        }

    private:
        bool dragging = false;
    };

    // A line colour for each source, so that cables can be told apart.
    inline juce::Colour cableColour (synth::ModSource source)
    {
        return juce::Colour::fromHSV (std::fmod (0.46f + 0.137f * static_cast<float> (static_cast<int> (source)), 1.0f),
                                      0.55f, 0.95f, 1.0f);
    }

    // F10: the cables of the edited layer's routes, over the page. Only the two handles
    // on each cable take the mouse; everything else goes through to the controls.
    //   round handle at the target  drag to another control to move the route, or to an
    //                               empty place to remove it
    //   square handle on the line   drag up or down to change the depth
    // Each gesture is one undo step.
    class CableLayer final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        struct Cable
        {
            int slot;
            synth::RouteIdentity route;
            float depthPercent;
            juce::Point<float> from, to, mid;
        };
        struct Target
        {
            synth::ModDest destination;
            juce::Rectangle<int> area;
        };

        explicit CableLayer (SynthProcessor& p) : synth (p)
        {
            setComponentID ("cable.layer");
            setInterceptsMouseClicks (true, false);
        }
        ~CableLayer() override                        { endDepthDrag(); }

        std::function<void()> onChange;
        std::function<void (const juce::String&)> onHelp;

        // What the page shows now: where each source and each target is.
        void setPage (int layerNow, std::vector<std::pair<synth::ModSource, juce::Point<float>>> sourcePoints,
                      std::vector<Target> targetAreas)
        {
            if (layerNow != layer)
                endDepthDrag();
            layer = layerNow;
            sources = std::move (sourcePoints);
            targets = std::move (targetAreas);
            pageChanged = true;
        }

        void refresh (const synth::ParameterValues& values, bool visible)
        {
            std::vector<Cable> next;
            std::array<int, synth::numModDests> arrived {};
            if (visible)
                for (int slot = 0; slot < synth::numRoutes; ++slot)
                {
                    const auto route = synth.route (slot, layer);
                    if (! route.isUsed())
                        continue;
                    const Target* target = nullptr;
                    for (const auto& t : targets)
                        if (t.destination == route.dest)
                            target = &t;
                    if (target == nullptr)
                        continue;                     // its control is on another page
                    Cable c;
                    c.slot = slot;
                    c.route = route;
                    c.depthPercent = values[static_cast<std::size_t> (SynthProcessor::routeDepthParameter (slot, layer))];
                    for (const auto& s : sources)
                        if (s.first == route.source)
                            c.from = s.second;
                    // Several routes to one control end side by side.
                    const int nth = arrived[static_cast<std::size_t> (route.dest)]++;
                    const auto area = target->area.toFloat();
                    c.to = { juce::jmin (area.getRight() - 6.0f, area.getX() + 8.0f + 11.0f * static_cast<float> (nth % 6)),
                             area.getY() + 7.0f + 11.0f * static_cast<float> (nth / 6) };
                    c.mid = pointOn (c, 0.72f);
                    next.push_back (c);
                }
            const bool same = ! pageChanged && next.size() == cables.size()
                              && std::equal (next.begin(), next.end(), cables.begin(), [] (const Cable& a, const Cable& b)
                                 { return a.slot == b.slot && a.route == b.route && a.depthPercent == b.depthPercent; });
            if (! same)
            {
                cables = std::move (next);
                pageChanged = false;
                repaint();
            }
        }

        const std::vector<Cable>& shownCables() const noexcept     { return cables; }

        // The destination under a point, or none.
        synth::ModDest targetAt (juce::Point<int> at) const
        {
            for (const auto& t : targets)
                if (t.area.contains (at))
                    return t.destination;
            return synth::ModDest::none;
        }

        // A source being dragged from its chip.
        void dragSource (synth::ModSource source, juce::Point<int> at)
        {
            rubber = true;
            rubberColour = cableColour (source);
            rubberFrom = {};
            for (const auto& s : sources)
                if (s.first == source)
                    rubberFrom = s.second;
            rubberTo = at.toFloat();
            repaint();
        }

        // Dropped: a new route at 25%, in the lowest free slot. One undo step.
        bool dropSource (synth::ModSource source, juce::Point<int> at)
        {
            rubber = false;
            repaint();
            const auto destination = targetAt (at);
            if (destination == synth::ModDest::none)
                return false;
            const int slot = synth.lowestFreeRouteSlot (layer);
            if (slot < 0)
            {
                if (onHelp != nullptr)
                    onHelp ("All 64 routes of this layer are in use, so no more can be added");
                return false;
            }
            const bool added = synth.addRoute (slot, { source, destination, synth::ModSource::none }, layer, newDepthPercent);
            if (added && onChange != nullptr)
                onChange();
            return added;
        }

        static constexpr float newDepthPercent = 25.0f;

        bool hitTest (int x, int y) override
        {
            return grabbed != Grab::none || handleAt ({ static_cast<float> (x), static_cast<float> (y) }).first != Grab::none;
        }

        void mouseMove (const juce::MouseEvent& e) override
        {
            const auto [kind, n] = handleAt (e.position);
            if (kind == Grab::none)
                return;
            const auto& c = cables[static_cast<std::size_t> (n)];
            juce::String text = juce::String (ui::sourceLabel (c.route.source)) + " to "
                                + ui::destinationLabel (c.route.dest) + ", " + juce::String (c.depthPercent, 0) + "%. ";
            text << (kind == Grab::end ? "Drag the dot to another control to move it, or to an empty place to remove it"
                                       : "Drag the square up or down to change the depth");
            setTooltip (text);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const auto [kind, n] = handleAt (e.position);
            grabbed = kind;
            if (kind == Grab::none)
                return;
            grabbedCable = cables[static_cast<std::size_t> (n)];
            grabbedLayer = layer;
            lastY = e.getScreenPosition().y;
            dragged = false;
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (grabbed == Grab::none || (! dragged && e.getDistanceFromDragStart() < 2))
                return;
            if (grabbed == Grab::end)
            {
                dragged = true;
                rubber = true;
                rubberColour = cableColour (grabbedCable.route.source);
                rubberFrom = grabbedCable.from;
                rubberTo = e.position;
                repaint();
                return;
            }
            const int index = SynthProcessor::routeDepthParameter (grabbedCable.slot, grabbedLayer);
            if (! dragged)
            {
                dragged = true;
                dragPosition = synth.parameter (index).getValue();
                synth.beginEdit (index);
            }
            const int y = e.getScreenPosition().y;
            dragPosition = ui::dragBy (dragPosition, y - lastY, e.mods.isShiftDown());
            lastY = y;
            synth.continueEdit (index, static_cast<float> (dragPosition));
            if (onChange != nullptr)
                onChange();
        }

        void mouseUp (const juce::MouseEvent& e) override
        {
            if (grabbed == Grab::end && dragged)
            {
                rubber = false;
                const auto destination = targetAt (e.getPosition());
                // The route may have gone while it was held (a preset, undo or a project).
                if (synth.route (grabbedCable.slot, grabbedLayer) == grabbedCable.route && grabbedLayer == layer)
                {
                    if (destination == synth::ModDest::none)
                        synth.removeRoute (grabbedCable.slot, grabbedLayer);
                    else if (destination != grabbedCable.route.dest)
                    {
                        auto moved = grabbedCable.route;
                        moved.dest = destination;
                        synth.changeRoute (grabbedCable.slot, moved, grabbedLayer);
                    }
                }
                grabbed = Grab::none;
                repaint();
                if (onChange != nullptr)
                    onChange();
                return;
            }
            endDepthDrag();
            grabbed = Grab::none;
        }

        void paint (juce::Graphics& g) override
        {
            for (const auto& c : cables)
            {
                const auto colour = cableColour (c.route.source);
                juce::Path path;
                path.startNewSubPath (c.from);
                for (int i = 1; i <= 24; ++i)
                    path.lineTo (pointOn (c, static_cast<float> (i) / 24.0f));
                g.setColour (colour.withAlpha (0.45f));
                g.strokePath (path, juce::PathStrokeType (1.4f));
                g.setColour (colour);
                g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c.to));
                g.fillRect (juce::Rectangle<float> (7.0f, 7.0f).withCentre (c.mid));
                g.setColour (palette::well);
                g.drawEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c.to), 1.0f);
            }
            if (rubber)
            {
                g.setColour (rubberColour);
                g.drawLine ({ rubberFrom, rubberTo }, 2.0f);
                const auto destination = targetAt (rubberTo.toInt());
                if (destination != synth::ModDest::none)
                    for (const auto& t : targets)
                        if (t.destination == destination)
                            g.drawRoundedRectangle (t.area.toFloat().reduced (1.0f), 5.0f, 2.0f);
            }
        }

    private:
        enum class Grab { none, end, depth };

        static juce::Point<float> pointOn (const Cable& c, float t)
        {
            // Down from the chip, then into the target from above.
            const juce::Point<float> a = c.from, b { c.from.x, c.from.y + 60.0f }, d = c.to,
                                     cc { c.to.x, c.to.y - 50.0f };
            const float u = 1.0f - t;
            return a * (u * u * u) + b * (3.0f * u * u * t) + cc * (3.0f * u * t * t) + d * (t * t * t);
        }

        std::pair<Grab, int> handleAt (juce::Point<float> at) const
        {
            for (int n = static_cast<int> (cables.size()) - 1; n >= 0; --n)
            {
                if (cables[static_cast<std::size_t> (n)].to.getDistanceFrom (at) <= 5.5f)
                    return { Grab::end, n };
                if (cables[static_cast<std::size_t> (n)].mid.getDistanceFrom (at) <= 5.0f)
                    return { Grab::depth, n };
            }
            return { Grab::none, -1 };
        }

        void endDepthDrag()
        {
            if (grabbed == Grab::depth && dragged)
                synth.endEdit (SynthProcessor::routeDepthParameter (grabbedCable.slot, grabbedLayer));
            if (grabbed == Grab::depth)
                grabbed = Grab::none;
            dragged = false;
        }

        SynthProcessor& synth;
        int layer = 0, grabbedLayer = 0, lastY = 0;
        std::vector<std::pair<synth::ModSource, juce::Point<float>>> sources;
        std::vector<Target> targets;
        std::vector<Cable> cables;
        Cable grabbedCable {};
        Grab grabbed = Grab::none;
        bool dragged = false, rubber = false, pageChanged = true;
        double dragPosition = 0.0;
        juce::Colour rubberColour;
        juce::Point<float> rubberFrom, rubberTo;
    };
} // namespace screen
