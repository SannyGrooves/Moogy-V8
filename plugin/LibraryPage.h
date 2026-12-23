#pragma once
// The Library page's own parts (docs/PHASE_3_PLAN.md section 4), and the in-window
// confirmation box. No separate system boxes are used apart from the file window.
#include "ScreenWidgets.h"
#include "ui/RouteText.h"

#include <array>

namespace screen
{
// Preset names in four columns, read down then across. A click loads a name. With the
// keyboard: arrows move the highlight and Return loads it. Screen readers get one list
// with the highlighted name, not a separate item for each preset.
class PresetList final : public juce::Component
{
public:
    explicit PresetList (const ui::Item&);
    ~PresetList() override;

    const ui::Item item;
    std::function<void (const juce::String&)> onChoose;

    // One flag for each name: bit 0 a star, bit 1 a factory sound. `notes` is the faint
    // text at the right of a name.
    void setEntries (const juce::StringArray& names, std::vector<int> flags, const juce::StringArray& notes);
    void setCurrent (const juce::String& name);
    const juce::StringArray& shownNames() const noexcept  { return names; }
    void resized() override;

private:
    class Names;
    juce::StringArray names, notes;
    std::vector<int> flags;
    juce::String current;
    juce::Viewport scroller;
    std::unique_ptr<Names> content;
};

// A box to type in: the name to save under, the search words or the tags.
class NameBox final : public juce::Component
{
public:
    explicit NameBox (const ui::Item&);

    const ui::Item item;
    juce::TextEditor editor;
    void resized() override                               { editor.setBounds (getLocalBounds()); }
};

// A box over the whole page, inside the plug-in window: a question or a report.
class Overlay final : public juce::Component
{
public:
    Overlay();

    struct Choice
    {
        juce::String id, label;
        std::function<void()> action;                     // may be empty
    };
    // Shows the box with up to four buttons. The last one is what Escape does. A `report`
    // is shown below the message in a box that scrolls.
    void show (const juce::String& title, const juce::String& message, std::vector<Choice> choices,
               const juce::String& report = {});
    bool dismiss();                                       // Escape: false if nothing was shown
    std::function<void()> onShownOrHidden;
    void visibilityChanged() override                     { if (onShownOrHidden != nullptr) onShownOrHidden(); }

    juce::String titleShown() const                       { return heading; }
    juce::String reportShown() const                      { return reportBox.getText(); }

    void paint (juce::Graphics&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void choose (int index);
    juce::Rectangle<int> box() const;

    juce::String heading, text;
    std::vector<Choice> current;
    std::array<juce::TextButton, 4> buttons;
    juce::TextEditor reportBox;
};
} // namespace screen
