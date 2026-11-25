#pragma once
#include "PluginProcessor.h"
#include "ui/Knob.h"
#include "ui/LookAndFeel.h"
#include "ui/PartialMap.h"
#include "ui/BalanceView.h"
#include "ui/SampleSlot.h"
#include "ui/AboutPage.h"

namespace spectra
{
/** All controls, laid out at a fixed design size (designW x designH) and scaled as a whole, so
    the UI stays sharp and proportional at any window size and Windows display scaling. */
class EditorContent : public juce::Component
{
public:
    static constexpr int designW = 1200, designH = 760;

    explicit EditorContent (SpectraProcessor&);
    ~EditorContent() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();
    void showAbout() { about.show(); }

private:
    struct Group { juce::String title; juce::Rectangle<int> area; };
    ui::Knob* knob (const char* id, const juce::String& title, juce::OwnedArray<ui::Knob>& into);

    SpectraProcessor& proc;
    ui::SampleSlot slotA, slotB;
    ui::PartialMap map;
    ui::BalanceView balance;
    juce::TextButton freezeBtn { "FREEZE" }, loopBtn { "LOOP" };
    juce::TextButton presetBtn, prevPresetBtn, nextPresetBtn;
    std::unique_ptr<juce::FileChooser> presetChooser;
    void showPresetMenu();
    juce::ToggleButton formantKeepBtn { "Formant preserve" }, noisePitchBtn { "Noise follows pitch" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> freezeAtt, loopAtt, keepAtt, noiseAtt;
    juce::OwnedArray<ui::Knob> reshape, playback, tone, amp, global;
    juce::MidiKeyboardComponent keyboard;
    ui::Hotspot logoHotspot, infoHotspot;
    ui::AboutPage about;

    juce::Rectangle<int> header, mapPanel, balPanel, reshapePanel, infoBox, footer;
    std::vector<Group> groups;
    juce::String info, status;
};

class SpectraEditor : public juce::AudioProcessorEditor,
                      private juce::Timer
{
public:
    explicit SpectraEditor (SpectraProcessor&);
    ~SpectraEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void showAbout() { content.showAbout(); }   // also used by the screenshot tool

private:
    void timerCallback() override;

    SpectraProcessor& proc;
    ui::LookAndFeel laf;
    EditorContent content;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectraEditor)
};
}
