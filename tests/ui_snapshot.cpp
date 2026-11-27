// recast_snapshot <sampleA> [sampleB] <out.png> [scale]
// Opens the real editor offscreen with samples loaded and a few notes held, then saves a PNG.
#include "plugin/PluginProcessor.h"
#include "plugin/PluginEditor.h"
#include <iostream>

using namespace juce;

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::cerr << "usage: recast_snapshot <sampleA> [sampleB] <out.png> [scale]\n"; return 1; }
    const auto cwd = File::getCurrentWorkingDirectory();
    StringArray args;
    for (int i = 1; i < argc; ++i) args.add (String::fromUTF8 (argv[i]));
    float scale = 1.0f;
    const bool showAbout = args.contains ("--about");
    args.removeString ("--about");
    int skin = -1;
    if (const int si = args.indexOf ("--skin"); si >= 0 && si + 1 < args.size())
    {
        skin = args[si + 1].getIntValue();
        args.removeRange (si, 2);
    }
    const bool mono = args.contains ("--mono");
    args.removeString ("--mono");
    if (args[args.size() - 1].containsOnly ("0123456789.")) { scale = args[args.size() - 1].getFloatValue(); args.remove (args.size() - 1); }
    const File out = cwd.getChildFile (args[args.size() - 1]);
    args.remove (args.size() - 1);

    recast::RecastProcessor proc;
    proc.setPlayConfigDetails (0, 2, 48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    for (int s = 0; s < args.size(); ++s) proc.loadSample (s, cwd.getChildFile (args[s]));
    const auto t0 = Time::getMillisecondCounter();
    while ((proc.isLoading (0) || proc.isLoading (1)) && Time::getMillisecondCounter() - t0 < 30000) Thread::sleep (20);

    // Some settings so overlays show: loop on, morph 38 %.
    auto set = [&] (const char* id, float v) { auto* p = proc.state.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    set (recast::param::loop, 1.0f);
    set (recast::param::morph, 0.38f);

    // Hold a chord for ~0.6 s so playheads and the balance view are live.
    AudioBuffer<float> buf (2, 512);
    for (int b = 0; b < 56; ++b)
    {
        MidiBuffer midi;
        if (b == 0) for (int n : { 0, 4, 7, 12 }) midi.addEvent (MidiMessage::noteOn (1, 57 + n + (n == 12 ? 0 : 0), 0.8f), 0);
        if (b == 0) midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);
        buf.clear();
        const auto t0b = Time::getHighResolutionTicks();
        proc.processBlock (buf, midi);
        const double ms = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0b) * 1000.0;
        if (b % 8 == 0 || b < 4) std::cout << "  block " << b << ": " << String (ms, 2) << " ms (budget 10.67)" << std::endl;
    }
    std::cout << "  processor cpuLoad = " << proc.cpuLoad.load() << std::endl;
    proc.keyboardState.noteOn (1, 60, 0.8f);
    proc.keyboardState.noteOn (1, 64, 0.8f);
    proc.keyboardState.noteOn (1, 67, 0.8f);

    recast::ui::Skins::loadSaved();
    if (skin >= 0) recast::ui::Skins::apply (skin, false);   // screenshot only: don't change the saved choice
    if (mono) proc.state.getParameter (recast::param::voiceMode)->setValueNotifyingHost (1.0f);
    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    ed->setSize (roundToInt (recast::EditorContent::designW * 0.92f), roundToInt (recast::EditorContent::designH * 0.92f));
    if (showAbout) if (auto* se = dynamic_cast<recast::RecastEditor*> (ed.get())) se->showAbout();
    for (int i = 0; i < 12; ++i)   // let the timers run (refresh, smoothing)
    {
        MessageManager::getInstance()->runDispatchLoopUntil (40);
    }
    const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, scale);
    out.deleteFile();
    FileOutputStream os (out);
    PNGImageFormat png;
    const bool ok = png.writeImageToStream (img, os);
    std::cout << (ok ? "wrote " : "FAILED ") << out.getFullPathName() << " (" << img.getWidth() << "x" << img.getHeight() << ")\n";
    ed.reset();
    return ok ? 0 : 1;
}
