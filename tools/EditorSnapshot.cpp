// EditorSnapshot out.png [track.wav seconds follow]   Draws the plugin's window to a PNG without opening one.
#include "../Source/plugin/PluginEditor.h"
#include <iostream>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; SedimentProcessor p; p.pretendStandalone = argc > 2;
    p.prepareToPlay (48000, 512);
    if (argc > 4) p.apvts.getParameter ("timing")->setValueNotifyingHost (1.0f);
    if (argc > 2) { const auto problem = p.openTrack (juce::File (argv[2])); if (problem.isNotEmpty()) { std::cout << problem << "\n"; return 1; } }
    if (argc > 3)
    {
        const auto at = (std::int64_t) (juce::String (argv[3]).getDoubleValue() * 48000); p.jumpTo (std::max<std::int64_t> (0, at - 48000)); p.setPlaying (true);
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; for (int i = 0; i < 48000 + 3072; i += 512) p.processBlock (b, m);
    }
    SedimentEditor e (p); e.setSize (SedimentEditor::width, SedimentEditor::height);
    e.refresh();
    const auto t = juce::Time::getMillisecondCounterHiRes(); auto image = e.createComponentSnapshot (e.getLocalBounds(), true, 1.0f); const auto first = juce::Time::getMillisecondCounterHiRes() - t;
    e.refresh(); const auto t2 = juce::Time::getMillisecondCounterHiRes(); image = e.createComponentSnapshot (e.getLocalBounds(), true, 1.0f);
    std::cout << "first frame " << first << " ms, next " << juce::Time::getMillisecondCounterHiRes() - t2 << " ms\n";
    juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "sediment.png")); out.deleteFile(); juce::FileOutputStream s (out); return juce::PNGImageFormat().writeImageToStream (image, s) ? 0 : 1;
}
