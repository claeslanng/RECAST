#pragma once
#include "PluginProcessor.h"
#include "ui/Knob.h"
#include "ui/LookAndFeel.h"
#include "ui/PartialMap.h"
#include "ui/BalanceView.h"
#include "ui/SampleSlot.h"
#include "ui/AboutPage.h"

namespace recast
{
/** All controls, laid out at a fixed design size (designW x designH) and scaled as a whole, so
    the UI stays sharp and proportional at any window size and Windows display scaling. */
class EditorContent : public juce::Component
{
public:
    static constexpr int designW = 1280, designH = 760;

    explicit EditorContent (RecastProcessor&);
    ~EditorContent() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void showAbout() { about.show(); }
    void applySkinColours();                 // keyboard colours + cached images
    std::function<void()> onSkinChanged;     // set by the editor (updates the look-and-feel)

    // Track user interaction so undo only records changes the user made (not automation).
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    struct Group { juce::String title; juce::Rectangle<int> area; };
    ui::Knob* knob (const char* id, const juce::String& title, juce::OwnedArray<ui::Knob>& into, int maxDial = 46);
    void showPresetMenu();
    void showSkinMenu();
    void setFocus (int slot);

    RecastProcessor& proc;
    ui::SampleSlot slotA, slotB;
    ui::PartialMap map;
    ui::BalanceView balance;
    juce::TextButton freezeBtn { "FREEZE" }, loopBtn { "LOOP" };
    juce::TextButton presetBtn, prevPresetBtn, nextPresetBtn, undoBtn, redoBtn, swapBtn;
    juce::TextButton focusA { "A" }, focusB { "B" };
    juce::TextButton findLoopBtn { "FIND" }, snapBtn { "SNAP" };
    juce::TextButton polyBtn { "POLY" }, monoBtn { "MONO" };
    juce::TextButton skinBtn;
    std::unique_ptr<juce::FileChooser> presetChooser;
    juce::ToggleButton formantKeepBtn { "Formant preserve" }, noisePitchBtn { "Noise follows pitch" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAtt, loopAtt, keepAtt, noiseAtt, snapAtt;
    juce::OwnedArray<ui::Knob> reshape, playback, tone, amp, global;
    juce::MidiKeyboardComponent keyboard;
    ui::Hotspot logoHotspot, infoHotspot;
    ui::AboutPage about;

    juce::Rectangle<int> header, mapPanel, balPanel, reshapePanel, infoBox, footer, modeArea, loopTools;
    std::vector<Group> groups;
    juce::String info, status;
    int focus = 0;
    bool mouseIsDown = false;
    juce::uint32 lastInteraction = 0;
};

class RecastEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
public:
    explicit RecastEditor (RecastProcessor&);
    ~RecastEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void showAbout() { content.showAbout(); }   // also used by the screenshot tool

private:
    void timerCallback() override;

    RecastProcessor& proc;
    ui::LookAndFeel laf;
    EditorContent content;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecastEditor)
};
}
