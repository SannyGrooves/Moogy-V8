#include "PluginEditor.h"

#include "Library.h"
#include "LibraryPage.h"
#include "LiveWidgets.h"
#include "ModulationPage.h"
#include "PlayPage.h"
#include "ScreenWidgets.h"

#include <cmath>
#include <vector>

using namespace screen;

// ---------------------------------------------------------------- The page

// Always 1400 x 800 in its own coordinates; the editor scales it.
class ScreenView final : public juce::Component
{
public:
    explicit ScreenView (SynthProcessor& p) : synth (p)
    {
        setSize (ui::designWidth, ui::designHeight);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        setWantsKeyboardFocus (true);                            // for the shortcuts

        for (const auto& item : ui::screen().items)
        {
            std::unique_ptr<juce::Component> child;
            switch (item.widget)
            {
                case ui::Widget::knob:
                {
                    auto knob = std::make_unique<Knob> (item, synth);
                    knob->onTypeRequest = [this] (ParameterControl& c) { openTyping (c); };
                    parameterControls.push_back (knob.get());
                    child = std::move (knob);
                    break;
                }
                case ui::Widget::bar:
                {
                    auto bar = std::make_unique<Bar> (item, synth);
                    bar->onTypeRequest = [this] (ParameterControl& c) { openTyping (c); };
                    parameterControls.push_back (bar.get());
                    child = std::move (bar);
                    break;
                }
                case ui::Widget::segmented:
                case ui::Widget::toggle:
                {
                    auto segments = std::make_unique<Segments> (item, synth);
                    parameterControls.push_back (segments.get());
                    child = std::move (segments);
                    break;
                }
                case ui::Widget::preview:
                {
                    auto preview = std::make_unique<Preview> (item);
                    previews.push_back (preview.get());
                    child = std::move (preview);
                    break;
                }
                case ui::Widget::button:
                {
                    auto button = std::make_unique<PlainButton> (item);
                    connect (*button);
                    buttons.push_back (button.get());
                    child = std::move (button);
                    break;
                }
                case ui::Widget::poolSelector:
                {
                    auto selector = std::make_unique<PoolSelector> (item, synth);
                    poolSelector = selector.get();
                    child = std::move (selector);
                    break;
                }
                case ui::Widget::routeList:
                {
                    auto list = std::make_unique<RouteList> (item, synth);
                    routeList = list.get();
                    list->onTypeRequest = [this] (ParameterControl& c) { openTyping (c); };
                    list->onScroll = [this] { if (dynamic_cast<RouteDepth*> (typingFor.getComponent()) != nullptr) finishTyping (false); };
                    list->onChange = [this] { refresh(); };
                    child = std::move (list);
                    break;
                }
                case ui::Widget::presetList:
                {
                    auto list = std::make_unique<PresetList> (item);
                    presetList = list.get();
                    list->onChoose = [this] (const juce::String& name) { loadFromList (name); };
                    child = std::move (list);
                    break;
                }
                case ui::Widget::nameBox:
                {
                    auto box = std::make_unique<NameBox> (item);
                    if (item.key == "library.search")
                    {
                        searchBox = box.get();
                        box->editor.onTextChange = [this] { applyFilters(); };
                    }
                    else if (item.key == "library.tags")
                    {
                        tagsBox = box.get();
                        box->editor.onReturnKey = [this] { setTags(); };
                    }
                    else
                    {
                        nameBox = box.get();
                        box->editor.onReturnKey = [this] { saveAs(); };
                    }
                    child = std::move (box);
                    break;
                }
                case ui::Widget::tagFilter:
                {
                    auto box = std::make_unique<juce::ComboBox>();
                    box->setComponentID (juce::String (item.key));
                    box->setTitle (juce::String (item.label));
                    box->setTooltip (juce::String (item.note));
                    tagFilter = box.get();
                    box->onChange = [this]
                    {
                        filter.tag = tagFilter->getSelectedId() > 1 ? tagFilter->getText() : juce::String();
                        applyFilters();
                    };
                    child = std::move (box);
                    break;
                }
                case ui::Widget::choice:
                {
                    auto box = std::make_unique<Choice> (item, synth);
                    choices.push_back (box.get());
                    parameterControls.push_back (box.get());
                    child = std::move (box);
                    break;
                }
                case ui::Widget::number:
                {
                    auto number = std::make_unique<Number> (item, synth);
                    number->onTypeRequest = [this] (ParameterControl& c) { openTyping (c); };
                    numbers.push_back (number.get());
                    parameterControls.push_back (number.get());
                    child = std::move (number);
                    break;
                }
                case ui::Widget::waveEditor:
                {
                    auto editor = std::make_unique<WaveEditor> (item, synth, static_cast<int> (waveEditors.size()));
                    editor->onChange = [this] { refresh(); };
                    waveEditors.push_back (editor.get());
                    child = std::move (editor);
                    break;
                }
                case ui::Widget::tile:
                {
                    auto tile = std::make_unique<Tile> (item);
                    tiles.push_back (tile.get());
                    child = std::move (tile);
                    break;
                }
                case ui::Widget::chip:
                {
                    const int source = synth::nameIndex (synth::modSourceNames, item.key.substr (5).c_str());
                    auto chip = std::make_unique<SourceChip> (item, static_cast<synth::ModSource> (juce::jmax (0, source)));
                    chip->onDrag = [this] (synth::ModSource from, juce::Point<int> at) { cables.dragSource (from, at); };
                    chip->onDrop = [this] (synth::ModSource from, juce::Point<int> at)
                    {
                        cables.dropSource (from, at);
                        refresh();
                    };
                    chips.push_back (chip.get());
                    child = std::move (chip);
                    break;
                }
                case ui::Widget::bandMeter:
                {
                    auto meter = std::make_unique<BandMeter> (item);
                    bandMeter = meter.get();
                    child = std::move (meter);
                    break;
                }
                case ui::Widget::peakMeter:
                {
                    auto meter = std::make_unique<PeakMeter> (item);
                    peakMeter = meter.get();
                    child = std::move (meter);
                    break;
                }
                case ui::Widget::xyPad:
                {
                    auto pad = std::make_unique<XYPad> (item, synth);
                    xyPad = pad.get();
                    child = std::move (pad);
                    break;
                }
                case ui::Widget::wheel:
                {
                    const bool isPitch = item.key == "wheel.pitch";
                    auto wheel = std::make_unique<Wheel> (item, synth, isPitch);
                    (isPitch ? pitchWheel : modWheel) = wheel.get();
                    child = std::move (wheel);
                    break;
                }
                case ui::Widget::mappingList:
                {
                    auto list = std::make_unique<MappingList> (item, synth);
                    mappingList = list.get();
                    list->onChange = [this] { refresh(); };
                    child = std::move (list);
                    break;
                }
                case ui::Widget::amountSlider:
                {
                    auto slider = std::make_unique<AmountSlider> (item, synth);
                    amountSlider = slider.get();
                    child = std::move (slider);
                    break;
                }
                case ui::Widget::heading:
                case ui::Widget::readout:
                    break;                                       // drawn by paint()
            }
            if (child != nullptr)
            {
                child->setBounds (toJuce (item.rect));
                addAndMakeVisible (*child);
                childPages.push_back (item.page);
                children.push_back (std::move (child));
            }
        }

        // Over the page's controls, under the typing box and any message.
        cables.onChange = [this] { refresh(); };
        addAndMakeVisible (cables);
        cables.setBounds (getLocalBounds());

        // CC learn: over the page and the cables, under the typing box and any message.
        learnLayer.controlAt = [this] (juce::Point<int> at) { return controlUnder (at); };
        learnLayer.onPick = [this] (ParameterControl& control)
        {
            synth.startLearn (control.index);
            learnAsked = control.index;
            refresh();
        };
        addChildComponent (learnLayer);
        learnLayer.setBounds (getLocalBounds());

        typing.setComponentID ("typing");
        typing.setJustification (juce::Justification::centred);
        typing.setFont (font (12.0f));
        typing.setTitle ("Type a value");
        typing.onReturnKey = [this] { finishTyping (true); };
        typing.onEscapeKey = [this] { finishTyping (false); };
        typing.onFocusLost = [this] { finishTyping (false); };
        addChildComponent (typing);

        warningClose.setButtonText ("Dismiss");
        warningClose.onClick = [this] { dismissed = warningKey; showWarning(); };
        addChildComponent (warningClose);
        warningClose.setBounds (752, 73, 80, 21);
        addChildComponent (overlay);
        overlay.setBounds (getLocalBounds());
        overlay.onShownOrHidden = [this] { showWarning(); };

        addMouseListener (this, true);                           // for the help line
        showPage (ui::Page::sound);
    }

    ~ScreenView() override
    {
        typing.onFocusLost = nullptr;
        if (learning)
            synth.cancelLearn();                                 // no unseen learn is left waiting
        removeMouseListener (this);
        chooser = nullptr;
        overlay.onShownOrHidden = nullptr;
    }

    ui::Page currentPage() const noexcept                { return page; }

    juce::String readoutText (const std::string& key) const
    {
        const int at = ui::itemIndex (key);
        return at < 0 ? juce::String() : readout (ui::screen().items[static_cast<std::size_t> (at)]);
    }

    void showPage (ui::Page next)
    {
        finishTyping (false);
        page = next;
        for (std::size_t i = 0; i < children.size(); ++i)
            children[i]->setVisible (ui::isShownOn (childPages[i], page));
        markCurrentButtons();
        findTargets();
        if (page == ui::Page::library)
            rescan();
        refresh();
        repaint();
    }

    int editedLayer() const noexcept                     { return layer; }

    // Which layer the Sound, Wave/FM, Modulation, Motion and Effects pages show.
    void showLayer (int next)
    {
        if (next == layer || next < 0 || next >= synth::numLayers)
            return;
        finishTyping (false);
        layer = next;
        for (auto* c : parameterControls)
            if (c->item.followsLayer)
                c->bind (ui::onLayer (c->item.parameter, layer));
        if (routeList != nullptr)
            routeList->setLayer (layer);
        drawnOnce = false;
        havePicture = false;
        markCurrentButtons();
        findTargets();
        refresh();
        repaint();
    }

    // Phase 4: the live picture. `visible` is false while the window cannot be seen, and
    // the audio side then publishes nothing.
    void live (bool visible)
    {
        synth.setDisplayState (visible, layer);
        const double now = juce::Time::getMillisecondCounterHiRes();
        synth::DisplaySnapshot next;
        if (visible && synth.readDisplay (next))
        {
            picture = next;
            pictureAt = now;
            havePicture = true;
        }
        else if (havePicture && (! visible || now - pictureAt > pictureLifeMs))
            havePicture = false;
        showPicture();
    }

    void waveFileChosen (int oscillator, const juce::File& file)
    {
        synth.importWavetable (layer, oscillator, file);
        refresh();
    }

    // What happens after the file window. Public so that tests need no system window.
    void loadFileChosen (const juce::File& file)
    {
        if (presets::kindOf (file) == presets::Kind::m1p)
        {
            importFileChosen (file);                             // asks which synth first
            return;
        }
        synth.loadPresetFile (file);
        refresh();
    }

    // What happens after the export window. Public so that tests need no system window.
    void exportFolderChosen (const juce::File& folder)
    {
        rescan();
        const auto close = std::vector<Overlay::Choice> { { "overlay.close", "Close", nullptr } };
        if (folder == synth.presetFolder())
        {
            overlay.show ("Nothing exported", "That is the preset folder, where the favorites already are. "
                                              "Choose another folder.", close);
            return;
        }
        const auto report = library::exportFavorites (contents, folder);
        if (report.problem.isNotEmpty())
        {
            overlay.show ("Nothing exported", "Nothing was exported: " + report.problem + ".", close);
            refresh();
            return;
        }
        const int written = report.written.size();
        juce::String message;
        message << written << " of " << report.favorites << (report.favorites == 1 ? " favorite" : " favorites")
                << " exported to " << folder.getFullPathName() << ".";
        if (report.renamed.size() > 0)
            message << " " << report.renamed.size() << " got a new name, because a file with that name was already there.";
        if (report.failed.size() > 0)
            message << " " << report.failed.size() << " could not be written.";
        if (report.skipped.size() > 0)
            message << " " << report.skipped.size() << " skipped.";
        juce::String text;
        const auto section = [&text] (const char* title, const juce::StringArray& lines)
        {
            if (lines.isEmpty())
                return;
            text << title << "\n";
            for (const auto& line : lines)
                text << "  " << line << "\n";
            text << "\n";
        };
        section ("NOT WRITTEN", report.failed);
        section ("SKIPPED", report.skipped);
        section ("NEW NAMES (nothing was replaced)", report.renamed);
        section ("WRITTEN", report.written);
        overlay.show (written == report.favorites ? "Favorites exported" : "Export finished with problems",
                      message, close, text);
        refresh();
    }

    void importFileChosen (const juce::File& file)
    {
        const auto import = [this, file] (int synthNumber)
        {
            if (synth.importM1p (file, synthNumber))
                showImportReport();
            refresh();
        };
        overlay.show ("Import from " + file.getFileName(),
                      "Choose one synth. Its three oscillators, filters and envelopes become layer 1. The result is "
                      "approximate: it has not been checked by ear or against any hardware. Undo brings your sound back.",
                      { { "overlay.synth1", "Synth 1", [import] { import (1); } },
                        { "overlay.synth2", "Synth 2", [import] { import (2); } },
                        { "overlay.synth3", "Synth 3", [import] { import (3); } },
                        { "overlay.cancel", "Cancel", nullptr } });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        const int code = key.getKeyCode();
        const auto mods = key.getModifiers();
        if (learning && code == juce::KeyPress::returnKey)
            if (auto* control = dynamic_cast<ParameterControl*> (juce::Component::getCurrentlyFocusedComponent()))
            {
                learnLayer.onPick (*control);
                return true;
            }
        if (code == juce::KeyPress::escapeKey)
        {
            if (overlay.dismiss())
                return true;
            if (learning && ! typing.isVisible())
            {
                setLearning (false);
                return true;
            }
            if (typing.isVisible())
            {
                finishTyping (false);
                return true;
            }
            return routeList != nullptr && page == ui::Page::modulation && routeList->cancelDraft();
        }
        if (overlay.isVisible() || ! mods.isCommandDown() || mods.isAltDown())
            return false;
        const bool z = code == 'z' || code == 'Z';
       #if JUCE_MAC
        const bool y = false;
       #else
        const bool y = code == 'y' || code == 'Y';
       #endif
        if (! z && ! y)
            return false;
        finishTyping (false);
        if (y || mods.isShiftDown())
            synth.redo();
        else
            synth.undo();
        refresh();
        return true;
    }

    // ---------------- CC learn (F22)

    bool isLearning() const noexcept                     { return learning; }

    void setLearning (bool on)
    {
        finishTyping (false);
        learning = on;
        learnAsked = -1;
        learnNotice = juce::String();
        synth.cancelLearn();
        learnLayer.setVisible (on);
        markCurrentButtons();
        refresh();
    }

    // The parameter control at a point of the page, or nothing.
    ParameterControl* controlUnder (juce::Point<int> at)
    {
        for (std::size_t i = 0; i < children.size(); ++i)
        {
            auto& child = *children[i];
            if (! child.isVisible() || ! child.getBounds().contains (at))
                continue;
            for (auto* c = child.getComponentAt (at - child.getPosition()); c != nullptr && c != this;
                 c = c->getParentComponent())
                if (auto* control = dynamic_cast<ParameterControl*> (c))
                    return control;
        }
        return nullptr;
    }

    void refreshLearning()
    {
        synth.deliverControllerChanges();
        if (learning && learnAsked >= 0 && synth.learnTarget() < 0)
        {
            // A controller arrived. Say what it did, then leave learn mode.
            learning = false;
            learnAsked = -1;
            learnLayer.setVisible (false);
            learnNotice = synth.controllerReport();
            noticeUntil = juce::Time::getMillisecondCounterHiRes() + noticeMs;
            markCurrentButtons();
        }
        if (! learning)
            return;
        const int waitingFor = synth.learnTarget();
        std::vector<juce::Rectangle<int>> all;
        juce::Rectangle<int> armed;
        for (auto* control : parameterControls)
            if (control->isVisible())
            {
                all.push_back (getLocalArea (control, control->getLocalBounds()));
                if (control->index == waitingFor)
                    armed = all.back();
            }
        learnLayer.setOutlines (std::move (all), armed);
    }

    juce::String learnText() const
    {
        if (! learning)
        {
            const auto report = synth.controllerReport();
            return report.isNotEmpty() ? report
                                       : juce::String ("Press CC learn in the header, click a control, then move a hardware knob.");
        }
        const int target = synth.learnTarget();
        if (target < 0)
            return "CC learn: click a control. Escape or the CC learn button cancels.";
        return "CC learn: now move a hardware controller for "
               + juce::String (synth::params::table()[static_cast<std::size_t> (target)].name) + ". Escape cancels.";
    }

    juce::String padRoutesText() const
    {
        const auto values = synth.currentValues();
        const auto routes = synth.routeTable();
        const auto describe = [&] (synth::ModSource source, const char* name)
        {
            juce::StringArray moves;
            for (const auto& info : synth::params::table())
            {
                if (info.field != synth::params::Field::routeDepth)
                    continue;
                const auto& route = routes[static_cast<std::size_t> (info.layer)][static_cast<std::size_t> (info.index)];
                const auto at = static_cast<std::size_t> (synth::params::indexOf (info.id));
                if (values[at] != 0.0f && route.dest != synth::ModDest::none && route.source != synth::ModSource::none
                    && (route.source == source || route.via == source))
                    moves.add (juce::String (ui::destinationLabel (route.dest)) + " (layer " + juce::String (info.layer + 1) + ")");
            }
            const int total = moves.size();
            if (total == 0)
                return juce::String (name) + " moves nothing.";
            moves.removeRange (3, total);
            return juce::String (name) + " moves " + moves.joinIntoString (", ")
                   + (total > 3 ? " and " + juce::String (total - 3) + " more." : juce::String ("."));
        };
        return describe (synth::ModSource::padX, "Pad X") + "\n" + describe (synth::ModSource::padY, "Pad Y");
    }

    void refresh()
    {
        refreshLearning();
        const auto values = synth.currentValues();
        const auto routes = synth.routeTable();
        const bool usedX = ui::padSourceIsUsed (synth::ModSource::padX, values, routes);
        const bool usedY = ui::padSourceIsUsed (synth::ModSource::padY, values, routes);
        for (auto* c : parameterControls)
        {
            const auto field = c->parameter->details().field;
            if (field == synth::params::Field::padX || field == synth::params::Field::padY)
                c->outsideReason = juce::String (ui::padReason (c->index, values, routes));
            c->refresh (values);
        }
        if (xyPad != nullptr)
            xyPad->refresh (usedX, usedY);
        if (mappingList != nullptr)
            mappingList->refresh();
        std::array<std::shared_ptr<const synth::WaveData>, synth::numOscillators> waves;
        for (int o = 0; o < synth::numOscillators; ++o)
            waves[static_cast<std::size_t> (o)] = synth.wave (layer, o);
        if (! drawnOnce || values != lastValues || waves != lastWaves)
        {
            auto patch = std::make_unique<synth::Patch>();
            synth::buildPatch (*patch, synth::params::table(), values, synth::AudioSession {});
            for (auto* p : previews)
            {
                const int number = juce::String (p->item.key).getTrailingIntValue() - 1;
                const bool oscillator = juce::String (p->item.key).startsWith ("preview.osc");
                p->update (patch->layer[static_cast<std::size_t> (layer)],
                           oscillator ? waves[static_cast<std::size_t> (number)].get() : nullptr);
            }
            lastValues = values;
            lastWaves = waves;
            drawnOnce = true;
        }
        for (auto* editor : waveEditors)
            editor->refresh (layer, values);
        const bool on = values[static_cast<std::size_t> (layerParameter (layer, "on"))] >= 0.5f;
        if (on != layerShownOn)
        {
            layerShownOn = on;
            repaint();                                           // the panel titles say it
        }
        cables.refresh (values, cablesShown);
        if (poolSelector != nullptr)
            poolSelector->refresh();
        if (amountSlider != nullptr)
            amountSlider->refresh();
        if (routeList != nullptr && page == ui::Page::modulation)
            routeList->refresh (values);
        if (presetList != nullptr)
        {
            const int at = loadedEntry();
            presetList->setCurrent (at >= 0 ? contents.entries[static_cast<std::size_t> (at)].name : juce::String());
        }
        refreshBrowser();
        refreshButtons();

        refreshReadouts();

        juce::String text = synth.loadMessage();
        if (synth.preparedRate() > 0.0 && ! synth.rateIsSupported())
            text = "Unsupported sample rate " + juce::String (synth.preparedRate() / 1000.0, 1)
                   + " kHz: supported rates are 44.1 to 192 kHz.  " + text;
        // A new message with the same words as a dismissed one is shown again.
        const juce::String key = text.isEmpty() ? juce::String() : juce::String (synth.messageNumber()) + "|" + text;
        if (key != warningKey)
        {
            warningKey = key;
            warning = text;
            showWarning();
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (palette::background);
        g.setColour (palette::panel);
        g.fillRect (0, 0, ui::designWidth, 68);

        for (const auto& panel : ui::screen().panels)
        {
            if (! ui::isShownOn (panel.page, page))
                continue;
            const auto area = toJuce (panel.rect).toFloat();
            g.setColour (palette::panel);
            g.fillRoundedRectangle (area, 7.0f);
            g.setColour (palette::panelEdge);
            g.drawRoundedRectangle (area.reduced (0.5f), 7.0f, 1.0f);
            auto title = juce::String (panel.title);
            if (panel.perLayer)
                title << " (layer " << (layer + 1) << (layerShownOn ? "" : ", off") << ")";
            drawText (g, title,
                      toJuce ({ panel.rect.x + 10, panel.rect.y + 2, panel.rect.w - 20, ui::panelTitleHeight - 2 }),
                      palette::accent, 12.0f, juce::Justification::centredLeft, true);
        }
        if (page == ui::Page::sound)
            paintSourceBars (g);

        int next = 0;
        for (const auto& item : ui::screen().items)
        {
            const auto area = toJuce (item.rect);
            if (item.widget == ui::Widget::readout && ! ui::isShownOn (item.page, page))
            {
                ++next;
                continue;
            }
            if (item.widget == ui::Widget::heading && ui::isShownOn (item.page, page))
            {
                if (item.key == "title")
                {
                    drawText (g, juce::String (item.label), area.withTrimmedBottom (18), palette::text, 28.0f,
                              juce::Justification::centredLeft, true);
                    drawText (g, "Development build, not released", area.withTrimmedTop (36), palette::quiet, 11.5f,
                              juce::Justification::centredLeft);
                }
                else
                {
                    const bool caption = item.key == "previews.caption";
                    drawText (g, juce::String (item.label), area, caption ? palette::faint : palette::quiet,
                              caption ? 11.5f : 12.5f,
                              caption || item.key == "routing.caption" || item.key == "quick.routing.caption"
                                  ? juce::Justification::centredRight
                                                                       : juce::Justification::centredLeft);
                }
            }
            else if (item.widget == ui::Widget::readout)
            {
                const juce::String text = readouts[next++];
                if (item.key == "help" || item.key == "routes" || item.key == "route.count" || item.key == "midi.count"
                    || item.key == "library.path" || item.key == "library.count" || item.key == "library.selected"
                    || item.key == "tube.description")
                    drawText (g, text, area, item.key == "help" ? palette::text : palette::quiet, 12.0f,
                              juce::Justification::centredLeft);
                else
                {
                    drawText (g, juce::String (item.label), area.withHeight (16), palette::quiet, 11.5f);
                    drawText (g, text, area.withTrimmedTop (17), palette::text, 12.0f);
                }
            }
        }
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (! warningClose.isVisible())
            return;
        const juce::Rectangle<int> strip (8, 70, 828, 27);      // covers the layer tabs, not the page buttons
        g.setColour (palette::well);
        g.fillRoundedRectangle (strip.toFloat(), 5.0f);
        g.setColour (palette::warning);
        g.drawRoundedRectangle (strip.toFloat().reduced (0.5f), 5.0f, 1.0f);
        drawText (g, warning, strip.reduced (10, 0).withTrimmedRight (90), palette::warning, 12.5f, juce::Justification::centredLeft);
        {
            const juce::Graphics::ScopedSaveState saved (g);
            g.setOrigin (warningClose.getPosition());
            warningClose.paintEntireComponent (g, true);
        }
    }

    void mouseEnter (const juce::MouseEvent& e) override   { showHelp (e.eventComponent); }
    void mouseDrag (const juce::MouseEvent& e) override    { showHelp (e.eventComponent); }
    void mouseExit (const juce::MouseEvent&) override      { hovered = nullptr; }

private:
    static int layerParameter (int l, const char* name)
    {
        return synth::params::indexOf ("l" + std::to_string (l + 1) + "_" + name);
    }
    bool isOn (int parameter) const                      { return synth.parameter (parameter).plainValue() >= 0.5f; }

    int routesOnLayer (int l) const
    {
        int n = 0;
        for (int slot = 0; slot < synth::numRoutes; ++slot)
            n += synth.route (slot, l).isUsed() ? 1 : 0;
        return n;
    }

    juce::String clockText() const
    {
        switch (synth.clockInUse())
        {
            case synth::ClockSource::host:      return "host";
            case synth::ClockSource::midi:      return "MIDI clock";
            case synth::ClockSource::automatic:
            case synth::ClockSource::internal:  break;
        }
        const int chosen = juce::roundToInt (synth.parameter (synth::params::indexOf ("global_clock_source")).plainValue());
        if (chosen == static_cast<int> (synth::ClockSource::internal))
            return "internal";
        if (chosen == static_cast<int> (synth::ClockSource::midi))
            return "no MIDI clock";
        return "no host tempo";
    }

    juce::String layerText (int l) const
    {
        const auto value = [this, l] (const char* name) { return synth.parameter (layerParameter (l, name)).plainValue(); };
        bool anySolo = false;
        for (int other = 0; other < synth::numLayers; ++other)
            anySolo = anySolo || (isOn (layerParameter (other, "on")) && isOn (layerParameter (other, "solo")));
        juce::String state;
        if (value ("on") < 0.5f)                      state = "Off: this layer makes no sound";
        else if (value ("key_low") > value ("key_high")) state = "On, but no note: lowest key is above highest";
        else if (value ("mute") >= 0.5f)              state = "Muted";
        else if (anySolo && value ("solo") < 0.5f)    state = "Silent: another layer is soloed";
        else                                          state = "Playing";
        return state + "\nRoutes: " + juce::String (routesOnLayer (l));
    }

    void markCurrentButtons()
    {
        const std::pair<const char*, ui::Page> pages[] = {
            { "page.sound", ui::Page::sound }, { "page.filters", ui::Page::filters },
            { "page.wave", ui::Page::wave }, { "page.modulation", ui::Page::modulation },
            { "page.motion", ui::Page::motion }, { "page.effects", ui::Page::effects },
            { "page.layers", ui::Page::layers }, { "page.play", ui::Page::play }, { "page.library", ui::Page::library },
            { "page.output", ui::Page::output } };
        for (auto* b : buttons)
        {
            bool now = b->item.key == "layer" + std::to_string (layer + 1) || (b->item.key == "cables" && cablesShown)
                       || (b->item.key == "midi.learn" && learning);
            for (const auto& [key, which] : pages)
                now = now || (b->item.key == key && page == which);
            if (b->current != now)
            {
                b->current = now;
                b->repaint();
            }
        }
    }

    // Where each route source and each route target is on the page now.
    void findTargets()
    {
        std::vector<std::pair<synth::ModSource, juce::Point<float>>> sources;
        for (auto* chip : chips)
            sources.emplace_back (chip->source, juce::Point<float> (static_cast<float> (chip->getBounds().getCentreX()),
                                                                    static_cast<float> (chip->getBottom() - 2)));
        std::vector<CableLayer::Target> targets;
        for (std::size_t i = 0; i < children.size(); ++i)
        {
            if (! ui::isShownOn (childPages[i], page))
                continue;
            if (auto* control = dynamic_cast<ParameterControl*> (children[i].get()))
            {
                const auto destination = ui::destinationOf (control->index);
                if (destination != synth::ModDest::none
                    && synth::params::table()[static_cast<std::size_t> (control->index)].layer == layer)
                    targets.push_back ({ destination, control->getBounds() });
            }
            else if (auto* tile = dynamic_cast<Tile*> (children[i].get()))
                targets.push_back ({ tile->destination(), tile->getBounds() });
        }
        cables.setPage (layer, std::move (sources), std::move (targets));
    }

    // The title of the envelope or LFO panel of source `n` (0 to 2: envelopes), or nothing.
    static juce::Rectangle<int> sourceTitle (int n)
    {
        const auto wanted = n < synth::numEnvelopes ? "ENVELOPE " + std::to_string (n + 1)
                                                    : "LFO " + std::to_string (n - synth::numEnvelopes + 1);
        for (const auto& panel : ui::screen().panels)
            if (panel.page == ui::Page::sound && panel.title.rfind (wanted, 0) == 0)
                return toJuce ({ panel.rect.right() - 150, panel.rect.y + 2, 140, ui::panelTitleHeight - 2 });
        return {};
    }

    void paintSourceBars (juce::Graphics& g)
    {
        for (int n = 0; n < synth::numShownSources; ++n)
        {
            auto area = sourceTitle (n);
            auto bar = area.removeFromRight (60).reduced (0, 5).toFloat();
            if (shownSources.on)
            {
                g.setColour (palette::well);
                g.fillRect (bar);
                const float v = juce::jlimit (-1.0f, 1.0f, shownSources.value[static_cast<std::size_t> (n)]);
                const bool lfo = n >= synth::numEnvelopes;                // two-sided
                const float zero = lfo ? bar.getCentreX() : bar.getX();
                const float to = zero + v * (lfo ? bar.getWidth() * 0.5f : bar.getWidth());
                g.setColour (palette::warning);
                g.fillRect (juce::Rectangle<float> (juce::jmin (zero, to), bar.getY(), std::abs (to - zero), bar.getHeight()));
            }
            if (n >= synth::numEnvelopes && shownSources.hz[static_cast<std::size_t> (n - synth::numEnvelopes)] >= 0.0f)
                drawText (g, juce::String (shownSources.hz[static_cast<std::size_t> (n - synth::numEnvelopes)], 2) + " Hz",
                          area.withTrimmedRight (6), palette::warning, 11.5f, juce::Justification::centredRight);
        }
    }

    void showPicture()
    {
        // The wheels show what the engine has, whether it came from the screen or MIDI.
        if (havePicture)
        {
            if (pitchWheel != nullptr)
                pitchWheel->follow (picture.pitchBend);
            if (modWheel != nullptr)
                modWheel->follow (picture.modWheel);
        }
        const bool voice = havePicture && picture.voice && picture.layer == layer;
        const auto synced = [this] (int l)
        {
            return isOn (layerParameter (layer, ("lfo" + std::to_string (l + 1) + "_sync").c_str()));
        };
        for (auto* control : parameterControls)
        {
            float position = -1.0f;
            const auto destination = ui::destinationOf (control->index);
            const auto& info = control->parameter->details();
            if (voice && destination != synth::ModDest::none && info.layer == layer
                && ! (info.field == synth::params::Field::lfoRate && synced (info.index)))
                position = ui::livePosition (control->index, picture.destination[static_cast<std::size_t> (destination)]);
            control->setLive (position);
        }
        for (auto* tile : tiles)
        {
            juce::String reading;
            if (voice)
            {
                const float v = picture.destination[static_cast<std::size_t> (tile->destination())];
                reading = juce::String (tile->destination() == synth::ModDest::pan ? ui::panText (v) : ui::ampText (v));
            }
            tile->setReading (reading);
        }
        if (bandMeter != nullptr)
            bandMeter->setReduction (havePicture, ! havePicture || picture.multibandOn, picture.multibandReductionDb);
        if (peakMeter != nullptr)
            peakMeter->setPeak (havePicture, picture.outputPeakDb);
        if (routeList != nullptr)
            routeList->setActivity (voice ? &picture.route : nullptr);

        SourceBars next;
        next.on = voice;
        for (int n = 0; n < synth::numShownSources; ++n)
            next.value[static_cast<std::size_t> (n)] = voice ? std::round (picture.source[static_cast<std::size_t> (n)] * 60.0f) / 60.0f : 0.0f;
        for (int l = 0; l < synth::numLfos; ++l)
            if (voice && synced (l))
                next.hz[static_cast<std::size_t> (l)] = std::round (picture.lfoHz[static_cast<std::size_t> (l)] * 100.0f) / 100.0f;
        if (! (next == shownSources))
        {
            shownSources = next;
            if (page == ui::Page::sound)
                for (int n = 0; n < synth::numShownSources; ++n)
                    repaint (sourceTitle (n));
        }

        // The arpeggiator and sequencer steps now playing.
        const int arpStep = havePicture ? picture.arpStep[static_cast<std::size_t> (layer)] : -1;
        for (auto* box : choices)
            if (box->parameter->details().field == synth::params::Field::arpStep)
                box->setLit (box->parameter->details().index == arpStep);
        const int sequencerStep = havePicture ? picture.sequencerStep : -1;
        for (auto* number : numbers)
            if (number->parameter->details().field == synth::params::Field::stepTranspose)
                number->setLit (number->parameter->details().index == sequencerStep);
        refreshReadouts();
    }

    void refreshReadouts()
    {
        juce::StringArray next;
        for (const auto& item : ui::screen().items)
            if (item.widget == ui::Widget::readout)
                next.add (readout (item));
        if (next != readouts)
        {
            int n = 0;
            for (const auto& item : ui::screen().items)
                if (item.widget == ui::Widget::readout)
                {
                    if (n >= readouts.size() || readouts[n] != next[n])
                        repaint (toJuce (item.rect));
                    ++n;
                }
            readouts = next;
        }
    }

    void showHelp (juce::Component* c)
    {
        hovered = c == this ? nullptr : c;
        refresh();
    }

    juce::String readout (const ui::Item& item) const
    {
        if (item.key == "tube.description")
        {
            const int type = juce::roundToInt (synth.parameter (layerParameter (layer, "tube_type")).plainValue());
            return type < 1 || type > synth::numTubeVoicings
                       ? juce::String ("Off: the layer is not changed.")
                       : juce::String (synth::tubeVoicings[static_cast<std::size_t> (type - 1)].description);
        }
        if (item.key == "tempo")
            return juce::String (synth.tempoShown(), 1) + " BPM\n" + clockText();
        if (item.key == "voices")
            return juce::String (synth.voicesPlaying()) + " / " + juce::String (synth.voicePool());
        if (item.key == "engine")
            return juce::String (synth.oversamplingInUse()) + "x, "
                   + juce::String (synth.getLatencySamples()) + " samples\n(5 ms lookahead)";
        if (item.key == "routes")
            return "Routes: " + juce::String (routesOnLayer (layer));
        if (item.key == "clock.status")
        {
            juce::String text = juce::String (synth.tempoShown(), 1) + " BPM, " + clockText() + "\nTransport: "
                                + (! havePicture ? "-" : (picture.transportRunning ? "running" : "stopped"));
            text << "\nMIDI clock: " << (synth.midiClockPresent() ? "arriving" : "none arriving");
            return text;
        }
        if (item.key == "seq.status")
        {
            if (! isOn (synth::params::indexOf ("global_seq_on")))
                return "Off";
            return havePicture && picture.sequencerStep >= 0
                       ? "Playing step " + juce::String (picture.sequencerStep + 1)
                       : juce::String ("On: runs while a key is held");
        }
        if (item.key == "delay.time")
        {
            const auto value = [this] (const char* name)
            {
                return synth.parameter (layerParameter (layer, name)).plainValue();
            };
            int halvings = 0;
            const double seconds = synth::delaySecondsFor (value ("delay_sync") >= 0.5f, value ("delay_time"),
                                                           juce::roundToInt (value ("delay_division")),
                                                           synth.tempoShown(), halvings);
            return juce::String (seconds * 1000.0, 0) + " ms" + (halvings > 0 ? " (halved to fit)" : "");
        }
        if (item.key == "delay2.time")
        {
            const auto value = [this] (const char* name)
            {
                return synth.parameter (layerParameter (layer, name)).plainValue();
            };
            int halvings = 0;
            const double seconds = synth::delay2SecondsFor (value ("delay2_sync") >= 0.5f, value ("delay2_time"),
                                                            juce::roundToInt (value ("delay2_division")),
                                                            synth.tempoShown(), halvings);
            return juce::String (seconds * 1000.0, 0) + " ms" + (halvings > 0 ? " (halved to fit)" : "");
        }
        if (item.key == "reverb.ir.name")
        {
            auto& loader = synth.impulses();
            const int index = juce::roundToInt (synth.parameter (synth::params::indexOf ("global_reverb_ir")).plainValue()) - 1;
            const auto name = loader.nameAt (index);
            if (synth.parameter (synth::params::indexOf ("global_reverb_engine")).plainValue() < 0.5f)
                return name.isNotEmpty() ? name + " (IR engine off)" : juce::String ("IR engine off");
            return loader.status();
        }
        if (item.key == "reverb.ir.folderpath")
            return synth.impulses().folder().getFullPathName();
        if (juce::String (item.key).startsWith ("wave.info"))
        {
            const int o = juce::String (item.key).getTrailingIntValue() - 1;
            const auto wave = synth.wave (layer, o);
            if (wave == nullptr)
                return "Sine: nothing drawn or imported";
            if (wave->frames() == 1)
                return "1 frame";
            const int shown = o < static_cast<int> (waveEditors.size())
                                  ? waveEditors[static_cast<std::size_t> (o)]->shownFrame() : 0;
            return juce::String (wave->frames()) + " frames, showing " + juce::String (shown + 1);
        }
        if (juce::String (item.key).startsWith ("snapshot.state"))
            return synth.snapshotCaptured (juce::String (item.key).getTrailingIntValue() - 1) ? "Captured" : "Empty";
        if (juce::String (item.key).startsWith ("layer.info"))
            return layerText (juce::String (item.key).getTrailingIntValue() - 1);
        if (item.key == "route.count")
            return routeList != nullptr ? routeList->countText() : juce::String();
        if (item.key == "library.path")
            return "Preset folder: " + synth.presetFolder().getFullPathName();
        if (item.key == "library.count")
            return countOfPresets;
        if (item.key == "library.selected")
            return loadedText;
        if (item.key == "xy.routes")
            return padRoutesText();
        if (item.key == "midi.status")
            return learnText();
        if (item.key == "midi.count")
            return juce::String (synth.controllerMappings().count) + " of "
                   + juce::String (synth::controllers::maximumMappings) + " mappings. Presets do not change them.";
        if (item.key == "wheel.values")
            return havePicture ? "Pitch " + juce::String (juce::roundToInt (picture.pitchBend * 100.0f)) + "%\nMod "
                                     + juce::String (juce::roundToInt (picture.modWheel * 100.0f)) + "%"
                               : juce::String ("No audio running");
        // On the status line, CC learn speaks first.
        if (learning)
            return learnText();
        if (juce::Time::getMillisecondCounterHiRes() < noticeUntil)
            return learnNotice;
        if (auto* control = dynamic_cast<ParameterControl*> (hovered.getComponent()))
            return control->helpText();
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*> (hovered.getComponent()))
            return client->getTooltip();
        return "Drag a knob up or down (Shift: fine). Double-click a knob: default. Click its value to type.";
    }

    void openTyping (ParameterControl& control)
    {
        typingFor = &control;
        valueWhenOpened = control.parameter->plainValue();
        const auto area = getLocalArea (&control, control.valueArea());
        typing.setBounds (area.expanded (8, 3));
        typing.setText (control.valueText(), false);
        typing.setVisible (true);
        typing.toFront (false);
        typing.grabKeyboardFocus();
        typing.selectAll();
    }

    void finishTyping (bool apply)
    {
        auto* control = dynamic_cast<ParameterControl*> (typingFor.getComponent());
        typingFor = nullptr;
        if (! typing.isVisible())
            return;
        if (control != nullptr && apply)
        {
            float value = 0.0f;
            // A bare number uses the unit that was on display when typing began.
            if (ui::parseValue (control->parameter->details(), typing.getText().toStdString(), valueWhenOpened, value))
                control->setValueAsGesture (value);
        }
        typing.setVisible (false);
        refresh();
    }

    void connect (PlainButton& button)
    {
        const std::string key = button.item.key;
        const auto does = [&button] (std::function<void()> action) { button.onClick = std::move (action); };
        if (key == "settings")             does ([this, b = &button] { openSettings (*b); });
        else if (key == "page.sound")      does ([this] { showPage (ui::Page::sound); });
        else if (key == "page.filters")    does ([this] { showPage (ui::Page::filters); });
        else if (key == "page.wave")       does ([this] { showPage (ui::Page::wave); });
        else if (key == "page.modulation") does ([this] { showPage (ui::Page::modulation); });
        else if (key == "page.motion")     does ([this] { showPage (ui::Page::motion); });
        else if (key == "page.effects")    does ([this] { showPage (ui::Page::effects); });
        else if (key == "page.layers")     does ([this] { showPage (ui::Page::layers); });
        else if (key == "page.play")       does ([this] { showPage (ui::Page::play); });
        else if (key == "midi.learn")      does ([this] { setLearning (! learning); });
        else if (key == "midi.clear")      does ([this] { synth.clearMappings(); refresh(); });
        else if (key == "layer1")          does ([this] { showLayer (0); });
        else if (key == "layer2")          does ([this] { showLayer (1); });
        else if (key == "layer3")          does ([this] { showLayer (2); });
        else if (key == "cables")
            does ([this] { cablesShown = ! cablesShown; markCurrentButtons(); refresh(); });
        else if (juce::String (key).startsWith ("wave.import"))
        {
            const int o = juce::String (key).getTrailingIntValue() - 1;
            does ([this, o] { chooseFile ("Import a wave from a .wav file", "*.wav",
                                          [this, o] (const juce::File& file) { waveFileChosen (o, file); }); });
        }
        else if (juce::String (key).startsWith ("wave.reset"))
        {
            const int o = juce::String (key).getTrailingIntValue() - 1;
            does ([this, o] { finishTyping (false); synth.setWave (layer, o, nullptr, -1, "Reset wave"); refresh(); });
        }
        else if (key == "reverb.ir.pick")   does ([this, b = &button] { pickImpulse (*b); });
        else if (key == "reverb.ir.folder") does ([this] { chooseImpulseFolder(); });
        else if (juce::String (key).startsWith ("snapshot.capture"))
        {
            const int n = juce::String (key).getTrailingIntValue() - 1;
            does ([this, n] { synth.captureSnapshot (n); refresh(); });
        }
        else if (juce::String (key).startsWith ("snapshot.clear"))
        {
            const int n = juce::String (key).getTrailingIntValue() - 1;
            does ([this, n] { synth.clearSnapshot (n); refresh(); });
        }
        else if (key == "page.library")    does ([this] { showPage (ui::Page::library); });
        else if (key == "page.output")     does ([this] { showPage (ui::Page::output); });
        else if (key == "preset.name")     does ([this] { showPage (ui::Page::library); });
        else if (key == "preset.prev")     does ([this] { stepPreset (-1); });
        else if (key == "preset.next")     does ([this] { stepPreset (1); });
        else if (key == "preset.save" || key == "library.save") does ([this] { saveCurrent(); });
        else if (key == "library.saveas")  does ([this] { saveAs(); });
        else if (key == "undo")            does ([this] { finishTyping (false); synth.undo(); refresh(); });
        else if (key == "redo")            does ([this] { finishTyping (false); synth.redo(); refresh(); });
        else if (key == "init")            does ([this] { finishTyping (false); synth.initPatch(); refresh(); });
        else if (key == "random.go")       does ([this] { finishTyping (false); synth.randomizeSound(); refresh(); });
        else if (key == "route.add")       does ([this] { if (routeList != nullptr) routeList->startDraft(); });
        else if (key == "library.refresh") does ([this] { rescan(); refresh(); });
        else if (juce::String (key).startsWith ("library.source."))
        {
            const auto source = key == "library.source.factory"   ? library::Source::factory
                                : key == "library.source.mine"    ? library::Source::mine
                                : key == "library.source.favorites" ? library::Source::favorites
                                                                  : library::Source::all;
            does ([this, source] { filter.source = source; applyFilters(); });
        }
        else if (key == "library.clear")    does ([this] { clearFilters(); });
        else if (juce::String (key).startsWith ("starter."))
        {
            for (int k = 0; k < synth::factory::numKinds; ++k)
                if (juce::String (key) == juce::String ("starter.") + synth::factory::kindNames[k])
                    does ([this, k]
                    {
                        finishTyping (false);
                        synth.loadStarter (static_cast<synth::factory::Kind> (k));
                        refresh();
                    });
        }
        else if (key == "library.favorite") does ([this] { toggleFavorite(); });
        else if (key == "library.settags")  does ([this] { setTags(); });
        else if (key == "library.report")  does ([this] { showImportReport(); });
        else if (key == "library.folder")  does ([this] { showFolder(); });
        else if (key == "library.export")  does ([this] { exportFavorites(); });
        else if (key == "library.loadfile")
            does ([this] { chooseFile ("Load a preset", "*.polypreset;*.xml;*.m1p",
                                       [this] (const juce::File& file) { loadFileChosen (file); }); });
        else if (key == "library.import")
            does ([this] { chooseFile ("Choose a .m1p file", "*.m1p",
                                       [this] (const juce::File& file) { importFileChosen (file); }); });
    }

    void refreshButtons()
    {
        const auto name = synth.presetName();
        const bool changed = synth.presetModified();
        const bool undoable = synth.canUndo(), redoable = synth.canRedo();
        const bool imported = synth.importSummary().isNotEmpty();
        const auto addProblem = routeList != nullptr ? routeList->addProblem() : juce::String();
        for (auto* b : buttons)
        {
            const auto& key = b->item.key;
            // Enables a button, or disables it and says why.
            const auto allow = [b] (bool yes, const juce::String& tip)
            {
                b->setEnabled (yes);
                b->setTooltip (tip);
                b->setDescription (yes ? juce::String() : "Unavailable: " + tip);
            };
            if (juce::String (key).startsWith ("library.source."))
            {
                const auto source = key == "library.source.factory"   ? library::Source::factory
                                    : key == "library.source.mine"    ? library::Source::mine
                                    : key == "library.source.favorites" ? library::Source::favorites
                                                                      : library::Source::all;
                const bool chosen = filter.source == source;
                if (chosen != b->current)
                {
                    b->current = chosen;
                    b->setDescription (chosen ? "Chosen" : "");
                    b->repaint();
                }
                continue;
            }
            if (key == "library.favorite")
            {
                const int at = loadedEntry();
                const bool starred = at >= 0 && contents.entries[static_cast<std::size_t> (at)].favorite;
                const juce::String label (starred ? "Remove favorite" : "Add to favorites");
                if (b->getButtonText() != label)
                    b->setButtonText (label);
                const auto why = markProblem (false);
                allow (why.isEmpty(), why.isEmpty() ? juce::String (b->item.note) : why);
            }
            else if (key == "library.settags")
            {
                const auto why = markProblem (true);
                allow (why.isEmpty(), why.isEmpty() ? juce::String (b->item.note) : why);
            }
            else if (key == "library.clear")
            {
                const bool any = filter.search.isNotEmpty() || filter.tag.isNotEmpty() || filter.source != library::Source::all;
                allow (any, any ? juce::String (b->item.note) : juce::String ("No filter is set"));
            }
            else if (key == "preset.name")
            {
                const auto shown = (name.isEmpty() ? juce::String ("Init") : name) + (changed ? " *" : "");
                if (b->getButtonText() != shown)
                    b->setButtonText (shown);
                b->setTooltip ("Current preset: " + shown + (changed ? " (changed since it was loaded or saved)" : "")
                               + ". Opens the Library page");
            }
            else if (key == "undo")
                allow (undoable, undoable ? "Undo: " + synth.undoName() : juce::String ("Nothing to undo"));
            else if (key == "redo")
                allow (redoable, redoable ? "Redo: " + synth.redoName() : juce::String ("Nothing to redo"));
            else if (juce::String (key).startsWith ("snapshot.clear"))
            {
                const bool captured = synth.snapshotCaptured (juce::String (key).getTrailingIntValue() - 1);
                allow (captured, captured ? juce::String (b->item.note) : juce::String ("This snapshot is empty"));
            }
            else if (juce::String (key).startsWith ("wave.reset"))
            {
                const bool drawn = synth.wave (layer, juce::String (key).getTrailingIntValue() - 1) != nullptr;
                allow (drawn, drawn ? juce::String (b->item.note) : juce::String ("This wave is already the plain sine"));
            }
            else if (key == "midi.clear")
            {
                const bool any = synth.controllerMappings().count > 0;
                allow (any, any ? juce::String (b->item.note) : juce::String ("There are no mappings"));
            }
            else if (key == "library.report")
                allow (imported, imported ? juce::String (b->item.note) : juce::String ("Nothing has been imported yet"));
            else if (key == "route.add" && page == ui::Page::modulation)
                allow (addProblem.isEmpty(), addProblem.isEmpty() ? juce::String (b->item.note) : addProblem);
        }
    }

    // ---------------- The preset browser (F20)

    // Reads the folder and the library file again.
    void rescan()
    {
        contents = library::load (synth.presetFolder());
        // The tag list holds the tags in use. A chosen tag that is gone is dropped.
        if (tagFilter != nullptr)
        {
            tagFilter->clear (juce::dontSendNotification);
            tagFilter->addItem ("Any tag", 1);
            int chosen = 1;
            for (int i = 0; i < contents.allTags.size(); ++i)
            {
                tagFilter->addItem (contents.allTags[i], i + 2);
                if (contents.allTags[i].equalsIgnoreCase (filter.tag))
                    chosen = i + 2;
            }
            if (chosen == 1)
                filter.tag.clear();
            tagFilter->setSelectedId (chosen, juce::dontSendNotification);
        }
        tagsShownFor = juce::String ("\n");                       // fill the tags box again
        showFiltered();
    }

    void showFiltered()
    {
        juce::StringArray names, notes;
        std::vector<int> marks;
        for (int i : library::filtered (contents, filter))
        {
            const auto& entry = contents.entries[static_cast<std::size_t> (i)];
            names.add (entry.name);
            notes.add (entry.isFactory() ? juce::String ("factory") : entry.tags.joinIntoString (", "));
            marks.push_back ((entry.favorite ? 1 : 0) | (entry.isFactory() ? 2 : 0));
        }
        const int shown = names.size();
        if (presetList != nullptr)
            presetList->setEntries (names, std::move (marks), notes);

        juce::String text;
        if (contents.folderProblem.isNotEmpty())
            text = contents.folderProblem;
        else if (contents.truncated)
            text = "More than 2,000 presets: showing the first 2,000 by name.";
        else if (contents.numFiles == 0)
            text = "No presets of your own yet. The first save makes the folder.";
        else
            text = juce::String (contents.numFiles) + (contents.numFiles == 1 ? " preset" : " presets")
                   + " of your own. Delete and rename files in the file manager.";
        text << "  Showing " << shown << " of " << static_cast<int> (contents.entries.size()) << " sounds, with "
             << contents.numFactory << " factory sounds.";
        if (contents.indexProblem.isNotEmpty())
            text = "Stars and tags are off: " + juce::String (library::indexName) + " cannot be used ("
                   + contents.indexProblem + "). The file is left as it is.  Showing " + juce::String (shown) + " sounds.";
        countOfPresets = text;
    }

    // Takes what is in the search box and shows the matching sounds. Reads no files.
    void applyFilters()
    {
        if (searchBox != nullptr)
            filter.search = searchBox->editor.getText();
        showFiltered();
        refresh();
    }

    void clearFilters()
    {
        filter = {};
        if (searchBox != nullptr)
            searchBox->editor.setText ({}, false);
        if (tagFilter != nullptr)
            tagFilter->setSelectedId (1, juce::dontSendNotification);
        applyFilters();
    }

    // The entry the sound came from: the factory sound, the very file, or else the same name.
    int loadedEntry() const
    {
        const auto factoryId = synth.presetFactoryId();
        if (factoryId.isNotEmpty())
            return contents.findFactory (factoryId);
        const int at = contents.findFile (synth.presetFile());
        if (at >= 0)
            return at;
        const auto name = synth.presetName();
        if (name.isNotEmpty())
        {
            const int found = presets::find (contents.files, name);
            if (found >= 0)
                return contents.findFile (contents.files.files[found]);
        }
        return -1;
    }

    // The library key of the very sound that is loaded, or empty. A name that only looks
    // alike does not count.
    juce::String markKey() const
    {
        const auto factoryId = synth.presetFactoryId();
        if (factoryId.isNotEmpty())
            return library::factoryKey (factoryId);
        const auto file = synth.presetFile();
        const int at = contents.findFile (file);
        return at >= 0 ? contents.entries[static_cast<std::size_t> (at)].key : juce::String();
    }

    juce::String markProblem (bool tags) const
    {
        if (contents.indexProblem.isNotEmpty())
            return "The library file cannot be used, so nothing can be changed";
        if (markKey().isEmpty())
            return "Load a factory sound or a preset from the folder first";
        if (tags && synth.presetFactoryId().isNotEmpty())
            return "Factory sounds have fixed tags";
        return {};
    }

    void refreshBrowser()
    {
        if (searchBox != nullptr && searchBox->editor.getText() != filter.search)
        {
            filter.search = searchBox->editor.getText();
            showFiltered();
        }
        const auto key = markKey();
        const int at = key.isEmpty() ? -1 : loadedEntry();
        const auto tags = at >= 0 ? contents.entries[static_cast<std::size_t> (at)].tags.joinIntoString (", ") : juce::String();
        if (tagsBox != nullptr)
        {
            if (key != tagsShownFor)                           // typing is not overwritten
            {
                tagsShownFor = key;
                tagsBox->editor.setText (tags, false);
            }
            const bool editable = markProblem (true).isEmpty();
            if (tagsBox->editor.isEnabled() != editable)
                tagsBox->editor.setEnabled (editable);
        }
        const auto name = synth.presetName();
        loadedText = "Loaded sound: " + (name.isEmpty() ? juce::String ("Init") : name);
        if (at >= 0)
            loadedText << (synth.presetFactoryId().isNotEmpty() ? " (factory). Tags: " : ". Tags: ")
                       << (tags.isEmpty() ? juce::String ("none") : tags);
        else
            loadedText << ". Only factory sounds and presets in the folder can be starred or tagged.";
    }

    void changeLoadedMark (const std::function<void (library::Mark&)>& change)
    {
        const auto key = markKey();
        if (key.isEmpty())
            return;
        const auto problem = library::changeMark (synth.presetFolder(), key, change);
        rescan();
        refresh();
        if (problem.isNotEmpty())
            overlay.show ("Not changed", "Nothing was changed: " + problem + ".", { { "overlay.close", "Close", nullptr } });
    }

    void toggleFavorite()
    {
        if (markProblem (false).isNotEmpty())
            return;
        const int at = loadedEntry();
        const bool starred = at >= 0 && contents.entries[static_cast<std::size_t> (at)].favorite;
        changeLoadedMark ([starred] (library::Mark& mark) { mark.favorite = ! starred; });
    }

    void setTags()
    {
        if (tagsBox == nullptr || markProblem (true).isNotEmpty())
            return;
        juce::StringArray tags;
        const auto problem = library::parseTags (tagsBox->editor.getText(), tags);
        if (problem.isNotEmpty())
        {
            overlay.show ("Not changed", "The tags were not changed: " + problem + ".",
                          { { "overlay.close", "Close", nullptr } });
            return;
        }
        changeLoadedMark ([tags] (library::Mark& mark) { mark.tags = tags; });
    }

    void loadFromList (const juce::String& name)
    {
        const int at = contents.findName (name);
        if (at >= 0 && contents.entries[static_cast<std::size_t> (at)].isFactory())
        {
            finishTyping (false);
            synth.loadFactory (contents.entries[static_cast<std::size_t> (at)].factoryId);
            refresh();
            return;
        }
        const auto file = at >= 0 ? contents.entries[static_cast<std::size_t> (at)].file : juce::File();
        if (at >= 0 && presets::kindOf (file) == presets::Kind::m1p && presets::isOrdinaryFile (file))
        {
            importFileChosen (file);                             // asks which synth first
            return;
        }
        if (! synth.loadPreset (name))
            rescan();                                            // the file may be gone
        refresh();
    }

    void stepPreset (int direction)
    {
        finishTyping (false);
        synth.stepPreset (direction);
        if (page == ui::Page::library)
            rescan();
        refresh();
    }

    void saveCurrent()
    {
        const auto name = synth.presetName();
        if (name.isNotEmpty())
        {
            save (name);
            return;
        }
        showPage (ui::Page::library);                            // no name yet: Save as
        if (nameBox != nullptr)
            nameBox->editor.grabKeyboardFocus();
    }

    void saveAs()
    {
        if (nameBox != nullptr)
            save (nameBox->editor.getText());
    }

    void save (const juce::String& name)
    {
        const auto done = [this] (SynthProcessor::SaveOutcome outcome)
        {
            if (outcome == SynthProcessor::SaveOutcome::saved)
            {
                if (nameBox != nullptr)
                    nameBox->editor.clear();
                rescan();
            }
            refresh();
        };
        const auto outcome = synth.savePreset (name, false);
        if (outcome != SynthProcessor::SaveOutcome::needsConfirmation)
        {
            done (outcome);
            return;
        }
        overlay.show ("Replace the preset?",
                      "A preset called \"" + name.trim() + "\" is already in the folder. A replaced file cannot be "
                      "brought back with Undo.",
                      { { "overlay.replace", "Replace", [this, name, done] { done (synth.savePreset (name, true)); } },
                        { "overlay.cancel", "Cancel", nullptr } });
    }

    void showFolder()
    {
        const auto folder = synth.presetFolder();
        if (folder.isDirectory())
            folder.revealToUser();
        else
            overlay.show ("No folder yet", "The preset folder does not exist yet. The first save makes it:\n"
                                               + folder.getFullPathName(),
                          { { "overlay.close", "Close", nullptr } });
    }

    void showImportReport()
    {
        const auto report = synth.importReport();
        if (report.empty())
            return;
        using synth::m1p::Note;
        const std::pair<Note, const char*> sections[] = {
            { Note::guessed, "GUESSED: check these by ear" }, { Note::limited, "LIMITED to this synth's range" },
            { Note::notImported, "NOT IMPORTED" }, { Note::imported, "FROM THE FORMAT REPORT" } };
        juce::String text;
        for (const auto& [note, title] : sections)
        {
            juce::String lines;
            for (const auto& entry : report)
                if (entry.note == note)
                    lines << "  " << juce::String::fromUTF8 (entry.text.c_str()) << "\n";
            if (lines.isNotEmpty())
                text << title << "\n" << lines << "\n";
        }
        overlay.show ("Import report", synth.importSummary(), { { "overlay.close", "Close", nullptr } }, text);
    }

    // A system file window that does not block the host.
    void chooseFile (const juce::String& title, const juce::String& pattern,
                     std::function<void (const juce::File&)> then)
    {
        auto start = synth.presetFolder();
        if (! start.isDirectory())
            start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        chooser = std::make_unique<juce::FileChooser> (title, start, pattern);
        juce::Component::SafePointer<ScreenView> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe, then] (const juce::FileChooser& window)
        {
            const auto file = window.getResult();
            if (safe != nullptr && file != juce::File())
                then (file);                                     // `then` points into the view
        });
    }

    // Export Favorites: says so when there is nothing to export, otherwise asks for a
    // folder. The window opens where the last export went.
    void exportFavorites()
    {
        finishTyping (false);
        rescan();
        refresh();
        if (contents.indexProblem.isNotEmpty())
        {
            overlay.show ("Nothing exported", "Stars are off: " + juce::String (library::indexName)
                                                  + " cannot be used (" + contents.indexProblem + ").",
                          { { "overlay.close", "Close", nullptr } });
            return;
        }
        const int n = library::numFavorites (contents);
        if (n == 0)
        {
            overlay.show ("No favorites", "There are no favorites to export yet. Load a sound and press "
                                          "Add to favorites to star it.",
                          { { "overlay.close", "Close", nullptr } });
            return;
        }
        auto start = library::rememberedExportFolder();
        if (! start.isDirectory())
            start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Choose a folder for the " + juce::String (n)
                                                           + (n == 1 ? " favorite" : " favorites"), start);
        juce::Component::SafePointer<ScreenView> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe] (const juce::FileChooser& window)
        {
            const auto folder = window.getResult();
            if (safe == nullptr || folder == juce::File())
                return;
            library::rememberExportFolder (folder);
            safe->exportFolderChosen (folder);
        });
    }

    // The IR reverb: one of the 120 impulses, by name. One undo step, one host gesture.
    void pickImpulse (juce::Component& button)
    {
        const auto names = synth.impulses().names();
        const int at = synth::params::indexOf ("global_reverb_ir");
        const int current = juce::roundToInt (synth.parameter (at).plainValue()) - 1;
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        if (names.isEmpty())
            menu.addItem (1000, "No impulses yet: choose the IR engine, or a folder with IR folder...", false);
        for (int i = 0; i < names.size(); ++i)
            menu.addItem (i + 1, juce::String (i + 1) + "  " + names[i], true, i == current);
        juce::Component::SafePointer<ScreenView> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withParentComponent (this)
                                .withMaximumNumColumns (4),
                            [safe, at] (int chosen)
        {
            if (safe == nullptr || chosen < 1 || chosen > synth::numImpulses)
                return;
            const auto& info = synth::params::table()[static_cast<std::size_t> (at)];
            safe->synth.editParameter (at, synth::params::toNormalised (info, static_cast<float> (chosen)), false,
                                       juce::Time::getMillisecondCounterHiRes() / 1000.0);
            safe->synth.impulses().wake();
            safe->refresh();
        });
    }

    void chooseImpulseFolder()
    {
        auto start = synth.impulses().folder();
        if (! start.isDirectory())
            start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        chooser = std::make_unique<juce::FileChooser> ("Choose the folder of impulses (.wav) for the IR reverb", start);
        juce::Component::SafePointer<ScreenView> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe] (const juce::FileChooser& window)
        {
            const auto folder = window.getResult();
            if (safe != nullptr && folder.isDirectory())
            {
                safe->synth.impulses().setFolder (folder);
                safe->refresh();
            }
        });
    }

    void openSettings (juce::Component& button)
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel (&getLookAndFeel());
        const bool four = synth.offlineFourTimes();
        menu.addSectionHeader ("Offline rendering quality");
        menu.addItem (1, "Same as live (2x)", true, ! four);
        menu.addItem (2, "4x oversampling", true, four);
        menu.addSectionHeader ("Screen size");
        const int percents[] = { 75, 100, 125, 150, 200 };
        for (int i = 0; i < 5; ++i)
            menu.addItem (10 + i, juce::String (percents[i]) + "%", true,
                          std::abs (synth.screenScale() * 100.0 - percents[i]) < 0.5);
        menu.addSeparator();
        menu.addItem (100, "In use now: " + juce::String (synth.oversamplingInUse()) + "x, latency "
                           + juce::String (synth.getLatencySamples()) + " samples (18 + the multiband's 5 ms lookahead)", false);
        menu.addItem (101, "Offline quality applies when the host next prepares for offline rendering", false);

        juce::Component::SafePointer<ScreenView> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (button).withParentComponent (this),
                            [safe] (int chosen)
        {
            if (safe == nullptr)
                return;
            if (chosen == 1 || chosen == 2)
                safe->synth.setOfflineFourTimes (chosen == 2);
            else if (chosen >= 10 && chosen < 15)
            {
                const double sizes[] = { 0.75, 1.0, 1.25, 1.5, 2.0 };
                safe->synth.setScreenScale (sizes[chosen - 10]);
            }
            safe->refresh();
        });
    }

    void showWarning()
    {
        // A box over the page hides the message until it is closed.
        warningClose.setVisible (warning.isNotEmpty() && warningKey != dismissed && ! overlay.isVisible());
        if (warningClose.isVisible())
            warningClose.toFront (false);
        repaint();
    }

    SynthProcessor& synth;
    std::vector<std::unique_ptr<juce::Component>> children;
    std::vector<ui::Page> childPages;                          // the page of each of `children`
    std::vector<PlainButton*> buttons;
    RouteList* routeList = nullptr;
    PresetList* presetList = nullptr;
    NameBox* nameBox = nullptr;
    NameBox* searchBox = nullptr;
    NameBox* tagsBox = nullptr;
    juce::ComboBox* tagFilter = nullptr;
    library::Contents contents;                                // as last read
    library::Filter filter;                                    // not saved with the project
    juce::String loadedText, tagsShownFor;
    ui::Page page = ui::Page::sound;
    juce::String countOfPresets, warningKey;
    Overlay overlay;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<ParameterControl*> parameterControls;
    std::vector<Preview*> previews;
    PoolSelector* poolSelector = nullptr;
    AmountSlider* amountSlider = nullptr;
    synth::ParameterValues lastValues {};
    bool drawnOnce = false;
    juce::StringArray readouts;
    juce::Component::SafePointer<juce::Component> hovered, typingFor;
    juce::TextEditor typing;
    float valueWhenOpened = 0.0f;
    juce::String warning, dismissed;
    juce::TextButton warningClose;

    // Layers, the new controls and the live picture.
    struct SourceBars
    {
        bool on = false;
        std::array<float, synth::numShownSources> value {};
        std::array<float, synth::numLfos> hz { { -1.0f, -1.0f, -1.0f, -1.0f } };   // below 0: not shown
        bool operator== (const SourceBars& o) const { return on == o.on && value == o.value && hz == o.hz; }
    };
    static constexpr double pictureLifeMs = 250.0;
    int layer = 0;
    bool cablesShown = true, layerShownOn = true, havePicture = false;
    double pictureAt = 0.0;
    synth::DisplaySnapshot picture {};
    SourceBars shownSources;
    std::vector<Choice*> choices;
    std::vector<Number*> numbers;
    std::vector<WaveEditor*> waveEditors;
    std::vector<Tile*> tiles;
    std::vector<SourceChip*> chips;
    BandMeter* bandMeter = nullptr;
    PeakMeter* peakMeter = nullptr;
    std::array<std::shared_ptr<const synth::WaveData>, synth::numOscillators> lastWaves {};
    CableLayer cables { synth };                               // after `synth`
    XYPad* xyPad = nullptr;
    Wheel* pitchWheel = nullptr;
    Wheel* modWheel = nullptr;
    MappingList* mappingList = nullptr;
    LearnLayer learnLayer;
    bool learning = false;
    int learnAsked = -1;                                       // the control clicked while learning
    static constexpr double noticeMs = 8000.0;
    juce::String learnNotice;
    double noticeUntil = 0.0;
};

// ---------------------------------------------------------------- The editor window

namespace
{
    // Menus of the drop-down lists open inside the plug-in window, so they scale with it.
    struct ScreenLook final : juce::LookAndFeel_V4
    {
        juce::Component::SafePointer<juce::Component> menuParent;
        juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox& box, juce::Label& label) override
        {
            return juce::LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label)
                .withParentComponent (menuParent.getComponent());
        }
    };
}

SynthEditor::SynthEditor (SynthProcessor& p) : juce::AudioProcessorEditor (p), synth (p)
{
    auto screenLook = std::make_unique<ScreenLook>();
    auto* menus = screenLook.get();
    look = std::move (screenLook);
    look->setColour (juce::ComboBox::backgroundColourId, palette::well);
    look->setColour (juce::ComboBox::textColourId, palette::text);
    look->setColour (juce::ComboBox::outlineColourId, palette::panelEdge);
    look->setColour (juce::ComboBox::arrowColourId, palette::quiet);
    look->setColour (juce::ComboBox::focusedOutlineColourId, palette::accent);
    look->setColour (juce::ScrollBar::thumbColourId, palette::faint);
    look->setColour (juce::PopupMenu::backgroundColourId, palette::panel);
    look->setColour (juce::PopupMenu::textColourId, palette::text);
    look->setColour (juce::PopupMenu::headerTextColourId, palette::accent);
    look->setColour (juce::PopupMenu::highlightedBackgroundColourId, palette::accentDim);
    look->setColour (juce::PopupMenu::highlightedTextColourId, palette::text);
    look->setColour (juce::TooltipWindow::backgroundColourId, palette::well);
    look->setColour (juce::TooltipWindow::textColourId, palette::text);
    look->setColour (juce::TooltipWindow::outlineColourId, palette::panelEdge);
    look->setColour (juce::TextEditor::backgroundColourId, palette::well);
    look->setColour (juce::TextEditor::textColourId, palette::text);
    look->setColour (juce::TextEditor::highlightColourId, palette::accentDim);
    look->setColour (juce::TextEditor::focusedOutlineColourId, palette::accent);
    look->setColour (juce::TextButton::buttonColourId, palette::control);
    look->setColour (juce::TextButton::textColourOffId, palette::text);
    setLookAndFeel (look.get());

    view = std::make_unique<ScreenView> (synth);
    menus->menuParent = view.get();
    addAndMakeVisible (*view);
    tooltips = std::make_unique<juce::TooltipWindow> (this, 600);

    setResizable (true, true);
    limits.setFixedAspectRatio (static_cast<double> (ui::designWidth) / ui::designHeight);
    limits.setSizeLimits (juce::roundToInt (ui::designWidth * ui::minScale), juce::roundToInt (ui::designHeight * ui::minScale),
                          juce::roundToInt (ui::designWidth * ui::maxScale), juce::roundToInt (ui::designHeight * ui::maxScale));
    setConstrainer (&limits);

    scaleFromSession = synth.screenScale();
    applyScale (scaleFromSession);
    view->refresh();
    startTimerHz (30);
}

SynthEditor::~SynthEditor()
{
    stopTimer();
    synth.setDisplayState (false, 0);
    tooltips = nullptr;
    view = nullptr;
    setLookAndFeel (nullptr);
}

// Shows a size the session or the menu asked for, kept inside the display. The saved
// value is left alone, so a small display does not overwrite a larger saved size.
void SynthEditor::applyScale (double requested)
{
    int width = 0, height = 0;
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        width = juce::roundToInt (display->userBounds.getWidth());
        height = juce::roundToInt (display->userBounds.getHeight());
    }
    const double shown = ui::limitScale (requested, width, height);
    const juce::ScopedValueSetter<bool> guard (settingSize, true);
    setSize (juce::roundToInt (ui::designWidth * shown), juce::roundToInt (ui::designHeight * shown));
}

void SynthEditor::refreshNow()
{
    const double wanted = synth.screenScale();
    if (std::abs (wanted - scaleFromSession) > 1.0e-6)
    {
        scaleFromSession = wanted;
        applyScale (wanted);
    }
    view->refresh();
    view->live (isShowing() || showingForTests);
    synth.releaseRetiredWaves();
}

juce::Component& SynthEditor::viewForTests() noexcept   { return *view; }
juce::String SynthEditor::readoutForTests (const std::string& key) const { return view->readoutText (key); }
void SynthEditor::showPage (ui::Page page)              { view->showPage (page); }
ui::Page SynthEditor::currentPage() const noexcept      { return view->currentPage(); }
void SynthEditor::loadFileChosen (const juce::File& f)  { view->loadFileChosen (f); }
void SynthEditor::importFileChosen (const juce::File& f) { view->importFileChosen (f); }
void SynthEditor::exportFolderChosen (const juce::File& f) { view->exportFolderChosen (f); }
void SynthEditor::showLayer (int layer)                 { view->showLayer (layer); }
int SynthEditor::editedLayer() const noexcept           { return view->editedLayer(); }
void SynthEditor::waveFileChosen (int o, const juce::File& f) { view->waveFileChosen (o, f); }

void SynthEditor::paint (juce::Graphics& g)             { g.fillAll (palette::background); }

void SynthEditor::resized()
{
    if (view == nullptr)
        return;
    const double scale = juce::jmin (getWidth() / static_cast<double> (ui::designWidth),
                                     getHeight() / static_cast<double> (ui::designHeight));
    view->setTransform (juce::AffineTransform::scale (static_cast<float> (scale)));
    view->setBounds (0, 0, ui::designWidth, ui::designHeight);
    if (! settingSize)                                   // the user dragged the corner
    {
        synth.setScreenScale (scale);
        scaleFromSession = synth.screenScale();
    }
}
