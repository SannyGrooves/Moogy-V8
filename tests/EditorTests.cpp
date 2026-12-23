// Phase 2 screen: the JUCE editor, driven with made-up mouse and key events and drawn into
// an image. No window is opened and no host is involved, so this does NOT replace your
// screen check. The layout itself is tested without JUCE in UiLogicTests.cpp.
//
//   editor_tests [folder]     also saves pictures of the screen into `folder`
#include "Library.h"
#include "LibraryPage.h"
#include "LiveWidgets.h"
#include "ModulationPage.h"
#include "PlayPage.h"
#include "PluginEditor.h"
#include "PluginRig.h"
#include "TestHarness.h"
#include "ui/Layout.h"
#include "ui/Randomizer.h"
#include "ui/RouteText.h"

#include <chrono>
#include <cstdio>
#include <set>
#include <string>
#include <thread>

using namespace testutil;
using namespace synth;

namespace
{
    std::string pictureFolder;

    struct Counter final : juce::AudioProcessorParameter::Listener
    {
        int begins = 0, ends = 0, values = 0;
        void parameterValueChanged (int, float) override        { ++values; }
        void parameterGestureChanged (int, bool starting) override { starting ? ++begins : ++ends; }
    };

    struct Open
    {
        std::unique_ptr<SynthProcessor> plugin = std::make_unique<SynthProcessor>();
        std::unique_ptr<juce::AudioProcessorEditor> editor;
        Open()
        {
            plugin->prepareToPlay (48000.0, 512);
            editor.reset (plugin->createEditorAndMakeActive());
        }
        void close()                                     // in the order a host wrapper uses
        {
            if (editor != nullptr)
                plugin->editorBeingDeleted (editor.get());
            editor.reset();
        }
        ~Open()                                          { close(); }
        SynthEditor& synthEditor()                       { return *static_cast<SynthEditor*> (editor.get()); }
        juce::Component& view()                          { return synthEditor().viewForTests(); }
        juce::Component* find (const std::string& key)   { return view().findChildWithID (juce::String (key)); }
        SynthParameter& param (const std::string& id)    { return plugin->parameter (indexOf (id)); }
        float value (const std::string& id)              { return param (id).plainValue(); }
        void set (const std::string& id, float v)
        {
            param (id).setValueNotifyingHost (params::toNormalised (param (id).details(), v));
            synthEditor().refreshNow();
        }
    };

    juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> downAt,
                            int mods = juce::ModifierKeys::leftButtonModifier, int clicks = 1, bool dragged = false)
    {
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (mods),
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                 juce::MouseInputSource::defaultTiltY, &c, &c, juce::Time::getCurrentTime(), downAt,
                 juce::Time::getCurrentTime(), clicks, dragged };
    }

    // `up` is in the knob's own units, so at 200% it is twice as many screen pixels.
    void drag (juce::Component& c, float up, int steps = 10, bool shift = false)
    {
        const juce::Point<float> start (c.getWidth() * 0.5f, c.getHeight() * 0.5f);
        const int mods = juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0);
        c.mouseDown (mouse (c, start, start, mods));
        for (int i = 1; i <= steps; ++i)
            c.mouseDrag (mouse (c, start.translated (0.0f, -up * static_cast<float> (i) / static_cast<float> (steps)),
                                start, mods, 1, true));
        c.mouseUp (mouse (c, start.translated (0.0f, -up), start, mods, 1, true));
    }

    void click (juce::Component& c, juce::Point<float> at)
    {
        c.mouseDown (mouse (c, at, at));
        c.mouseUp (mouse (c, at, at));
    }

    juce::TextEditor* typingBox (juce::Component& view)
    {
        for (auto* child : view.getChildren())
            if (auto* t = dynamic_cast<juce::TextEditor*> (child))
                return t;
        return nullptr;
    }

    bool dismissButtonShown (juce::Component& view)
    {
        for (auto* child : view.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (child))
                return b->isVisible();
        return false;
    }

    void picture (Open& o, const std::string& name)
    {
        if (pictureFolder.empty())
            return;
        const auto image = o.editor->createComponentSnapshot (o.editor->getLocalBounds());
        const juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String (pictureFolder))
                                   .getChildFile (juce::String (name) + ".png"));
        file.deleteFile();
        juce::FileOutputStream out (file);
        CHECK (out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out));
        std::printf ("  saved %s (%d x %d)\n", file.getFileName().toRawUTF8(), image.getWidth(), image.getHeight());
    }
}

TEST_CASE (every_layout_item_with_a_control_is_on_the_screen_where_the_layout_says)
{
    Open o;
    CHECK (o.editor->getWidth() == 1400);
    CHECK (o.editor->getHeight() == 800);
    CHECK (o.synthEditor().currentPage() == ui::Page::sound);
    std::set<std::string> controlsSeen;
    int wrong = 0;
    for (const auto page : ui::allPages)
    {
        o.synthEditor().showPage (page);
        for (const auto& item : ui::screen().items)
        {
            if (item.widget == ui::Widget::heading || item.widget == ui::Widget::readout)
                continue;
            auto* c = o.find (item.key);
            if (c == nullptr || c->getBounds() != juce::Rectangle<int> (item.rect.x, item.rect.y, item.rect.w, item.rect.h)
                || c->isVisible() != ui::isShownOn (item.page, page))
            {
                ++wrong;
                std::printf ("  page %d, missing, misplaced or wrongly shown: %s\n", static_cast<int> (page), item.key.c_str());
                continue;
            }
            if (item.parameter >= 0)
            {
                controlsSeen.insert (item.key);
                CHECK (c->getTitle() == juce::String (params::table()[static_cast<std::size_t> (item.parameter)].name));
                CHECK (c->getWantsKeyboardFocus());
            }
            if (! item.available)
            {
                CHECK (! c->isEnabled());
                CHECK (c->getTitle().contains ("unavailable"));
            }
        }
    }
    std::printf ("  %zu parameter controls; %d items missing or misplaced\n", controlsSeen.size(), wrong);
    std::size_t inLayout = 0;
    for (const auto& item : ui::screen().items)
        inLayout += item.parameter >= 0 ? 1 : 0;
    // 45: the Filters page's copies, + 2 for the delays' on switches there (crashreport F2).
    // 4: the tube controls, which are only on that page. 26: the output multiband, on the Output page.
    CHECK (controlsSeen.size() == inLayout && inLayout == 577 - 2 * 163 + 45 + 2 + 4 + 26 - 2);   // - the limiter's two knobs (1.3)
    CHECK (wrong == 0);
}

TEST_CASE (screen_size_follows_the_session_and_the_corner_drag)
{
    Open o;
    for (double scale : { 0.75, 2.0, 1.25, 1.0 })
    {
        o.plugin->setScreenScale (scale);
        o.synthEditor().refreshNow();
        CHECK (o.editor->getWidth() == juce::roundToInt (1400 * scale));
        CHECK (o.editor->getHeight() == juce::roundToInt (800 * scale));
        CHECK (std::abs (o.view().getTransform().mat00 - scale) < 1.0e-5);
        CHECK (o.plugin->screenScale() == scale);
    }
    o.editor->setSize (2100, 1200);                      // as if the corner had been dragged
    CHECK (std::abs (o.plugin->screenScale() - 1.5) < 1.0e-9);

    auto saved = o.plugin->currentSession();
    saved.screenScale = 0.8;
    load (*o.plugin, saved);
    o.synthEditor().refreshNow();
    CHECK (o.editor->getWidth() == 1120);

    // A closed and reopened screen comes back at the saved size.
    o.close();
    o.editor.reset (o.plugin->createEditorAndMakeActive());
    CHECK (o.editor != nullptr);
    CHECK (o.editor->getWidth() == 1120);
}

TEST_CASE (one_drag_is_one_host_gesture_and_200_screen_pixels_cover_the_range)
{
    Open o;
    for (double scale : { 1.0, 2.0, 0.75 })
    {
        o.plugin->setScreenScale (scale);
        o.synthEditor().refreshNow();
        auto* knob = o.find ("l1_svf_res");
        auto& p = o.param ("l1_svf_res");
        o.set ("l1_svf_res", 0.0f);
        Counter counter;
        p.addListener (&counter);
        drag (*knob, static_cast<float> (100.0 / scale));          // 100 screen pixels
        CHECK (std::abs (p.getValue() - 0.5f) < 0.01f);
        CHECK (counter.begins == 1 && counter.ends == 1);
        o.set ("l1_svf_res", 50.0f);
        drag (*knob, static_cast<float> (100.0 / scale), 10, true);  // Shift: 10 times finer
        CHECK (std::abs (p.getValue() - 0.55f) < 0.005f);
        o.set ("l1_svf_res", 0.0f);
        drag (*knob, static_cast<float> (240.0 / scale));
        CHECK (p.getValue() == 1.0f);
        drag (*knob, static_cast<float> (-400.0 / scale));
        CHECK (p.getValue() == 0.0f);
        counter = {};
        click (*knob, { knob->getWidth() * 0.5f, 30.0f });          // a click is not a gesture
        CHECK (counter.begins == 0 && counter.ends == 0 && counter.values == 0);
        p.removeListener (&counter);
    }
}

TEST_CASE (wheel_keys_and_double_click)
{
    Open o;
    auto* knob = o.find ("l1_osc1_level");
    auto& p = o.param ("l1_osc1_level");
    Counter counter;
    p.addListener (&counter);
    const juce::Point<float> middle (30.0f, 35.0f);
    juce::MouseWheelDetails notch { 0.0f, 0.4f, false, false, false };
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), notch);
    CHECK (std::abs (o.value ("l1_osc1_level") - 71.0f) < 0.01f);
    knob->mouseWheelMove (mouse (*knob, middle, middle, juce::ModifierKeys::shiftModifier), notch);
    CHECK (std::abs (o.value ("l1_osc1_level") - 71.1f) < 0.01f);
    CHECK (counter.begins == 2 && counter.ends == 2);

    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (std::abs (o.value ("l1_osc1_level") - 70.1f) < 0.01f);
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (std::abs (o.value ("l1_osc1_level") - 70.0f) < 0.001f);
    CHECK (! knob->keyPressed (juce::KeyPress (juce::KeyPress::tabKey)));       // Tab moves focus

    o.set ("l1_osc1_level", 12.0f);
    knob->mouseDoubleClick (mouse (*knob, middle, middle, juce::ModifierKeys::leftButtonModifier, 2));
    CHECK (std::abs (o.value ("l1_osc1_level") - 70.0f) < 0.001f);

    o.set ("global_output_level", -20.0f);
    CHECK (o.find ("global_output_level")->keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (o.value ("global_output_level") == 0.0f);                           // exactly 0 dB
    p.removeListener (&counter);

    auto* wave = o.find ("l1_osc1_wave");
    o.set ("l1_osc1_wave", 0.0f);
    wave->mouseWheelMove (mouse (*wave, middle, middle, 0), notch);
    CHECK (o.value ("l1_osc1_wave") == 1.0f);
    CHECK (wave->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
    CHECK (o.value ("l1_osc1_wave") == 2.0f);
    CHECK (wave->keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (o.value ("l1_osc1_wave") == 1.0f);
}

TEST_CASE (buttons_and_switches_set_their_value)
{
    Open o;
    auto* octave = o.find ("l1_osc2_octave");
    Counter counter;
    o.param ("l1_osc2_octave").addListener (&counter);
    for (int i : { 4, 0, 3 })
    {
        click (*octave, { (static_cast<float> (i) + 0.5f) * static_cast<float> (octave->getWidth()) / 5.0f, 10.0f });
        CHECK (o.value ("l1_osc2_octave") == static_cast<float> (i));
    }
    CHECK (counter.begins == 3 && counter.ends == 3);
    click (*octave, { 3.5f * static_cast<float> (octave->getWidth()) / 5.0f, 10.0f });   // already chosen
    CHECK (counter.begins == 3);
    o.param ("l1_osc2_octave").removeListener (&counter);

    auto* toggle = o.find ("l1_ladder_on");
    click (*toggle, { 20.0f, 10.0f });
    CHECK (o.value ("l1_ladder_on") == 0.0f);
    CHECK (toggle->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (o.value ("l1_ladder_on") == 1.0f);

    auto* pool = o.find ("pool");
    click (*pool, { pool->getWidth() * 0.85f, 10.0f });
    CHECK (o.plugin->voicePool() == 32);
    CHECK (pool->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (o.plugin->voicePool() == 16);
}

TEST_CASE (typing_a_value)
{
    Open o;
    auto* knob = o.find ("l1_svf_cutoff");
    const juce::Point<float> onValue (knob->getWidth() * 0.5f, static_cast<float> (knob->getHeight()) - 6.0f);
    auto* box = typingBox (o.view());
    CHECK (box != nullptr);
    CHECK (! box->isVisible());
    const auto type = [&] (const char* text, bool enter)
    {
        click (*knob, onValue);
        CHECK (box->isVisible());
        box->setText (text, false);
        auto action = enter ? box->onReturnKey : box->onEscapeKey;
        action();
        CHECK (! box->isVisible());
    };
    Counter counter;
    o.param ("l1_svf_cutoff").addListener (&counter);
    type ("2.5 kHz", true);
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 2500.0f) < 0.5f);
    CHECK (counter.begins == 1 && counter.ends == 1);
    type ("3", true);                                          // bare: the unit shown, kHz
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 3000.0f) < 0.5f);
    type ("440", false);                                       // Escape cancels
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 3000.0f) < 0.5f);
    type ("blue", true);
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 3000.0f) < 0.5f);
    type ("999999", true);
    CHECK (o.value ("l1_svf_cutoff") == 20000.0f);
    o.param ("l1_svf_cutoff").removeListener (&counter);
}

TEST_CASE (dimmed_controls_say_why_and_warnings_appear)
{
    Open o;
    auto* shape = dynamic_cast<juce::SettableTooltipClient*> (o.find ("l1_osc1_shape"));
    CHECK (shape->getTooltip().contains ("triangle"));
    o.set ("l1_osc1_wave", 0.0f);
    CHECK (shape->getTooltip().isEmpty());

    CHECK (! dismissButtonShown (o.view()));
    o.plugin->setStateInformation ("junk", 4);
    o.synthEditor().refreshNow();
    CHECK (dismissButtonShown (o.view()));
    picture (o, "screen_100_warning");
    load (*o.plugin, session::Data());
    o.synthEditor().refreshNow();
    CHECK (! dismissButtonShown (o.view()));

    o.plugin->prepareToPlay (22050.0, 512);
    o.synthEditor().refreshNow();
    CHECK (dismissButtonShown (o.view()));
}

TEST_CASE (the_screen_draws_at_75_100_and_200_percent)
{
    Open o;
    // A patch that shows something in the pictures, with two voices playing.
    o.set ("l1_osc2_level", 55.0f);
    o.set ("l1_osc3_wave", 2.0f);
    o.set ("l1_osc3_width", 28.0f);
    o.set ("l1_osc3_level", 40.0f);
    o.set ("l1_osc2_wave", 0.0f);
    o.set ("l1_osc2_shape", 35.0f);
    o.set ("l1_svf_cutoff", 2400.0f);
    o.set ("l1_svf_res", 55.0f);
    o.set ("l1_ladder_cutoff", 900.0f);
    o.set ("l1_ladder_res", 62.0f);
    o.set ("l1_ladder_env2", 35.0f);
    o.set ("l1_env2_attack", 0.4f);
    o.set ("l1_env2_sustain", 30.0f);
    o.set ("l1_env3_delay", 1.5f);
    o.set ("l1_env3_hold", 0.8f);
    o.set ("l1_lfo2_wave", 1.0f);
    o.set ("l1_lfo3_wave", 4.0f);
    o.set ("l1_lfo4_wave", 5.0f);
    o.set ("l1_lfo4_sync", 1.0f);
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::noteOn (1, 55, (juce::uint8) 100), 0);
    o.plugin->processBlock (audio, midi);

    for (const auto& [scale, name] : { std::pair<double, const char*> { 1.0, "screen_100" },
                                       { 0.75, "screen_75" }, { 2.0, "screen_200" } })
    {
        o.plugin->setScreenScale (scale);
        o.synthEditor().refreshNow();
        const auto image = o.editor->createComponentSnapshot (o.editor->getLocalBounds());
        CHECK (image.getWidth() == juce::roundToInt (1400 * scale));
        CHECK (image.getHeight() == juce::roundToInt (800 * scale));
        int colours = 0;
        juce::uint32 last = 0;
        for (int x = 0; x < image.getWidth(); x += 3)
        {
            const auto c = image.getPixelAt (x, image.getHeight() / 3).getARGB();
            colours += c != last ? 1 : 0;
            last = c;
        }
        CHECK (colours > 20);                                  // not a blank picture
        picture (o, name);
    }
}

// ---------------------------------------------------------------- Phase 3 screens

namespace
{
    juce::Component* findDeep (juce::Component& root, const juce::String& id)
    {
        if (root.getComponentID() == id)
            return &root;
        for (auto* child : root.getChildren())
            if (auto* found = findDeep (*child, id))
                return found;
        return nullptr;
    }

    // Shown, as far as the component tree says: every parent up to the view is visible.
    bool shownInView (const juce::Component* c, const juce::Component& view)
    {
        for (; c != nullptr && c != &view; c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return c == &view;
    }

    // A temporary preset folder, so that no test touches the real one.
    struct Library : Open
    {
        juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                .getNonexistentChildFile ("polysynth-editor-test", {});
        Library()                                        { plugin->setPresetFolder (folder); }
        ~Library()                                       { folder.deleteRecursively(); }

        void refresh()                                   { synthEditor().refreshNow(); }
        void show (ui::Page p)                           { synthEditor().showPage (p); }

        // What a click on an enabled button does. The click itself is JUCE's own code: with no
        // window there is no mouse position for it to check, so its action is called directly.
        void press (juce::Component* c)
        {
            auto* b = dynamic_cast<juce::Button*> (c);
            CHECK (b != nullptr);
            if (b == nullptr)
                return;
            CHECK (b->isEnabled());
            CHECK (shownInView (b, view()));
            if (b->isEnabled() && b->onClick != nullptr)
            {
                const auto action = b->onClick;
                action();
            }
        }
        void press (const std::string& key)              { press (find (key)); }
        juce::Button& button (const std::string& key)     { return *dynamic_cast<juce::Button*> (find (key)); }

        juce::Component* overlay()                       { return findDeep (view(), "overlay"); }
        bool overlayShown()                              { return overlay()->isVisible(); }
        void answer (const juce::String& id)
        {
            auto* b = dynamic_cast<juce::TextButton*> (findDeep (*overlay(), id));
            CHECK (b != nullptr && b->isVisible());
            if (b != nullptr && b->onClick != nullptr)
                b->onClick();
        }

        juce::Component* row (int slot)                  // slot 0 to 63; nullptr if not shown
        {
            auto* r = findDeep (view(), "route.row." + juce::String (slot + 1));
            return r != nullptr && r->isVisible() ? r : nullptr;
        }
        juce::ComboBox& menu (int slot, const char* id)  { return *dynamic_cast<juce::ComboBox*> (findDeep (*row (slot), id)); }
        juce::Component& depth (int slot)
        {
            return *findDeep (*row (slot), juce::String (params::table()[static_cast<std::size_t> (
                                                 SynthProcessor::routeDepthParameter (slot))].id));
        }
        // What choosing an entry in a drop-down menu does. The menu itself is not opened.
        void choose (int slot, const char* id, int value)
        {
            menu (slot, id).setSelectedId (value + 1, juce::sendNotificationSync);
        }

        // Counts the undo steps by undoing them all and redoing them.
        int steps()
        {
            int n = 0;
            while (plugin->undo())
                ++n;
            for (int i = 0; i < n; ++i)
                CHECK (plugin->redo());
            refresh();
            return n;
        }

        bool key (int code, int mods = 0)
        {
            return view().keyPressed (juce::KeyPress (code, juce::ModifierKeys (mods), 0));
        }
    };

    void pause (int milliseconds)    { std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds)); }

    juce::String pageNameText (ui::Page page)
    {
        const char* const names[] = { "common", "sound", "filters", "wave", "modulation", "motion", "effects", "layers", "play", "library", "output" };
        return juce::String ("page_") + names[static_cast<int> (page)];
    }
    std::string pageName (ui::Page page)             { return pageNameText (page).toStdString(); }

    constexpr int source (ModSource s)      { return static_cast<int> (s); }
    constexpr int destination (ModDest d)   { return static_cast<int> (d); }
}

TEST_CASE (q14_parameter_gestures_make_exactly_the_stated_steps)
{
    Library o;
    auto* knob = o.find ("l1_svf_res");
    const juce::Point<float> middle (knob->getWidth() * 0.5f, 35.0f);
    const juce::Point<float> onValue (knob->getWidth() * 0.5f, static_cast<float> (knob->getHeight()) - 6.0f);
    const juce::MouseWheelDetails up { 0.0f, 0.4f, false, false, false }, down { 0.0f, -0.4f, false, false, false };
    int expected = 0;
    const auto is = [&] (int more, const char* what)
    {
        expected += more;
        const int now = o.steps();
        if (now != expected)
            std::printf ("  after %s: %d steps, expected %d\n", what, now, expected);
        CHECK (now == expected);
        expected = now;
    };
    is (0, "opening");

    drag (*knob, 60.0f, 25);
    is (1, "one drag of 25 moves");
    drag (*knob, -20.0f);
    is (1, "a second drag at once");
    click (*knob, middle);
    is (0, "a click without a drag");
    {
        const juce::Point<float> start = middle;
        knob->mouseDown (mouse (*knob, start, start));
        knob->mouseDrag (mouse (*knob, start.translated (0.0f, -30.0f), start, juce::ModifierKeys::leftButtonModifier, 1, true));
        CHECK (! o.plugin->undo());                          // nothing happens during a drag
        knob->mouseDrag (mouse (*knob, start, start, juce::ModifierKeys::leftButtonModifier, 1, true));
        knob->mouseUp (mouse (*knob, start, start, juce::ModifierKeys::leftButtonModifier, 1, true));
    }
    is (0, "a drag that returns to where it began");

    knob->mouseDoubleClick (mouse (*knob, middle, middle, juce::ModifierKeys::leftButtonModifier, 2));
    is (1, "double-click to the default");
    knob->mouseDoubleClick (mouse (*knob, middle, middle, juce::ModifierKeys::leftButtonModifier, 2));
    is (0, "double-click when already at the default");

    auto* box = typingBox (o.view());
    const auto type = [&] (const char* text, bool enter)
    {
        click (*knob, onValue);
        box->setText (text, false);
        const auto action = enter ? box->onReturnKey : box->onEscapeKey;
        action();
    };
    type ("33", true);
    is (1, "one typed value");
    type ("33", true);
    is (0, "typing the same value");
    type ("66", false);
    is (0, "typing cancelled");
    type ("nonsense", true);
    is (0, "text that is not a value");
    click (*knob, onValue);
    box->setText ("80", false);
    CHECK (o.key (juce::KeyPress::escapeKey));
    CHECK (! box->isVisible());
    is (0, "typing cancelled by Escape");

    for (int i = 0; i < 4; ++i)
        knob->mouseWheelMove (mouse (*knob, middle, middle, 0), up);
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    is (1, "4 wheel notches and 2 arrow keys at once");
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), up);
    pause (650);
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), up);
    is (2, "two notches 0.65 s apart");
    pause (650);
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), up);
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), down);
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    is (0, "wheel and arrows that end where they began");
    pause (650);
    knob->mouseWheelMove (mouse (*knob, middle, middle, 0), up);
    auto* other = o.find ("l1_ladder_res");
    other->mouseWheelMove (mouse (*other, middle, middle, 0), up);
    is (2, "wheel on one control and then another");
    CHECK (knob->keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    is (1, "Home");

    auto* octave = o.find ("l1_osc2_octave");
    const float cell = static_cast<float> (octave->getWidth()) / 5.0f;
    click (*octave, { 4.5f * cell, 10.0f });
    is (1, "a click on a choice");
    click (*octave, { 4.5f * cell, 10.0f });
    is (0, "a click on the choice already made");
    click (*o.find ("l1_ladder_on"), { 20.0f, 10.0f });
    is (1, "a click on a switch");

    // Not covered: these never create steps.
    o.plugin->setVoicePool (32);
    o.plugin->setOfflineFourTimes (true);
    o.plugin->setScreenScale (1.25);
    o.set ("l1_osc1_level", 12.0f);                          // as the host does
    juce::AudioBuffer<float> audio (2, 256);
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 90), 1);
    o.plugin->processBlock (audio, midi);
    CHECK (o.plugin->savePreset ("Step count", false) == SynthProcessor::SaveOutcome::saved);
    is (0, "settings, host changes, MIDI and saving");
}

TEST_CASE (q14_route_actions_make_exactly_the_stated_steps)
{
    Library o;
    o.show (ui::Page::modulation);
    auto& add = o.button ("route.add");
    CHECK (add.isEnabled());
    CHECK (o.steps() == 0);
    o.set ("l1_route01_depth", 40.0f);                       // the host moves a free slot's depth

    o.press ("route.add");
    CHECK (o.row (0) != nullptr);
    CHECK (! add.isEnabled());                               // one draft at a time
    CHECK (add.getTooltip().contains ("First choose"));
    CHECK (add.getDescription().contains ("Unavailable"));
    CHECK (! o.depth (0).isEnabled());
    CHECK (o.plugin->routeCount() == 0);
    CHECK (o.steps() == 0);
    CHECK (o.key (juce::KeyPress::escapeKey));
    CHECK (o.row (0) == nullptr);
    CHECK (add.isEnabled());
    CHECK (! o.key (juce::KeyPress::escapeKey));             // nothing left to cancel
    CHECK (o.steps() == 0);

    o.press ("route.add");
    o.choose (0, "route.source", source (ModSource::lfo1));
    o.refresh();
    CHECK (o.menu (0, "route.source").getSelectedId() == source (ModSource::lfo1) + 1);   // kept while a draft
    CHECK (o.plugin->routeCount() == 0);
    o.press (findDeep (*o.row (0), "route.remove"));
    CHECK (o.row (0) == nullptr);
    CHECK (o.steps() == 0);

    o.press ("route.add");
    o.choose (0, "route.via", source (ModSource::modWheel));
    o.choose (0, "route.dest", destination (ModDest::pan));
    CHECK (o.plugin->routeCount() == 0);
    o.choose (0, "route.source", source (ModSource::lfo2));  // completes it
    CHECK (o.plugin->routeCount() == 1);
    CHECK (o.plugin->route (0) == (RouteIdentity { ModSource::lfo2, ModDest::pan, ModSource::modWheel }));
    CHECK (o.value ("l1_route01_depth") == 0.0f);            // not the 40% the slot held
    CHECK (o.steps() == 1);

    o.choose (0, "route.source", source (ModSource::velocity));
    CHECK (o.steps() == 2);
    o.choose (0, "route.dest", destination (ModDest::svfCutoff));
    CHECK (o.steps() == 3);
    o.choose (0, "route.via", source (ModSource::none));
    CHECK (o.steps() == 4);
    o.choose (0, "route.via", source (ModSource::none));     // the same again
    CHECK (o.steps() == 4);
    CHECK (o.plugin->route (0) == (RouteIdentity { ModSource::velocity, ModDest::svfCutoff, ModSource::none }));

    // The depth, with the same gestures as a knob.
    auto& depth = o.depth (0);
    const juce::Point<float> onBar (40.0f, 12.0f), onValue (static_cast<float> (depth.getWidth()) - 30.0f, 12.0f);
    Counter counter;
    o.param ("l1_route01_depth").addListener (&counter);
    drag (depth, 50.0f, 20);
    CHECK (counter.begins == 1 && counter.ends == 1);
    CHECK (std::abs (o.param ("l1_route01_depth").getValue() - 0.75f) < 0.01f);
    CHECK (o.steps() == 5);
    drag (depth, 20.0f, 10, true);                           // Shift: 10 times finer
    CHECK (std::abs (o.param ("l1_route01_depth").getValue() - 0.76f) < 0.003f);
    CHECK (o.steps() == 6);
    o.param ("l1_route01_depth").removeListener (&counter);
    depth.mouseDoubleClick (mouse (depth, onBar, onBar, juce::ModifierKeys::leftButtonModifier, 2));
    CHECK (std::abs (o.value ("l1_route01_depth")) < 0.001f);
    CHECK (o.steps() == 7);
    auto* box = typingBox (o.view());
    click (depth, onValue);
    CHECK (box->isVisible());
    box->setText ("-25", false);
    { const auto action = box->onReturnKey; action(); }
    CHECK (std::abs (o.value ("l1_route01_depth") + 25.0f) < 0.01f);
    CHECK (o.steps() == 8);
    CHECK (depth.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (depth.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    CHECK (o.steps() == 9);
    CHECK (depth.keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (std::abs (o.value ("l1_route01_depth")) < 0.001f);
    CHECK (o.steps() == 10);
    o.set ("l1_route01_depth", 60.0f);

    o.press (findDeep (*o.row (0), "route.remove"));
    CHECK (o.row (0) == nullptr);
    CHECK (o.plugin->routeCount() == 0);
    CHECK (o.value ("l1_route01_depth") == 0.0f);
    CHECK (o.steps() == 11);

    // Undo and redo from the header and from the keyboard.
    const int command = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    CHECK (o.button ("undo").getTooltip().startsWith ("Undo: Remove route 1"));
    CHECK (! o.button ("redo").isEnabled());
    CHECK (o.button ("redo").getTooltip() == "Nothing to redo");
    o.press ("undo");
    CHECK (o.row (0) != nullptr);
    CHECK (std::abs (o.value ("l1_route01_depth") - 60.0f) < 0.001f);
    CHECK (o.menu (0, "route.dest").getSelectedId() == destination (ModDest::svfCutoff) + 1);
    o.press ("redo");
    CHECK (o.row (0) == nullptr);
    CHECK (o.key ('Z', command));
    CHECK (o.row (0) != nullptr);
    CHECK (o.key ('Z', command | shift));
    CHECK (o.row (0) == nullptr);
    CHECK (o.key ('z', command));
    CHECK (o.row (0) != nullptr);
   #if ! JUCE_MAC
    CHECK (o.key ('y', command));
    CHECK (o.row (0) == nullptr);
   #endif
    CHECK (! o.key ('z'));                                   // no modifier: not a shortcut
    CHECK (! o.key ('q', command));

    // A draft whose slot is filled from elsewhere is dropped.
    o.plugin->initPatch();
    o.refresh();
    o.press ("route.add");
    CHECK (o.row (0) != nullptr);
    CHECK (o.plugin->addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none }));
    o.refresh();
    CHECK (add.isEnabled());
    CHECK (o.menu (0, "route.source").getSelectedId() == source (ModSource::lfo1) + 1);
}

TEST_CASE (q14_preset_actions_make_one_step_or_none)
{
    Library o;
    o.set ("l1_svf_cutoff", 1234.0f);
    CHECK (o.plugin->addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none }));
    o.refresh();
    CHECK (o.button ("preset.name").getButtonText() == "Init *");
    const int before = o.steps();

    // Header Save with no name opens Save as, and saves nothing yet.
    o.press ("preset.save");
    CHECK (o.synthEditor().currentPage() == ui::Page::library);
    CHECK (! o.folder.exists());
    auto* name = dynamic_cast<juce::TextEditor*> (findDeep (o.view(), "library.name.editor"));
    CHECK (name != nullptr);
    name->setText ("Bright pad", false);
    o.press ("library.saveas");
    CHECK (o.folder.getChildFile ("Bright pad.polypreset").existsAsFile());
    CHECK (name->getText().isEmpty());
    CHECK (o.button ("preset.name").getButtonText() == "Bright pad");
    auto* list = dynamic_cast<screen::PresetList*> (o.find ("library.list"));
    CHECK (list->shownNames().size() == 13);                 // with the 12 factory sounds
    o.press ("library.source.mine");
    CHECK (list->shownNames().size() == 1);
    CHECK (o.steps() == before);                             // saving is not a step

    // Saving again asks first. Cancel and Escape leave the file alone.
    const auto file = o.folder.getChildFile ("Bright pad.polypreset");
    const auto first = file.loadFileAsString();
    o.set ("l1_svf_cutoff", 2000.0f);
    CHECK (o.button ("preset.name").getButtonText() == "Bright pad *");
    o.press ("library.save");
    CHECK (o.overlayShown());
    o.answer ("overlay.cancel");
    CHECK (! o.overlayShown());
    CHECK (file.loadFileAsString() == first);
    o.press ("preset.save");
    CHECK (o.overlayShown());
    CHECK (! o.key ('z', juce::ModifierKeys::commandModifier));       // shortcuts wait for the answer
    CHECK (o.key (juce::KeyPress::escapeKey));
    CHECK (! o.overlayShown());
    CHECK (file.loadFileAsString() == first);
    o.press ("preset.save");
    o.answer ("overlay.replace");
    CHECK (file.loadFileAsString() != first);
    CHECK (o.button ("preset.name").getButtonText() == "Bright pad");
    CHECK (o.steps() == before);

    // A name that is not allowed: a message, and no file.
    name->setText ("a/b", false);
    o.press ("library.saveas");
    CHECK (dismissButtonShown (o.view()));
    CHECK (o.folder.getNumberOfChildFiles (juce::File::findFiles) == 1);

    // Init: one step. Loading from the list: one step. Previous and Next: one each.
    o.press ("init");
    CHECK (o.button ("preset.name").getButtonText() == "Init");
    CHECK (o.plugin->routeCount() == 0);
    CHECK (o.steps() == before + 1);
    auto* names = findDeep (o.view(), "library.names");
    const auto cell = ui::presetCell (0, 1, names->getWidth(), list->getHeight() / ui::presetRowHeight);
    click (*names, { static_cast<float> (cell.x + 20), static_cast<float> (cell.y + 10) });
    o.refresh();
    CHECK (o.button ("preset.name").getButtonText() == "Bright pad");
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 2000.0f) < 0.5f);
    CHECK (o.plugin->routeCount() == 1);
    CHECK (o.steps() == before + 2);
    o.press ("init");
    CHECK (names->keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (names->keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
    o.refresh();
    CHECK (o.plugin->presetName() == "Bright pad");
    CHECK (o.steps() == before + 4);
    o.press ("init");
    o.press ("preset.next");
    CHECK (o.plugin->presetName() == "Bright pad");
    CHECK (o.steps() == before + 6);

    // Load from file (after the system file window).
    o.press ("init");
    o.synthEditor().loadFileChosen (file);
    CHECK (o.plugin->presetName() == "Bright pad");
    CHECK (o.steps() == before + 8);
    o.synthEditor().loadFileChosen (o.folder.getChildFile ("missing.polypreset"));
    CHECK (o.steps() == before + 8);                         // failed: nothing changed

    // A file deleted behind the page's back: a message, and the list is read again.
    o.show (ui::Page::library);
    CHECK (file.deleteFile());
    click (*names, { static_cast<float> (cell.x + 20), static_cast<float> (cell.y + 10) });
    o.refresh();
    CHECK (list->shownNames().isEmpty());
    CHECK (o.steps() == before + 8);

    // Importing: Cancel is nothing, a choice is one step, and the report is shown.
    const auto m1p = o.folder.getSiblingFile (o.folder.getFileName() + ".m1p");
    CHECK (m1p.replaceWithText ("/p/version 14\n/p/part/t/1/p/fa/p 69\n/p/part/t/1/p/mix/o1/g 0.5\n"
                                "/p/part/t/1/p/mix/o1/fa true\n"));
    CHECK (! o.button ("library.report").isEnabled());
    CHECK (o.button ("library.report").getTooltip() == "Nothing has been imported yet");
    o.synthEditor().importFileChosen (m1p);
    CHECK (o.overlayShown());
    o.answer ("overlay.cancel");
    CHECK (o.steps() == before + 8);
    o.synthEditor().importFileChosen (m1p);
    o.answer ("overlay.synth1");
    CHECK (o.overlayShown());                                // the report
    auto* overlay = dynamic_cast<screen::Overlay*> (o.overlay());
    CHECK (overlay->titleShown() == "Import report");
    CHECK (overlay->reportShown().contains ("GUESSED"));
    CHECK (overlay->reportShown().contains ("FROM THE FORMAT REPORT"));
    picture (o, "page_import_report");
    CHECK (! dismissButtonShown (o.view()));                 // the message waits behind the box
    o.answer ("overlay.close");
    CHECK (dismissButtonShown (o.view()));
    o.refresh();
    CHECK (o.button ("library.report").isEnabled());
    o.press ("library.report");
    CHECK (o.overlayShown());
    o.answer ("overlay.close");
    CHECK (o.steps() == before + 9);
    m1p.deleteFile();
}

// Q19 on the screen: .xml and .m1p files are listed and load like presets.
TEST_CASE (q19_xml_and_m1p_files_load_from_the_screen)
{
    Library o;
    CHECK (o.folder.createDirectory().wasOk());
    auto sound = defaultValues();
    sound[static_cast<std::size_t> (indexOf ("l1_svf_cutoff"))] = 640.0f;
    const auto xml = o.folder.getChildFile ("A plain.xml");
    const auto hardware = o.folder.getChildFile ("B hardware.m1p");
    CHECK (xml.replaceWithText (presets::toXmlText (sound, {})));
    CHECK (hardware.replaceWithText ("/p/version 14\n/p/part/t/1/p/mix/o1/g 0.5\n"));
    o.show (ui::Page::library);
    o.press ("library.source.mine");
    o.press ("library.refresh");
    auto* list = dynamic_cast<screen::PresetList*> (o.find ("library.list"));
    CHECK (list->shownNames() == juce::StringArray ({ "A plain", "B hardware" }));
    auto* names = findDeep (o.view(), "library.names");
    const auto cell = [&] (int i)
    {
        const auto c = ui::presetCell (i, 2, names->getWidth(), list->getHeight() / ui::presetRowHeight);
        return juce::Point<float> (static_cast<float> (c.x + 20), static_cast<float> (c.y + 10));
    };
    click (*names, cell (0));
    o.refresh();
    CHECK (! o.overlayShown());
    CHECK (o.button ("preset.name").getButtonText() == "A plain");
    CHECK (std::abs (o.value ("l1_svf_cutoff") - 640.0f) < 0.5f);
    const int before = o.steps();

    // A .m1p in the list asks which synth. Cancel changes nothing.
    click (*names, cell (1));
    CHECK (o.overlayShown());
    o.answer ("overlay.cancel");
    CHECK (o.steps() == before);
    click (*names, cell (1));
    o.answer ("overlay.synth1");
    o.answer ("overlay.close");
    o.refresh();
    CHECK (o.button ("preset.name").getButtonText() == "B hardware *");
    CHECK (o.steps() == before + 1);

    // Load from file takes the same three kinds.
    o.synthEditor().loadFileChosen (xml);
    CHECK (o.plugin->presetName() == "A plain" && ! o.overlayShown());
    o.synthEditor().loadFileChosen (hardware);
    CHECK (o.overlayShown());
    o.answer ("overlay.cancel");
    CHECK (o.plugin->presetName() == "A plain");

    // Next converts the .m1p without asking, and says which synth.
    o.press ("preset.next");
    CHECK (o.plugin->presetName() == "B hardware" && ! o.overlayShown());
    CHECK (o.plugin->loadMessage().contains ("synth 1"));
    CHECK (dismissButtonShown (o.view()));
}

TEST_CASE (a_dismissed_message_does_not_hide_a_later_one_with_the_same_words)
{
    Library o;
    o.synthEditor().loadFileChosen (o.folder.getChildFile ("not there.polypreset"));
    CHECK (dismissButtonShown (o.view()));
    for (auto* child : o.view().getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (child))
        {
            b->onClick();
            break;
        }
    CHECK (! dismissButtonShown (o.view()));
    o.refresh();
    CHECK (! dismissButtonShown (o.view()));
    o.synthEditor().loadFileChosen (o.folder.getChildFile ("not there.polypreset"));
    o.refresh();
    CHECK (dismissButtonShown (o.view()));
}

TEST_CASE (q16_every_page_and_layer_at_75_100_and_200_percent)
{
    Library o;
    for (int slot : { 0, 3, 17, 40, 63 })
        CHECK (o.plugin->addRoute (slot, { ModSource::lfo1, ModDest::pan, ModSource::none }));
    // How many shown controls drive each parameter, in the whole tree, on one page.
    const auto count = [&] (std::vector<int>& shown, bool onlyFollowing)
    {
        shown.assign (params::table().size(), 0);
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (! c.isVisible())
                return;
            if (auto* control = dynamic_cast<screen::ParameterControl*> (&c))
                if (! onlyFollowing || control->item.followsLayer
                    || params::table()[static_cast<std::size_t> (control->index)].field == params::Field::routeDepth)
                    ++shown[static_cast<std::size_t> (control->index)];
            for (auto* child : c.getChildren())
                walk (*child);
        };
        for (auto* child : o.view().getChildren())
            walk (*child);
    };
    // Visible direct children, and the parts of each shown route row, must not overlap.
    const auto overlapping = [&] (juce::Component& parent)
    {
        int bad = 0;
        const auto& children = parent.getChildren();
        // The cable layer lies over the whole page on purpose; it takes the mouse only on its handles.
        const auto laidOut = [&] (juce::Component* c)
        {
            return c->isVisible() && dynamic_cast<screen::CableLayer*> (c) == nullptr;
        };
        for (int a = 0; a < children.size(); ++a)
        {
            if (! laidOut (children[a]))
                continue;
            bad += parent.getLocalBounds().contains (children[a]->getBounds()) ? 0 : 1;
            for (int b = a + 1; b < children.size(); ++b)
                bad += laidOut (children[b]) && children[a]->getBounds().intersects (children[b]->getBounds()) ? 1 : 0;
        }
        return bad;
    };
    std::vector<int> total (params::table().size(), 0);
    for (double scale : { 0.75, 1.0, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        total.assign (params::table().size(), 0);
        for (int layer = 0; layer < numLayers; ++layer)
        {
            o.synthEditor().showLayer (layer);
            for (const auto page : ui::allPages)
            {
                o.show (page);
                o.refresh();
                CHECK (o.editor->getWidth() == juce::roundToInt (1400 * scale));
                CHECK (o.editor->getHeight() == juce::roundToInt (800 * scale));
                CHECK (o.editor->getLocalBounds().contains (o.editor->getLocalArea (&o.view(), o.view().getLocalBounds())));
                const int bad = overlapping (o.view());
                CHECK (bad == 0);
                if (page == ui::Page::modulation && layer == 0)
                    for (int slot : { 0, 3, 17, 40, 63 })
                    {
                        CHECK (o.row (slot) != nullptr);
                        CHECK (overlapping (*o.row (slot)) == 0);
                    }
                // On layers 2 and 3 only the controls that follow the layer are counted again.
                std::vector<int> shown;
                count (shown, layer > 0);
                for (std::size_t i = 0; i < shown.size(); ++i)
                    total[i] += shown[i];
                if (scale == 1.0 && layer == 0)
                    picture (o, pageName (page));
            }
        }
        o.synthEditor().showLayer (0);
        constexpr int pages = static_cast<int> (std::size (ui::allPages));
        int wrong = 0;
        for (std::size_t i = 0; i < total.size(); ++i)
        {
            const auto& info = params::table()[i];
            const bool isDepth = info.field == params::Field::routeDepth;
            int expected = isDepth ? 0 : 1;
            // The header's controls are on every page.
            for (const auto& item : ui::screen().items)
                if (item.parameter == static_cast<int> (i) && item.page == ui::Page::common)
                    expected = pages;
            for (int slot : { 0, 3, 17, 40, 63 })
                if (static_cast<int> (i) == SynthProcessor::routeDepthParameter (slot))
                    expected = 1;
            // A control with a second copy on the Filters page is seen on both pages.
            for (const auto& item : ui::screen().items)
                if (item.secondCopy)
                    for (int l = 0; l < (item.followsLayer ? numLayers : 1); ++l)
                        if (ui::onLayer (item.parameter, l) == static_cast<int> (i))
                            expected = 2;
            if (total[i] != expected)
            {
                ++wrong;
                if (wrong <= 5)
                    std::printf ("  %s: %d controls, expected %d\n", info.id.c_str(), total[i], expected);
            }
        }
        std::printf ("  %3.0f%%: %d parameters with the wrong number of controls\n", scale * 100.0, wrong);
        CHECK (wrong == 0);
    }
    o.plugin->setScreenScale (1.0);

    // Unavailable items say why.
    int unavailable = 0;
    for (const auto& item : ui::screen().items)
        if (! item.available)
        {
            ++unavailable;
            auto* c = o.find (item.key);
            CHECK (! c->isEnabled());
            CHECK (dynamic_cast<juce::SettableTooltipClient*> (c)->getTooltip().isNotEmpty());
        }
    CHECK (unavailable == 0);              // every placeholder of earlier phases is now real

    // 64 routes: all rows, the wheel scrolls and changes nothing, and Add says why it is off.
    o.show (ui::Page::modulation);
    for (int slot = 0; slot < numRoutes; ++slot)
        if (! o.plugin->route (slot).isUsed())
            CHECK (o.plugin->addRoute (slot, { ModSource::envelope1, ModDest::osc2Width, ModSource::velocity }));
    o.refresh();
    int rows = 0;
    for (int slot = 0; slot < numRoutes; ++slot)
        rows += o.row (slot) != nullptr ? 1 : 0;
    CHECK (rows == 64);
    auto& add = o.button ("route.add");
    CHECK (! add.isEnabled());
    CHECK (add.getTooltip() == "All 64 routes are in use, so no more can be added");
    auto* list = dynamic_cast<screen::RouteList*> (o.find ("route.list"));
    CHECK (list->countText().contains ("64 of 64"));
    CHECK (! list->startDraft());
    const auto stepsBefore = o.steps();
    const auto valuesBefore = o.plugin->currentValues();
    const auto routesBefore = o.plugin->routeTable();
    const juce::MouseWheelDetails down { 0.0f, -0.4f, false, false, false };
    for (const char* over : { "route.source", "route.dest", "route.via", "depth" })
    {
        auto& c = std::string (over) == "depth" ? o.depth (2) : static_cast<juce::Component&> (o.menu (2, over));
        const int at = list->scrollPosition();
        c.mouseWheelMove (mouse (c, { 10.0f, 10.0f }, { 10.0f, 10.0f }, 0), down);
        std::printf ("  wheel over %-12s scrolled from %d to %d\n", over, at, list->scrollPosition());
        CHECK (list->scrollPosition() > at);
    }
    CHECK (o.plugin->currentValues() == valuesBefore);
    CHECK (o.plugin->routeTable() == routesBefore);
    CHECK (o.steps() == stepsBefore);
    picture (o, "page_modulation_64");

    // Taking routes away keeps the others in their slots.
    CHECK (o.plugin->removeRoute (10));
    o.refresh();
    CHECK (o.row (10) == nullptr);
    CHECK (o.row (11) != nullptr && o.row (11)->getY() == 10 * ui::routeRowHeight);
    CHECK (add.isEnabled());
    o.press ("route.add");
    CHECK (o.row (10) != nullptr);

    // A full list of preset names, and the in-window box over it.
    o.folder.createDirectory();
    for (int i = 0; i < 130; ++i)
        CHECK (o.folder.getChildFile ("Preset " + juce::String (1000 + i) + ".polypreset").replaceWithText ("x"));
    o.show (ui::Page::library);
    CHECK (dynamic_cast<screen::PresetList*> (o.find ("library.list"))->shownNames().size() == 142);
    picture (o, "page_library_130");
    auto* name = dynamic_cast<juce::TextEditor*> (findDeep (o.view(), "library.name.editor"));
    name->setText ("Preset 1000", false);
    o.press ("library.saveas");
    CHECK (o.overlayShown());
    CHECK (overlapping (*o.overlay()) == 0);
    picture (o, "page_confirm");
}

// ---------------------------------------------------------------- Phases 4 to 21

namespace
{
    screen::CableLayer& cableLayer (Open& o)
    {
        return *dynamic_cast<screen::CableLayer*> (o.find ("cable.layer"));
    }
    screen::ParameterControl& knobFor (Open& o, const char* key)
    {
        return *dynamic_cast<screen::ParameterControl*> (o.find (key));
    }
    // Drags a source chip and lets go over `at`, in the page's coordinates.
    void dragChip (Open& o, const char* key, juce::Point<int> at)
    {
        auto& chip = *o.find (key);
        const auto start = juce::Point<float> (chip.getWidth() * 0.5f, chip.getHeight() * 0.5f);
        const auto end = (at - chip.getPosition()).toFloat();
        const int left = juce::ModifierKeys::leftButtonModifier;
        chip.mouseDown (mouse (chip, start, start, left));
        chip.mouseDrag (mouse (chip, end, start, left, 1, true));
        chip.mouseUp (mouse (chip, end, start, left, 1, true));
    }
    void dragFrom (juce::Component& c, juce::Point<float> from, juce::Point<float> to)
    {
        const int left = juce::ModifierKeys::leftButtonModifier;
        c.mouseDown (mouse (c, from, from, left));
        for (int i = 1; i <= 8; ++i)
            c.mouseDrag (mouse (c, from + (to - from) * (static_cast<float> (i) / 8.0f), from, left, 1, true));
        c.mouseUp (mouse (c, to, from, left, 1, true));
    }
    void playNote (Open& o, int note, int blocks = 4)
    {
        juce::AudioBuffer<float> audio (2, 512);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0 && note > 0)
                midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
            o.plugin->processBlock (audio, midi);
        }
    }
}

TEST_CASE (f09_the_layer_buttons_move_every_per_layer_control)
{
    Library o;
    CHECK (o.synthEditor().editedLayer() == 0);
    o.press ("layer2");
    CHECK (o.synthEditor().editedLayer() == 1);
    auto& knob = knobFor (o, "l1_svf_cutoff");
    CHECK (knob.index == indexOf ("l2_svf_cutoff") && knob.getTitle().startsWith ("L2 "));
    const float one = o.value ("l1_svf_cutoff"), two = o.value ("l2_svf_cutoff");
    drag (knob, -60.0f);
    CHECK (o.value ("l1_svf_cutoff") == one && o.value ("l2_svf_cutoff") < two);
    CHECK (o.steps() == 1);
    // Globals do not move.
    CHECK (knobFor (o, "global_bend_range").index == indexOf ("global_bend_range"));
    // The route list is layer 2's.
    CHECK (o.plugin->addRoute (4, { ModSource::lfo1, ModDest::pan, ModSource::none }, 1));
    o.show (ui::Page::modulation);
    o.refresh();
    CHECK (o.row (4) != nullptr);
    o.press ("route.add");
    o.choose (0, "route.source", source (ModSource::velocity));
    o.choose (0, "route.dest", destination (ModDest::svfCutoff));
    CHECK (o.plugin->route (0, 1).source == ModSource::velocity && ! o.plugin->route (0, 0).isUsed());
    o.press ("layer1");
    o.refresh();
    CHECK (o.row (4) == nullptr && o.row (0) == nullptr);
    CHECK (knobFor (o, "l1_svf_cutoff").index == indexOf ("l1_svf_cutoff"));
}

TEST_CASE (f10_cables_make_move_and_remove_routes_one_gesture_one_step)
{
    Library o;
    o.show (ui::Page::sound);
    o.refresh();
    auto& cutoff = knobFor (o, "l1_svf_cutoff");
    auto& res = knobFor (o, "l1_svf_res");
    auto& cables = cableLayer (o);
    CHECK (o.steps() == 0);
    // Dropped on nothing: nothing happens.
    dragChip (o, "chip.lfo1", { 700, 380 });
    CHECK (o.steps() == 0 && o.plugin->routeCount() == 0);
    dragChip (o, "chip.lfo1", cutoff.getBounds().getCentre());
    o.refresh();
    CHECK (o.plugin->routeCount() == 1);
    CHECK ((o.plugin->route (0) == RouteIdentity { ModSource::lfo1, ModDest::svfCutoff, ModSource::none }));
    CHECK (std::abs (o.value ("l1_route01_depth") - 25.0f) < 0.01f);
    CHECK (o.steps() == 1);
    CHECK (cables.shownCables().size() == 1);

    // The square handle: the depth, as one step.
    auto c = cables.shownCables().front();
    CHECK (cables.hitTest (juce::roundToInt (c.mid.x), juce::roundToInt (c.mid.y)));
    CHECK (! cables.hitTest (700, 380));
    dragFrom (cables, c.mid, c.mid.translated (0.0f, -40.0f));
    o.refresh();
    CHECK (o.value ("l1_route01_depth") > 26.0f && o.steps() == 2);

    // The round handle onto another control: the route moves and keeps its depth.
    const float depthNow = o.value ("l1_route01_depth");
    c = cables.shownCables().front();
    dragFrom (cables, c.to, res.getBounds().getCentre().toFloat());
    o.refresh();
    CHECK (o.plugin->route (0).dest == ModDest::svfResonance && o.value ("l1_route01_depth") == depthNow);
    CHECK (o.steps() == 3);

    // Onto an empty place: removed, as one step, and one undo brings it back whole.
    c = cables.shownCables().front();
    dragFrom (cables, c.to, { 700.0f, 380.0f });
    o.refresh();
    CHECK (o.plugin->routeCount() == 0 && cables.shownCables().empty() && o.steps() == 4);
    CHECK (o.plugin->undo());
    CHECK (o.plugin->route (0).dest == ModDest::svfResonance && o.value ("l1_route01_depth") == depthNow);

    // Amp level and pan are targets through their tiles; the Cables button hides the lines.
    dragChip (o, "chip.env3", o.find ("tile.pan")->getBounds().getCentre());
    o.refresh();
    CHECK (o.plugin->route (1).dest == ModDest::pan);
    o.press ("cables");
    CHECK (cables.shownCables().empty());
    o.press ("cables");
    CHECK (cables.shownCables().size() == 2);
    // On another layer: that layer's routes, and a drop adds to that layer.
    o.press ("layer3");
    o.refresh();
    CHECK (cables.shownCables().empty());
    dragChip (o, "chip.velocity", knobFor (o, "l1_ladder_cutoff").getBounds().getCentre());
    CHECK (o.plugin->route (0, 2).dest == ModDest::ladderCutoff && o.plugin->routeCount() == 3);
    // A full layer takes no more.
    for (int slot = 1; slot < numRoutes; ++slot)
        o.plugin->addRoute (slot, { ModSource::lfo2, ModDest::noiseLevel, ModSource::none }, 2);
    const int count = o.plugin->routeCount();
    dragChip (o, "chip.lfo3", knobFor (o, "l1_ladder_cutoff").getBounds().getCentre());
    CHECK (o.plugin->routeCount() == count);
}

TEST_CASE (f11_drawing_a_wave_and_the_wave_buttons)
{
    Library o;
    o.show (ui::Page::wave);
    o.refresh();
    auto& editor = *o.find ("wave.editor2");
    CHECK (! o.button ("wave.reset2").isEnabled());
    CHECK (o.plugin->wave (0, 1) == nullptr);
    dragFrom (editor, { 0.0f, 20.0f }, { static_cast<float> (editor.getWidth() - 1), 170.0f });
    o.refresh();
    const auto drawn = o.plugin->wave (0, 1);
    CHECK (drawn != nullptr && o.value ("l1_osc2_type") == 1.0f && o.steps() == 1);
    if (drawn != nullptr)
    {
        // A straight line from near the top to near the bottom.
        int rises = 0;
        for (int i = 1; i < waveFrameSize; ++i)
            rises += drawn->samples[static_cast<std::size_t> (i)] > drawn->samples[static_cast<std::size_t> (i - 1)] ? 1 : 0;
        CHECK (rises == 0 && drawn->samples.front() > 20000 && drawn->samples.back() < -20000);
    }
    CHECK (o.button ("wave.reset2").isEnabled());
    o.press ("wave.reset2");
    CHECK (o.plugin->wave (0, 1) == nullptr && o.steps() == 2);
    // A file that cannot be used is reported on the screen.
    o.synthEditor().waveFileChosen (0, o.folder.getChildFile ("none.wav"));
    CHECK (o.plugin->loadMessage().contains ("Nothing was changed") && o.steps() == 2);
}

TEST_CASE (f18_snapshot_buttons)
{
    Library o;
    o.show (ui::Page::motion);
    o.refresh();
    CHECK (! o.button ("snapshot.clear1").isEnabled());
    o.press ("snapshot.capture1");
    CHECK (o.plugin->snapshotCaptured (0) && o.button ("snapshot.clear1").isEnabled());
    o.press ("snapshot.clear1");
    CHECK (! o.plugin->snapshotCaptured (0) && o.steps() == 2);
}

// V01 at the screen, V03 and V04.
TEST_CASE (v_the_screen_shows_live_values_and_clears_them)
{
    Library o;
    o.show (ui::Page::sound);
    o.set ("l1_env1_sustain", 80.0f);
    o.set ("l1_lfo2_sync", 1.0f);
    CHECK (o.plugin->addRoute (0, { ModSource::envelope1, ModDest::svfCutoff, ModSource::none }, 0, -40.0f));
    CHECK (o.plugin->addRoute (1, { ModSource::envelope1, ModDest::ampLevel, ModSource::none }, 0, 50.0f));
    auto& cutoff = knobFor (o, "l1_svf_cutoff");
    auto& res = knobFor (o, "l1_svf_res");
    auto& meter = *dynamic_cast<screen::PeakMeter*> (o.find ("mb.output"));
    auto& amp = *dynamic_cast<screen::Tile*> (o.find ("tile.amplevel"));

    // Not seen: nothing is published or marked.
    playNote (o, 57);
    o.refresh();
    CHECK (cutoff.livePosition() < 0.0f && amp.shownReading().isEmpty() && meter.text() == "Output peak: -");

    o.synthEditor().pretendShowing (true);
    o.refresh();
    playNote (o, 0);
    o.refresh();
    CHECK (cutoff.livePosition() >= 0.0f && cutoff.livePosition() < cutoff.parameter->getValue());
    CHECK (res.livePosition() < 0.0f);                       // nothing moves it
    CHECK (amp.shownReading().endsWith ("%") && amp.shownReading() != "100%");
    CHECK (meter.text() != "Output peak: -");
    picture (o, "live_sound");
    for (const auto& [scale, name] : { std::pair<double, const char*> { 0.75, "live_sound_75" },
                                       { 2.0, "live_sound_200" } })
    {
        o.plugin->setScreenScale (scale);
        o.refresh();
        playNote (o, 0, 1);
        o.refresh();
        CHECK (cutoff.livePosition() >= 0.0f);
        picture (o, name);
    }
    o.plugin->setScreenScale (1.0);
    o.show (ui::Page::modulation);
    playNote (o, 0, 1);
    o.refresh();
    auto* list = dynamic_cast<screen::RouteList*> (o.find ("route.list"));
    CHECK (list->activity (0) < -0.1f && list->activity (1) > 0.1f && list->activity (2) == 0.0f);
    picture (o, "live_modulation");

    // No new picture for 250 ms: everything is cleared.
    o.show (ui::Page::sound);
    pause (320);
    o.refresh();
    CHECK (cutoff.livePosition() < 0.0f && amp.shownReading().isEmpty() && meter.text() == "Output peak: -");

    playNote (o, 0, 1);
    o.refresh();
    CHECK (cutoff.livePosition() >= 0.0f);
    // Bypass clears the voice's marks.
    juce::AudioBuffer<float> audio (2, 512);
    juce::MidiBuffer none;
    o.plugin->processBlockBypassed (audio, none);
    o.refresh();
    CHECK (cutoff.livePosition() < 0.0f && amp.shownReading().isEmpty());
    playNote (o, 0, 2);
    // Hidden again: cleared at once.
    o.synthEditor().pretendShowing (false);
    o.refresh();
    CHECK (cutoff.livePosition() < 0.0f && meter.text() == "Output peak: -");
}

TEST_CASE (pictures_of_the_new_pages_with_something_on_them)
{
    Library o;
    o.show (ui::Page::sound);
    for (const auto& [id, v] : std::initializer_list<std::pair<const char*, float>> {
             { "l1_delay_on", 1.0f }, { "l1_chorus_on", 1.0f }, { "l1_sat_type", 1.0f }, { "global_reverb_on", 1.0f },
             { "l1_arp_on", 1.0f }, { "global_seq_on", 1.0f }, { "global_seq_steps", 12.0f }, { "l2_on", 1.0f },
             { "l1_arp_step02", 1.0f }, { "l1_arp_step04", 3.0f }, { "global_seq_step03_transpose", 7.0f },
             { "global_seq_step05_snapshot", 1.0f }, { "l1_filter_fm_from", 2.0f }, { "l1_osc1_fm_from", 1.0f },
             { "l1_osc1_fm", 30.0f }, { "l1_env1_sustain", 70.0f }, { "l1_lfo1_rate", 3.0f } })
        o.set (id, v);
    auto wave = std::make_shared<WaveData>();
    wave->samples.resize (4 * waveFrameSize);
    for (std::size_t i = 0; i < wave->samples.size(); ++i)
        wave->samples[i] = static_cast<std::int16_t> ((i % waveFrameSize) < waveFrameSize / (2 + i / waveFrameSize) ? 22000 : -9000);
    CHECK (o.plugin->setWave (0, 0, wave, 2, "Wave"));
    o.set ("l1_osc1_position", 66.0f);
    CHECK (o.plugin->captureSnapshot (0));
    CHECK (o.plugin->addRoute (0, { ModSource::lfo1, ModDest::svfCutoff, ModSource::none }, 0, 30.0f));
    CHECK (o.plugin->addRoute (1, { ModSource::envelope3, ModDest::osc1Position, ModSource::none }, 0, 30.0f));
    CHECK (o.plugin->addRoute (2, { ModSource::lfo2, ModDest::osc2Width, ModSource::none }, 0, 30.0f));
    o.synthEditor().pretendShowing (true);
    for (const auto page : { ui::Page::sound, ui::Page::wave, ui::Page::motion, ui::Page::effects, ui::Page::layers })
    {
        o.show (page);
        o.refresh();
        playNote (o, 48, 30);
        o.refresh();
        picture (o, "full_" + pageName (page));
    }
    CHECK (knobFor (o, "l1_osc1_position").isVisible() == false);
    o.synthEditor().pretendShowing (false);
}

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1)
        pictureFolder = argv[1];
    return testing_::runAll();
}

// ---------------------------------------------------------------- Phases 22 and 23

TEST_CASE (f20_the_browser_searches_filters_stars_and_tags)
{
    Library o;
    CHECK (o.folder.createDirectory().wasOk());
    CHECK (o.folder.getChildFile ("Night drive.polypreset").replaceWithText (presets::toXmlText (defaultValues(), {})));
    CHECK (o.folder.getChildFile ("Old tape.xml").replaceWithText (presets::toXmlText (defaultValues(), {})));
    o.show (ui::Page::library);
    o.press ("library.refresh");
    auto* list = dynamic_cast<screen::PresetList*> (o.find ("library.list"));
    auto* search = dynamic_cast<juce::TextEditor*> (findDeep (o.view(), "library.search.editor"));
    auto* tags = dynamic_cast<juce::TextEditor*> (findDeep (o.view(), "library.tags.editor"));
    auto* tagFilter = dynamic_cast<juce::ComboBox*> (o.find ("library.tagfilter"));
    CHECK (search != nullptr && tags != nullptr && tagFilter != nullptr);
    CHECK (list->shownNames().size() == 14);

    // Init cannot be starred or tagged, and the buttons say why.
    CHECK (! o.button ("library.favorite").isEnabled());
    CHECK (o.button ("library.favorite").getTooltip() == "Load a factory sound or a preset from the folder first");
    CHECK (! o.button ("library.settags").isEnabled());
    CHECK (! tags->isEnabled());
    CHECK (! o.button ("library.clear").isEnabled());

    // Search: every word, in the name or a tag, ignoring capitals.
    search->setText ("OLD", false);
    o.refresh();
    CHECK (list->shownNames() == juce::StringArray ("Old tape"));
    CHECK (o.button ("library.clear").isEnabled());
    search->setText ("bass mono", false);                    // two words, both tags of one factory sound
    o.refresh();
    CHECK (list->shownNames() == juce::StringArray ("Rubber Kerb"));
    search->setText ("nothing like this", false);
    o.refresh();
    CHECK (list->shownNames().isEmpty());
    o.press ("library.clear");
    CHECK (search->getText().isEmpty() && list->shownNames().size() == 14);

    o.press ("library.source.factory");
    CHECK (list->shownNames().size() == 12);
    o.press ("library.source.mine");
    CHECK (list->shownNames() == juce::StringArray ({ "Night drive", "Old tape" }));

    // Load one, tag it and star it. Neither is an undo step, and the file is not touched.
    const auto file = o.folder.getChildFile ("Night drive.polypreset");
    const auto text = file.loadFileAsString();
    auto* names = findDeep (o.view(), "library.names");
    const auto clickEntry = [&] (int i, int total)
    {
        const auto c = ui::presetCell (i, total, names->getWidth(), list->getHeight() / ui::presetRowHeight);
        click (*names, { static_cast<float> (c.x + 40), static_cast<float> (c.y + 10) });
        o.refresh();
    };
    clickEntry (0, 2);
    CHECK (o.plugin->presetName() == "Night drive");
    const int steps = o.steps();
    CHECK (o.button ("library.favorite").isEnabled() && tags->isEnabled());
    tags->setText ("Dark, slow", false);
    o.refresh();
    CHECK (tags->getText() == "Dark, slow");                 // typing is not overwritten
    o.press ("library.settags");
    o.press ("library.favorite");
    CHECK (o.button ("library.favorite").getButtonText() == "Remove favorite");
    CHECK (o.steps() == steps);
    CHECK (file.loadFileAsString() == text);

    o.press ("library.source.favorites");
    CHECK (list->shownNames() == juce::StringArray ("Night drive"));
    o.press ("library.source.all");
    int darkId = 0;
    for (int i = 0; i < tagFilter->getNumItems(); ++i)
        if (tagFilter->getItemText (i) == "Dark")
            darkId = tagFilter->getItemId (i);
    CHECK (darkId > 1);
    tagFilter->setSelectedId (darkId, juce::sendNotificationSync);
    o.refresh();
    CHECK (list->shownNames() == juce::StringArray ("Night drive"));
    o.press ("library.clear");
    CHECK (tagFilter->getSelectedId() == 1 && list->shownNames().size() == 14);

    // Too many tags: a box says so, and the old tags stay.
    tags->setText ("1,2,3,4,5,6,7,8,9", false);
    o.press ("library.settags");
    CHECK (o.overlayShown());
    o.answer ("overlay.close");
    CHECK (library::readIndex (o.folder).index["Night drive.polypreset"].tags == juce::StringArray ({ "Dark", "slow" }));

    // A factory sound loads from the list as one step. It can be starred; its tags are fixed.
    o.press ("library.source.factory");
    clickEntry (0, 12);
    CHECK (o.plugin->presetName() == "Amber Tines");
    CHECK (o.button ("preset.name").getButtonText() == "Amber Tines");
    CHECK (o.steps() == steps + 1);
    CHECK (o.button ("library.favorite").isEnabled());
    CHECK (! o.button ("library.settags").isEnabled() && ! tags->isEnabled());
    CHECK (o.button ("library.settags").getTooltip() == "Factory sounds have fixed tags");
    CHECK (tags->getText() == "keys, bell, fm");
    o.press ("library.favorite");
    o.press ("library.source.favorites");
    CHECK (list->shownNames() == juce::StringArray ({ "Amber Tines", "Night drive" }));
    picture (o, "page_library_favorites");
    // Taking a star away while only favorites are shown takes the sound out of the list.
    o.press ("library.favorite");
    CHECK (list->shownNames() == juce::StringArray ("Night drive"));

    // A damaged library file: a message, no stars, buttons off, and the file stays.
    const auto index = o.folder.getChildFile (library::indexName);
    CHECK (index.replaceWithText ("broken"));
    o.press ("library.source.all");
    o.press ("library.refresh");
    CHECK (list->shownNames().size() == 14);
    CHECK (! o.button ("library.favorite").isEnabled());
    CHECK (o.button ("library.favorite").getTooltip() == "The library file cannot be used, so nothing can be changed");
    picture (o, "page_library_damaged_index");
    CHECK (index.loadFileAsString() == "broken");

    // It is damaged behind the page's back, then a star is pressed: a box, and no change.
    CHECK (index.deleteFile());
    o.press ("library.refresh");
    CHECK (o.button ("library.favorite").isEnabled());
    CHECK (index.replaceWithText ("broken again"));
    o.press ("library.favorite");
    CHECK (o.overlayShown());
    o.answer ("overlay.close");
    CHECK (index.loadFileAsString() == "broken again");
    CHECK (! o.button ("library.favorite").isEnabled());
}

TEST_CASE (f21_the_starter_buttons)
{
    Library o;
    o.show (ui::Page::library);
    const char* const kinds[] = { "pluck", "pad", "lead", "bass", "brass", "keys" };
    const char* const shown[] = { "Pluck starter", "Pad starter", "Lead starter", "Bass starter", "Brass starter", "Keys starter" };
    o.set ("l1_svf_res", 31.0f);
    for (int k = 0; k < 6; ++k)
    {
        const int before = o.steps();
        const auto sound = o.plugin->currentValues();
        o.press (std::string ("starter.") + kinds[k]);
        CHECK (o.plugin->presetName() == shown[k]);
        CHECK (o.button ("preset.name").getButtonText() == shown[k]);
        CHECK (o.steps() == before + 1);
        CHECK (! o.button ("library.favorite").isEnabled());
        const auto after = o.plugin->currentValues();
        o.press ("undo");
        CHECK (o.plugin->currentValues() == sound);
        o.press ("redo");
        CHECK (o.plugin->currentValues() == after);
    }
    CHECK (! o.folder.exists());                             // a starter writes no file
    picture (o, "page_library_starter");
}

// ---------------------------------------------------------------- Phase 24

namespace
{
    // One block of audio, with an optional three-byte MIDI message at its start.
    void block (SynthProcessor& p, int status = -1, int a = 0, int b = 0)
    {
        juce::AudioBuffer<float> audio (2, 256);
        juce::MidiBuffer midi;
        if (status >= 0)
        {
            const juce::uint8 d[3] { static_cast<juce::uint8> (status), static_cast<juce::uint8> (a),
                                     static_cast<juce::uint8> (b) };
            midi.addEvent (d, 3, 0);
        }
        p.processBlock (audio, midi);
    }

    template <typename Type>
    Type& part (Library& o, const std::string& key)
    {
        auto* found = dynamic_cast<Type*> (o.find (key));
        CHECK (found != nullptr);
        return *found;
    }

    juce::Point<float> centreInView (Library& o, juce::Component& c)
    {
        return o.view().getLocalPoint (&c, c.getLocalBounds().toFloat().getCentre());
    }
}

TEST_CASE (c01_the_pad_is_one_undo_step_for_both_axes)
{
    Library o;
    o.show (ui::Page::play);
    auto& pad = part<screen::XYPad> (o, "xy.pad");
    Counter x, y;
    o.param ("global_xy_x").addListener (&x);
    o.param ("global_xy_y").addListener (&y);
    const auto field = pad.field();
    const auto start = field.getCentre();

    const int before = o.steps();
    pad.mouseDown (mouse (pad, start, start));
    for (int i = 1; i <= 10; ++i)
        pad.mouseDrag (mouse (pad, start.translated (field.getWidth() * 0.025f * static_cast<float> (i),
                                                     -field.getHeight() * 0.05f * static_cast<float> (i)),
                              start, juce::ModifierKeys::leftButtonModifier, 1, true));
    pad.mouseUp (mouse (pad, field.getTopRight(), start, juce::ModifierKeys::leftButtonModifier, 1, true));
    CHECK (std::abs (o.value ("global_xy_x") - 50.0f) < 0.5f);
    CHECK (std::abs (o.value ("global_xy_y") - 100.0f) < 0.5f);
    CHECK (x.begins == 1 && x.ends == 1 && y.begins == 1 && y.ends == 1);
    CHECK (o.steps() == before + 1);
    CHECK (o.plugin->undoName() == "XY pad");
    const float dragged[2] { o.value ("global_xy_x"), o.value ("global_xy_y") };
    o.press ("undo");
    CHECK (o.value ("global_xy_x") == 0.0f && o.value ("global_xy_y") == 0.0f);
    o.press ("redo");
    CHECK (o.value ("global_xy_x") == dragged[0] && o.value ("global_xy_y") == dragged[1]);

    // A click that does not move changes nothing.
    x = {};
    y = {};
    click (pad, field.getBottomLeft());
    CHECK (x.begins == 0 && y.begins == 0);                   // read before steps(), which undoes and redoes
    CHECK (o.value ("global_xy_x") == dragged[0] && o.steps() == before + 1);
    x = {};
    y = {};

    // A double-click, as JUCE delivers it: down, up, down, double-click, up.
    const auto at = field.getBottomLeft();
    click (pad, at);
    pad.mouseDown (mouse (pad, at, at, juce::ModifierKeys::leftButtonModifier, 2));
    pad.mouseDoubleClick (mouse (pad, at, at, juce::ModifierKeys::leftButtonModifier, 2));
    pad.mouseUp (mouse (pad, at, at, juce::ModifierKeys::leftButtonModifier, 2));
    CHECK (o.value ("global_xy_x") == 0.0f && o.value ("global_xy_y") == 0.0f);
    CHECK (x.begins == 1 && x.ends == 1 && y.begins == 1 && y.ends == 1);
    CHECK (o.steps() == before + 2);
    CHECK (o.plugin->undoName() == "Centre XY pad");
    o.press ("undo");
    CHECK (o.value ("global_xy_x") == dragged[0] && o.value ("global_xy_y") == dragged[1]);

    // Keyboard: arrows move one axis, Home centres both.
    CHECK (pad.keyPressed (juce::KeyPress (juce::KeyPress::leftKey)));
    CHECK (o.value ("global_xy_x") < dragged[0] && o.value ("global_xy_y") == dragged[1]);
    CHECK (pad.keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (o.value ("global_xy_x") == 0.0f && o.value ("global_xy_y") == 0.0f);
    o.param ("global_xy_x").removeListener (&x);
    o.param ("global_xy_y").removeListener (&y);
}

TEST_CASE (c01_the_pad_says_when_it_does_nothing)
{
    Library o;
    o.show (ui::Page::play);
    auto& pad = part<screen::XYPad> (o, "xy.pad");
    auto& knobX = part<screen::ParameterControl> (o, "global_xy_x");
    auto& knobY = part<screen::ParameterControl> (o, "global_xy_y");
    CHECK (pad.stateText() == "No effect yet: no route uses Pad X or Pad Y");
    CHECK (knobX.getDescription() == "No effect: no route uses Pad X");
    CHECK (knobY.getDescription() == "No effect: no route uses Pad Y");
    CHECK (o.plugin->addRoute (0, { ModSource::padX, ModDest::ladderCutoff, ModSource::none }));
    o.set ("l1_route01_depth", 50.0f);
    CHECK (pad.stateText() == "Only Pad X is routed: up and down do nothing");
    CHECK (knobX.getDescription().isEmpty());
    CHECK (knobY.getDescription() == "No effect: no route uses Pad Y");
    CHECK (o.plugin->addRoute (1, { ModSource::lfo1, ModDest::pan, ModSource::padY }));
    o.set ("l1_route02_depth", 25.0f);
    CHECK (pad.stateText() == "Pad X and Pad Y are routed");
    CHECK (knobY.getDescription().isEmpty());
    // A route with no depth does nothing, and the pad says so.
    o.set ("l1_route01_depth", 0.0f);
    CHECK (pad.stateText() == "Only Pad Y is routed: left and right do nothing");
}

TEST_CASE (c04_cc_learn_on_the_screen)
{
    Library o;
    o.show (ui::Page::sound);
    auto& layer = *dynamic_cast<screen::LearnLayer*> (findDeep (o.view(), "learn.layer"));
    auto& cutoff = part<screen::ParameterControl> (o, "l1_ladder_cutoff");
    CHECK (! layer.isVisible());
    o.press ("midi.learn");
    CHECK (layer.isVisible());

    // The layer takes clicks only over controls: the page and layer buttons still work.
    const auto over = centreInView (o, cutoff).toInt();
    CHECK (layer.hitTest (over.x, over.y));
    for (const char* key : { "page.play", "layer2", "midi.learn", "undo" })
    {
        const auto button = centreInView (o, *o.find (key)).toInt();
        CHECK (! layer.hitTest (button.x, button.y));
    }

    // Picking a control arms it and changes nothing.
    const auto sound = o.plugin->currentValues();
    const int steps = o.steps();
    layer.pickAt (over);
    o.refresh();
    CHECK (o.plugin->learnTarget() == indexOf ("l1_ladder_cutoff"));
    CHECK (o.plugin->currentValues() == sound && o.steps() == steps);
    picture (o, "page_learn_waiting");

    block (*o.plugin, 0xB2, 74, 100);                         // channel 3
    o.refresh();
    CHECK (o.plugin->learnTarget() == -1);
    CHECK (! layer.isVisible());
    CHECK (o.plugin->controllerMappings().count == 1);
    CHECK (o.plugin->controllerReport() == "CC 74 on channel 3 now moves L1 Ladder Cutoff.");
    CHECK (o.plugin->currentValues() == sound && o.steps() == steps);        // that message only taught

    // On layer 2 the same knob stands for layer 2's cutoff, and learning the same
    // controller says what it replaced.
    o.synthEditor().showLayer (1);
    o.press ("midi.learn");
    layer.pickAt (centreInView (o, cutoff).toInt());
    CHECK (o.plugin->learnTarget() == indexOf ("l2_ladder_cutoff"));
    block (*o.plugin, 0xB2, 74, 5);
    o.refresh();
    CHECK (o.plugin->controllerMappings().count == 1);
    CHECK (o.plugin->controllerReport().contains ("It no longer moves "));
    o.synthEditor().showLayer (0);

    // Escape and the button cancel, and nothing is learned afterwards.
    o.press ("midi.learn");
    layer.pickAt (centreInView (o, cutoff).toInt());
    CHECK (o.view().keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (! layer.isVisible() && o.plugin->learnTarget() == -1);
    o.press ("midi.learn");
    layer.pickAt (centreInView (o, cutoff).toInt());
    o.press ("midi.learn");
    CHECK (! layer.isVisible() && o.plugin->learnTarget() == -1);
    block (*o.plugin, 0xB0, 20, 90);
    o.refresh();
    CHECK (o.plugin->controllerMappings().count == 1);

    // A route's depth can be learned too.
    CHECK (o.plugin->addRoute (0, { ModSource::lfo1, ModDest::pan, ModSource::none }));
    o.show (ui::Page::modulation);
    o.press ("midi.learn");
    auto* depth = findDeep (*o.row (0), "l1_route01_depth");
    CHECK (depth != nullptr);
    if (depth != nullptr)
    {
        layer.pickAt (centreInView (o, *depth).toInt());
        CHECK (o.plugin->learnTarget() == indexOf ("l1_route01_depth"));
    }

    // Closing the window leaves no learn waiting.
    o.close();
    CHECK (o.plugin->learnTarget() == -1);
}

TEST_CASE (c06_the_mapping_list_removes_and_clears)
{
    Library o;
    const char* const ids[] = { "l1_ladder_cutoff", "l1_ladder_res", "global_reverb_mix", "l2_level" };
    for (int i = 0; i < 4; ++i)
        o.plugin->addMapping ({ 1 + i, 20 + i, indexOf (ids[i]) });
    o.show (ui::Page::play);
    o.refresh();
    auto& list = part<screen::MappingList> (o, "midi.list");
    CHECK (list.rows() == 4);
    CHECK (list.rowText (1).startsWith ("CC 21, channel 2  moves  "));
    CHECK (o.plugin->addRoute (0, { ModSource::padX, ModDest::ladderCutoff, ModSource::none }));
    o.set ("l1_route01_depth", 40.0f);
    o.set ("global_xy_x", 35.0f);
    o.set ("global_xy_y", -20.0f);
    picture (o, "page_play_mapped");

    auto& content = list.contentForTests();
    click (content, list.removeArea (1).toFloat().getCentre());
    CHECK (list.rows() == 3);
    CHECK (o.plugin->controllerMappings().indexOfParameter (indexOf (ids[1])) == -1);
    click (content, { 20.0f, 10.0f });                        // not on a Remove button
    CHECK (list.rows() == 3);
    CHECK (list.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
    CHECK (list.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    CHECK (list.rows() == 2);
    o.press ("midi.clear");
    CHECK (list.rows() == 0 && o.plugin->controllerMappings().count == 0);
    CHECK (! o.button ("midi.clear").isEnabled());

    // 64 mappings: the list scrolls to every row.
    for (int i = 0; i < 64; ++i)
        o.plugin->addMapping ({ 1 + i / 16, 40 + i % 16, i });
    o.refresh();
    CHECK (list.rows() == 64);
    CHECK (content.getHeight() >= 64 * ui::mappingRowHeight);
    picture (o, "page_play_64_mappings");
}

TEST_CASE (c03_the_wheels_on_the_screen)
{
    Library o;
    o.synthEditor().pretendShowing (true);
    o.show (ui::Page::play);
    auto& bend = part<screen::Wheel> (o, "wheel.pitch");
    auto& mod = part<screen::Wheel> (o, "wheel.mod");
    const auto run = [&]
    {
        for (int i = 0; i < 20; ++i)
        {
            block (*o.plugin);
            o.refresh();
        }
    };
    run();
    const int steps = o.steps();
    const auto sound = o.plugin->currentValues();

    const juce::Point<float> top (bend.getWidth() * 0.5f, 0.0f);
    bend.mouseDown (mouse (bend, top, top));
    mod.mouseDown (mouse (mod, top, top));
    run();
    CHECK (bend.value() == 1.0f && mod.value() == 1.0f);
    bend.mouseUp (mouse (bend, top, top));                    // pitch springs back
    mod.mouseUp (mouse (mod, top, top));                      // mod stays
    run();
    CHECK (bend.value() == 0.0f && mod.value() == 1.0f);

    // Incoming MIDI shows on the wheels: the last one to move wins.
    block (*o.plugin, 0xB0, 1, 0);
    block (*o.plugin, 0xE0, 0, 0);
    run();
    CHECK (mod.value() == 0.0f && bend.value() == -1.0f);
    CHECK (mod.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
    run();
    CHECK (std::abs (mod.value() - 0.05f) < 0.01f);
    CHECK (o.steps() == steps && o.plugin->currentValues() == sound);
}

// ---------------------------------------------------------------- The Filters page
// G03 and G04 of docs/FILTERS_PAGE_PLAN.md.

namespace
{
    std::vector<ui::Item> secondCopies()
    {
        std::vector<ui::Item> copies;
        for (const auto& item : ui::screen().items)
            if (item.secondCopy)
                copies.push_back (item);
        return copies;
    }
    screen::ParameterControl& originalOf (Open& o, const ui::Item& copy)
    {
        return knobFor (o, copy.key.substr (6).c_str());         // after "quick."
    }
}

TEST_CASE (g03_both_copies_drive_one_setting_on_every_layer)
{
    Library o;
    const auto copies = secondCopies();
    CHECK (copies.size() == 45);
    int apart = 0, checked = 0;
    for (int layer = 0; layer < numLayers; ++layer)
    {
        o.synthEditor().showLayer (layer);
        for (const auto& copy : copies)
        {
            auto& first = originalOf (o, copy);
            auto& second = knobFor (o, copy.key.c_str());
            const int expected = ui::onLayer (copy.parameter, layer);
            apart += first.index == expected && second.index == expected && first.getTitle() == second.getTitle() ? 0 : 1;
            // A change made on the copy is the one the original shows, and the other way round.
            for (auto* from : { &second, &first })
            {
                auto& to = from == &second ? first : second;
                o.show (from == &second ? ui::Page::filters : ui::Page::sound);
                from->setAsGesture (from->parameter->getValue() < 0.5f ? 1.0 : 0.0);
                o.refresh();
                apart += to.parameter->getValue() == from->parameter->getValue() && to.valueText() == from->valueText() ? 0 : 1;
                ++checked;
            }
        }
    }
    o.synthEditor().showLayer (0);
    std::printf ("  %d changes through 45 pairs on 3 layers: %d differences\n", checked, apart);
    CHECK (checked == 270);
    CHECK (apart == 0);
}

TEST_CASE (tu15_the_tube_box_on_the_filters_page)
{
    Library o;
    o.press ("page.filters");
    o.refresh();
    int boxes = 0, outsideTheBox = 0;
    for (const auto& panel : ui::screen().panels)
        if (panel.title.rfind ("TUBE SATURATION", 0) == 0)
        {
            ++boxes;
            CHECK (panel.page == ui::Page::filters && panel.perLayer);
            const juce::Rectangle<int> box (panel.rect.x, panel.rect.y, panel.rect.w, panel.rect.h);
            for (const char* key : { "l1_tube_type", "l1_tube_saturation", "l1_tube_warmth", "l1_tube_colour", "preview.tube" })
                outsideTheBox += o.find (key) != nullptr && o.find (key)->isVisible() && box.contains (o.find (key)->getBounds()) ? 0 : 1;
        }
    CHECK (boxes == 1);
    CHECK (outsideTheBox == 0);

    // The list: Off and 20 voicings, each shown by name, each with its own description.
    auto& menu = knobFor (o, "l1_tube_type");
    CHECK (dynamic_cast<screen::Choice*> (&menu) != nullptr);
    CHECK (menu.parameter->details().choices.size() == 21);
    auto& saturation = knobFor (o, "l1_tube_saturation");
    auto& warmth = knobFor (o, "l1_tube_warmth");
    auto& colour = knobFor (o, "l1_tube_colour");
    for (auto* control : { &saturation, &warmth, &colour })
    {
        CHECK (dynamic_cast<screen::Bar*> (control) != nullptr);
        CHECK (control->getTooltip() == "No effect: the tube is off");
    }
    CHECK (! menu.getTooltip().contains ("No effect"));

    // On each layer, each control changes that layer's own setting and nothing else.
    int wrong = 0, changes = 0;
    for (int layer = 0; layer < numLayers; ++layer)
    {
        o.synthEditor().showLayer (layer);
        const std::string prefix = "l" + std::to_string (layer + 1) + "_tube_";
        const std::pair<screen::ParameterControl*, std::pair<const char*, float>> moves[] = {
            { &menu, { "type", 4.0f } }, { &saturation, { "saturation", 140.0f } },
            { &warmth, { "warmth", 35.0f } }, { &colour, { "colour", 25.0f } } };
        for (const auto& [control, move] : moves)
        {
            const auto before = o.plugin->currentValues();
            control->setValueAsGesture (move.second);
            o.refresh();
            const auto after = o.plugin->currentValues();
            const int target = indexOf (prefix + move.first);
            for (std::size_t i = 0; i < after.size(); ++i)
                if ((after[i] != before[i]) != (static_cast<int> (i) == target))
                    ++wrong;
            ++changes;
        }
        CHECK (menu.valueText() == "Tube ECC83");
        CHECK (saturation.valueText() == "140%");
        CHECK (colour.valueText() == "HI 25%");
        for (auto* control : { &saturation, &warmth, &colour })
            CHECK (! control->getTooltip().contains ("No effect"));
    }
    std::printf ("  %d changes on 3 layers: %d settings wrong\n", changes, wrong);
    CHECK (changes == 12);
    CHECK (wrong == 0);
    o.synthEditor().showLayer (0);

    // A bar is dragged sideways: its own width is the whole range, one drag is one step,
    // and it works the same at every window size. Dragging up or down does nothing.
    for (double scale : { 0.75, 1.0, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        const int steps = o.steps();                 // counted first: it undoes and redoes
        o.set ("l1_tube_warmth", 0.0f);
        o.refresh();
        auto& bar = *dynamic_cast<screen::Bar*> (&warmth);
        const float width = static_cast<float> (bar.barArea().getWidth());
        const juce::Point<float> start (10.0f, static_cast<float> (bar.barArea().getCentreY()));
        const auto sideways = [&] (float dx, float dy)
        {
            bar.mouseDown (mouse (bar, start, start));
            for (int i = 1; i <= 8; ++i)
                bar.mouseDrag (mouse (bar, start.translated (dx * i / 8.0f, dy * i / 8.0f), start,
                                      juce::ModifierKeys::leftButtonModifier, 1, true));
            bar.mouseUp (mouse (bar, start.translated (dx, dy), start, juce::ModifierKeys::leftButtonModifier, 1, true));
            o.refresh();
        };
        sideways (0.0f, -60.0f);
        CHECK (o.value ("l1_tube_warmth") == 0.0f);
        sideways (width * 0.5f, 0.0f);
        std::printf ("  %3.0f%%: half the bar's width moves warmth to %.1f%%\n", scale * 100.0, o.value ("l1_tube_warmth"));
        CHECK (std::abs (o.value ("l1_tube_warmth") - 50.0f) < 2.0f);
        CHECK (o.steps() == steps + 1);
    }
    o.plugin->setScreenScale (1.0);
    o.refresh();

    // Click a bar's value to type it; double-click beside the value for the default.
    auto& colourBar = *dynamic_cast<screen::Bar*> (&colour);
    click (colourBar, colourBar.valueArea().getCentre().toFloat());
    auto* box = typingBox (o.view());
    CHECK (box != nullptr && box->isVisible());
    if (box != nullptr)
    {
        box->setText ("LO 40", false);
        box->onReturnKey();
    }
    o.refresh();
    CHECK (std::abs (o.value ("l1_tube_colour") + 40.0f) < 0.001f);
    CHECK (colour.valueText() == "LO 40%");
    const juce::Point<float> beside (8.0f, static_cast<float> (colourBar.barArea().getCentreY()));
    colourBar.mouseDoubleClick (mouse (colourBar, beside, beside, juce::ModifierKeys::leftButtonModifier, 2));
    o.refresh();
    CHECK (o.value ("l1_tube_colour") == 0.0f);

    // The line of text and the picture follow the chosen voicing. The picture is the
    // stage's own output (ui_logic checks that against the engine's chain).
    auto& preview = *dynamic_cast<screen::Preview*> (o.find ("preview.tube"));
    const auto description = [&] { return o.synthEditor().readoutForTests ("tube.description"); };
    o.set ("l1_tube_type", 0.0f);
    o.refresh();
    CHECK (description() == "Off: the layer is not changed.");
    CHECK (preview.line() == preview.lineBehind() && preview.line().size() == 220);
    std::set<std::vector<float>> shapes;
    int wrongText = 0;
    for (int type = 1; type <= numTubeVoicings; ++type)
    {
        o.set ("l1_tube_type", static_cast<float> (type));
        o.refresh();
        wrongText += description() == juce::String (tubeVoicings[static_cast<std::size_t> (type - 1)].description) ? 0 : 1;
        shapes.insert (preview.line());
    }
    std::printf ("  20 voicings: %zu different pictures, %d wrong descriptions\n", shapes.size(), wrongText);
    CHECK (shapes.size() == 20);
    CHECK (wrongText == 0);

    // Pictures, set like the reference: ECC83, 100%, colour HI 25%.
    o.set ("l1_tube_type", 4.0f);
    o.set ("l1_tube_saturation", 100.0f);
    o.set ("l1_tube_warmth", 30.0f);
    o.set ("l1_tube_colour", 25.0f);
    for (double scale : { 0.75, 1.0, 1.5, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        o.refresh();
        picture (o, "page_filters_tube_" + std::to_string (juce::roundToInt (scale * 100.0)));
    }
    o.plugin->setScreenScale (1.0);
}

// ---------------------------------------------------------------- Phase 25: the randomizer
// RZ08 to RZ10 of docs/PHASE_25_PLAN.md.

TEST_CASE (rz08_one_press_is_one_undo_step_the_host_can_follow)
{
    for (double amount : { 0.001, 0.1, 0.5 })
    {
        Library o;
        CHECK (o.plugin->loadStarter (factory::Kind::pad));
        o.set ("global_output_level", -7.0f);                    // a project setting
        o.plugin->setRandomizeAmount (amount);
        o.refresh();
        const auto before = o.plugin->currentValues();
        const auto routes = o.plugin->routeTable();
        const auto expected = ui::randomize (before, routes, amount, 77);
        CHECK (! expected.empty());
        CHECK (! o.plugin->presetModified());
        const int stepsBefore = o.steps();

        std::vector<Counter> counters (before.size());
        for (std::size_t i = 0; i < before.size(); ++i)
            o.plugin->parameter (static_cast<int> (i)).addListener (&counters[i]);
        CHECK (o.plugin->randomizeSound (77));
        for (std::size_t i = 0; i < before.size(); ++i)
            o.plugin->parameter (static_cast<int> (i)).removeListener (&counters[i]);

        const auto after = o.plugin->currentValues();
        auto predicted = before;
        for (const auto& [index, value] : expected)
            predicted[static_cast<std::size_t> (index)] = value;
        CHECK (after == predicted);
        int wrongGestures = 0, tooFar = 0, project = 0;
        for (std::size_t i = 0; i < before.size(); ++i)
        {
            const auto& info = params::table()[i];
            const bool moved = after[i] != before[i];
            wrongGestures += moved ? (counters[i].begins == 1 && counters[i].ends == 1 && counters[i].values >= 1 ? 0 : 1)
                                   : (counters[i].begins + counters[i].ends + counters[i].values == 0 ? 0 : 1);
            tooFar += std::abs (static_cast<double> (params::toNormalised (info, after[i]))
                                - static_cast<double> (params::toNormalised (info, before[i]))) <= amount ? 0 : 1;
            project += moved && ! params::isInPreset (info) ? 1 : 0;
        }
        CHECK (wrongGestures == 0);
        CHECK (tooFar == 0);
        CHECK (project == 0);
        CHECK (o.plugin->routeTable() == routes);
        CHECK (std::abs (o.value ("global_output_level") + 7.0f) < 0.001f);
        CHECK (o.plugin->presetModified());
        CHECK (o.steps() == stepsBefore + 1);
        CHECK (o.plugin->currentValues() == after);              // steps() undid and redid them all
        CHECK (o.plugin->undo());
        CHECK (o.plugin->currentValues() == before);
        CHECK (! o.plugin->presetModified());
        CHECK (o.plugin->redo());
        CHECK (o.plugin->currentValues() == after);
        std::printf ("  at %4.1f%%: %zu settings changed; %d with the wrong host gestures\n", 100.0 * amount, expected.size(),
                     wrongGestures);
    }
    // Not in the middle of a drag.
    Library o;
    o.plugin->beginEdit (indexOf ("l1_svf_cutoff"));
    const auto held = o.plugin->currentValues();
    CHECK (! o.plugin->randomizeSound (5));
    CHECK (o.plugin->currentValues() == held);
    o.plugin->endEdit (indexOf ("l1_svf_cutoff"));
    CHECK (o.plugin->randomizeSound (5));
}

TEST_CASE (rz09_presses_while_notes_are_held)
{
    double stepWithout = 0.0, stepWith = 0.0, highest = 0.0;
    bool finite = true;
    int presses = 0;
    // For each press: the largest step in the 3 blocks (32 ms) from the press, against the
    // larger of the largest steps in the 8 blocks before it and 8 blocks well after it.
    std::vector<double> atPress;
    for (const auto& recipe : factory::sounds())
        for (const bool pressing : { false, true })
        {
            Library o;
            CHECK (o.plugin->loadFactory (recipe.id));
            o.plugin->setRandomizeAmount (0.5);
            juce::AudioBuffer<float> audio (2, 512);
            float last[2] = { 0.0f, 0.0f };
            std::vector<double> perBlock;
            std::vector<int> pressedAt;
            for (int blockNumber = 0; blockNumber < 400; ++blockNumber)
            {
                juce::MidiBuffer midi;
                if (blockNumber % 100 == 0)
                    for (int note : { 48, 55, 64 })
                        midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
                if (pressing && blockNumber % 37 == 20)
                {
                    CHECK (o.plugin->randomizeSound (static_cast<std::uint32_t> (blockNumber)));
                    ++presses;
                    pressedAt.push_back (blockNumber);
                }
                o.plugin->processBlock (audio, midi);
                perBlock.push_back (0.0);
                for (int c = 0; c < 2; ++c)
                    for (int n = 0; n < audio.getNumSamples(); ++n)
                    {
                        const float v = audio.getSample (c, n);
                        finite = finite && std::isfinite (v);
                        auto& largest = pressing ? stepWith : stepWithout;
                        largest = std::max (largest, std::abs (static_cast<double> (v - last[c])));
                        perBlock.back() = std::max (perBlock.back(), std::abs (static_cast<double> (v - last[c])));
                        highest = std::max (highest, std::abs (static_cast<double> (v)));
                        last[c] = v;
                    }
            }
            const auto largestIn = [&] (int from, int count)
            {
                double m = 0.0;
                for (int b = std::max (0, from); b < std::min (400, from + count); ++b)
                    m = std::max (m, perBlock[static_cast<std::size_t> (b)]);
                return m;
            };
            for (int at : pressedAt)
            {
                const double steady = std::max (largestIn (at - 8, 8), largestIn (at + 24, 8));
                if (steady > 1.0e-4)
                    atPress.push_back (largestIn (at, 3) / steady);
            }
        }
    std::sort (atPress.begin(), atPress.end());
    if (! atPress.empty())
        std::printf ("  %zu presses judged: the step at the press against the steady steps around it: %.2f times in the middle case, "
                     "%.2f in 9 of 10, %.2f at most; %d above 1.5 times\n", atPress.size(), atPress[atPress.size() / 2],
                     atPress[atPress.size() * 9 / 10], atPress.back(),
                     static_cast<int> (std::count_if (atPress.begin(), atPress.end(), [] (double r) { return r > 1.5; })));
    std::printf ("  %d presses at 50%% with notes held: highest sample %.2f dBFS; largest step %.3f, %.3f without presses\n",
                 presses, 20.0 * std::log10 (highest), stepWith, stepWithout);
    CHECK (presses == 12 * 11);
    CHECK (finite);
    // The peak is reported only since 1.3: no limiter follows the multiband (D067).
}

TEST_CASE (rz10_the_button_and_slider_on_the_library_page)
{
    Library o;
    o.press ("page.library");
    o.refresh();
    auto& slider = *dynamic_cast<screen::AmountSlider*> (o.find ("random.amount"));
    auto& button = o.button ("random.go");
    CHECK (slider.isVisible() && button.isVisible());
    CHECK (slider.valueText() == "10.0%");

    // The slider is not a parameter: it changes no sound and makes no undo step.
    for (double scale : { 0.75, 1.0, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        o.refresh();
        const auto values = o.plugin->currentValues();
        const bool couldUndo = o.plugin->canUndo();
        const float width = static_cast<float> (slider.barArea().getWidth());
        const juce::Point<float> start (static_cast<float> (slider.barArea().getX()) + 10.0f,
                                        static_cast<float> (slider.barArea().getCentreY()));
        const auto sideways = [&] (float dx)
        {
            slider.mouseDown (mouse (slider, start, start));
            for (int i = 1; i <= 8; ++i)
                slider.mouseDrag (mouse (slider, start.translated (dx * i / 8.0f, 0.0f), start,
                                         juce::ModifierKeys::leftButtonModifier, 1, true));
            slider.mouseUp (mouse (slider, start.translated (dx, 0.0f), start, juce::ModifierKeys::leftButtonModifier, 1, true));
        };
        sideways (-4.0f * width);
        CHECK (o.plugin->randomizeAmount() == 0.001);
        CHECK (slider.valueText() == "0.1%");
        sideways (0.5f * width);
        const double middle = ui::randomPositionOf (o.plugin->randomizeAmount());
        std::printf ("  %3.0f%%: half the bar's width moves the slider %.3f of its travel\n", scale * 100.0, middle);
        CHECK (std::abs (middle - 0.5) < 0.02);
        sideways (4.0f * width);
        CHECK (o.plugin->randomizeAmount() == 0.5);
        CHECK (slider.valueText() == "50.0%");
        CHECK (o.plugin->currentValues() == values);
        CHECK (o.plugin->canUndo() == couldUndo);

        // Click the number to type one.
        click (slider, slider.valueArea().getCentre().toFloat());
        CHECK (slider.typingBox().isVisible());
        slider.typingBox().setText ("2.5", false);
        slider.typingBox().onReturnKey();
        CHECK (std::abs (o.plugin->randomizeAmount() - 0.025) < 1.0e-12);
        CHECK (! slider.typingBox().isVisible());
        click (slider, slider.valueArea().getCentre().toFloat());
        slider.typingBox().setText ("90", false);
        slider.typingBox().onReturnKey();
        CHECK (o.plugin->randomizeAmount() == 0.5);
        slider.mouseDoubleClick (mouse (slider, start, start, juce::ModifierKeys::leftButtonModifier, 2));
        CHECK (o.plugin->randomizeAmount() == 0.1);
    }
    o.plugin->setScreenScale (1.0);
    o.refresh();

    // One press of the button: one undo step, using the slider's amount.
    CHECK (o.plugin->loadStarter (factory::Kind::lead));
    o.plugin->setRandomizeAmount (0.001);
    o.refresh();
    const auto before = o.plugin->currentValues();
    const int steps = o.steps();
    o.press ("random.go");
    const auto after = o.plugin->currentValues();
    int moved = 0, tooFar = 0;
    for (std::size_t i = 0; i < after.size(); ++i)
    {
        const auto& info = params::table()[i];
        moved += after[i] != before[i] ? 1 : 0;
        tooFar += std::abs (static_cast<double> (params::toNormalised (info, after[i]))
                            - static_cast<double> (params::toNormalised (info, before[i]))) <= 0.001 ? 0 : 1;
    }
    CHECK (moved > 0);
    CHECK (tooFar == 0);
    CHECK (o.steps() == steps + 1);

    o.plugin->setRandomizeAmount (0.125);
    o.refresh();
    for (double scale : { 0.75, 1.0, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        o.refresh();
        picture (o, "page_library_randomizer_" + std::to_string (juce::roundToInt (scale * 100.0)));
    }
    o.plugin->setScreenScale (1.0);
}

TEST_CASE (g04_the_filters_page_in_use)
{
    Library o;
    o.press ("page.filters");
    CHECK (o.synthEditor().currentPage() == ui::Page::filters);
    o.refresh();

    // One drag on the new page: one undo step, and only that setting moves.
    auto& cutoff = knobFor (o, "quick.l1_svf_cutoff");
    const auto before = o.plugin->currentValues();
    drag (cutoff, -60.0f);
    o.refresh();
    const auto after = o.plugin->currentValues();
    int moved = 0;
    for (std::size_t i = 0; i < after.size(); ++i)
        moved += after[i] != before[i] ? 1 : 0;
    CHECK (moved == 1 && o.value ("l1_svf_cutoff") < 20000.0f);
    CHECK (o.steps() == 1);
    CHECK (o.plugin->undo() && o.plugin->currentValues() == before);

    // A control with no effect says the same on both copies.
    auto& fm = knobFor (o, "quick.l1_svf_fm");
    CHECK (fm.getTooltip().contains ("choose a filter FM source"));
    CHECK (fm.getTooltip() == originalOf (o, fm.item).getTooltip());
    o.set ("l1_filter_fm_from", 1.0f);
    o.refresh();
    CHECK (! fm.getTooltip().contains ("No effect"));

    // Layer buttons move the new page's controls too; reverb stays global.
    o.press ("layer2");
    CHECK (cutoff.index == indexOf ("l2_svf_cutoff"));
    CHECK (knobFor (o, "quick.global_reverb_mix").index == indexOf ("global_reverb_mix"));
    o.press ("layer1");

    // Cables: a source dragged onto a cutoff here makes a route.
    o.refresh();
    auto& cables = cableLayer (o);
    dragChip (o, "chip.lfo2", cutoff.getBounds().getCentre());
    o.refresh();
    CHECK (o.plugin->routeCount() == 1);
    CHECK ((o.plugin->route (0) == RouteIdentity { ModSource::lfo2, ModDest::svfCutoff, ModSource::none }));
    CHECK (cables.shownCables().size() == 1);
    CHECK (! cables.shownCables().empty()
           && cutoff.getBounds().toFloat().expanded (2.0f).contains (cables.shownCables().front().to));

    // CC learn: a control on this page can be picked.
    auto& layer = *dynamic_cast<screen::LearnLayer*> (findDeep (o.view(), "learn.layer"));
    o.press ("midi.learn");
    layer.pickAt (centreInView (o, knobFor (o, "quick.l1_ladder_res")).toInt());
    CHECK (o.plugin->learnTarget() == indexOf ("l1_ladder_res"));
    block (*o.plugin, 0xB0, 71, 100);
    o.refresh();
    CHECK (o.plugin->controllerMappings().count == 1);
    CHECK (o.plugin->controllerReport() == "CC 71 on channel 1 now moves L1 Ladder Resonance.");

    // Pictures: the page as used, and at the smallest and largest sizes.
    playNote (o, 60);
    o.refresh();
    picture (o, "page_filters_used");
    for (double scale : { 0.75, 2.0 })
    {
        o.plugin->setScreenScale (scale);
        o.refresh();
        picture (o, "page_filters_" + std::to_string (juce::roundToInt (scale * 100.0)));
    }
    o.plugin->setScreenScale (1.0);
}

// ---------------------------------------------------------------- Export favorites (1.3)

TEST_CASE (f20e_export_favorites_from_the_library_page)
{
    Library o;
    CHECK (o.folder.createDirectory().wasOk());
    CHECK (o.folder.getChildFile ("Night drive.polypreset").replaceWithText (presets::toXmlText (defaultValues(), {})));
    o.show (ui::Page::library);
    CHECK (o.button ("library.export").isEnabled());

    // No favorites: the page says so and no file window opens.
    o.press ("library.export");
    auto* overlay = dynamic_cast<screen::Overlay*> (o.overlay());
    CHECK (overlay != nullptr && o.overlayShown() && overlay->titleShown() == "No favorites");
    o.answer ("overlay.close");

    CHECK (library::changeMark (o.folder, "Night drive.polypreset", [] (library::Mark& m) { m.favorite = true; }).isEmpty());
    const auto out = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("polysynth-export-test", {});
    CHECK (out.createDirectory().wasOk());
    CHECK (out.getChildFile ("Night drive.polypreset").replaceWithText ("keep"));
    o.synthEditor().exportFolderChosen (out);
    CHECK (o.overlayShown() && overlay->titleShown() == "Favorites exported");
    CHECK (overlay->reportShown().contains ("Night drive (2).polypreset"));
    CHECK (out.getChildFile ("Night drive.polypreset").loadFileAsString() == "keep");
    CHECK (out.getChildFile ("Night drive (2).polypreset").loadFileAsString()
           == o.folder.getChildFile ("Night drive.polypreset").loadFileAsString());
    o.answer ("overlay.close");

    // The preset folder itself is refused.
    o.synthEditor().exportFolderChosen (o.folder);
    CHECK (o.overlayShown() && overlay->titleShown() == "Nothing exported");
    o.answer ("overlay.close");
    CHECK (o.folder.getNumberOfChildFiles (juce::File::findFiles) == 2);   // the preset and the library file
    out.deleteRecursively();
}
