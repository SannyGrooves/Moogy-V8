#pragma once
// The screen (D029, D038, PHASE_3_PLAN.md section 4): a header and seven pages. What goes
// where is data in uilogic/Layout.cpp. The graphs are static views of the settings; the
// orange marks, bars and readouts are live (PHASE_4_PLAN.md) and move only while the
// window can be seen. The screen looks again at most 30 times a second.
//
// HOW TO CHANGE: colours and controls are in ScreenWidgets.h and LiveWidgets.h (lists,
// wave editor, meters, cables); the route rows are in ModulationPage.cpp; the preset list and the in-window box are in LibraryPage.cpp;
// positions are in uilogic/Layout.cpp.
#include "PluginProcessor.h"

#include "ui/Layout.h"

#include <memory>
#include <string>

class ScreenView;

class SynthEditor final : public juce::AudioProcessorEditor,
                          private juce::Timer
{
public:
    explicit SynthEditor (SynthProcessor&);
    ~SynthEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Reads the processor again now. The timer does this; tests call it directly.
    void refreshNow();
    juce::Component& viewForTests() noexcept;
    // The text of a readout as it would be drawn now. Empty for an unknown key.
    juce::String readoutForTests (const std::string& key) const;

    void showPage (ui::Page);
    ui::Page currentPage() const noexcept;
    // The layer (0 to 2) the per-layer pages show.
    void showLayer (int);
    int editedLayer() const noexcept;
    // What happens once a file has been picked in the file window.
    void loadFileChosen (const juce::File&);
    void importFileChosen (const juce::File&);
    void exportFolderChosen (const juce::File&);          // Export favorites
    void waveFileChosen (int oscillator, const juce::File&);
    // Tests have no window: this makes the editor behave as if it could be seen.
    void pretendShowing (bool shouldPretend) noexcept   { showingForTests = shouldPretend; }

private:
    void timerCallback() override                { refreshNow(); }
    void applyScale (double requested);

    SynthProcessor& synth;
    std::unique_ptr<juce::LookAndFeel_V4> look;
    std::unique_ptr<ScreenView> view;
    std::unique_ptr<juce::TooltipWindow> tooltips;
    juce::ComponentBoundsConstrainer limits;
    double scaleFromSession = 1.0;
    bool settingSize = false, showingForTests = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SynthEditor)
};
