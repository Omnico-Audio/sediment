#pragma once
#include "PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace look
{
const juce::Colour bg (0xffe4e7e3), ink (0xff141615), ink2 (0xff3a3e3b), mute (0xff575c58), line (0xffa3a9a4), track (0xffc9cec9), silt (0xffdde1dc), accent (0xffc2301a);
juce::Font font (float size, bool bold = false);
juce::String time (double seconds);
juce::Colour stone (const sediment::Slice&);
} // namespace look

/** A bracketed word. */
class WordButton final : public juce::Button
{
public:
    WordButton (const juce::String& words, const juce::String& tip) : juce::Button (words) { setTooltip (tip); setTitle (words); }
    void setText (const juce::String& t) { if (t != getButtonText()) { setButtonText (t); setTitle (t); } }
    void setColour (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }
    int idealWidth() const;
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    juce::Colour colour = look::ink;
};

/** Label on the left, value on the right, a thin bar below, and a few words on what it does under that. */
class Bar final : public juce::Slider
{
public:
    Bar (juce::AudioProcessorValueTreeState&, const juce::String& id, const juce::String& label, const juce::String& hint, const juce::String& tip);
    void paint (juce::Graphics&) override;
    // Drag right or up for more, left or down for less. Shift: finer. Alt-click or double-click: back to the start value.
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    juce::String label, hint; double dragged = 0; juce::Point<float> dragFrom;
    std::unique_ptr<juce::Slider::ScopedDragNotification> dragging;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

class Protect final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit Protect (juce::AudioProcessorValueTreeState&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    bool active = true;
private:
    void set (int step, bool on);
    juce::AudioProcessorValueTreeState& state; bool painting = false;
};

/** The song as rings: the rim is now, the centre is the oldest sound, once round is one bar. */
class Rings final : public juce::Component
{
public:
    explicit Rings (SedimentProcessor&);
    void update (const sediment::Snapshot&, const sediment::Params&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::int64_t selected = -1;
    std::function<void()> onSelect;
    const sediment::Slice* selectedSlice() const;
private:
    static constexpr float R = 284, inner = 44, cx = 375, cy = 375;
    double turns (std::int64_t at) const { return ((double) at - snap->barStart) / snap->barLength; }    // bars from the start of this one
    int ringOf (std::int64_t at) const { return -(int) std::floor (turns (at)); }                       // 0 is the bar being played
    float radius (double age) const;
    double viewSeconds() const;                 // how much of the past the rings show: closes in on a short piece
    juce::Point<float> point (double turn, float r) const;
    void drawRings();
    double sliceTurns (size_t) const;
    juce::Path arcShape (double from, double to, float rOut, float rIn, bool taper) const;
    const sediment::Snapshot* snap = nullptr; sediment::Params par;
    std::vector<float> left;                    // of each slice, at the playhead
    juce::Image cache; juce::int64 cacheKey = -1; float cacheScale = 0;
    SedimentProcessor& proc;
};

/** The whole song with its arc and every return. */
class ArcPanel final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ArcPanel (SedimentProcessor&);
    void update (const sediment::Snapshot&, const sediment::Params&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { mouseDrag (e); }
    void mouseDrag (const juce::MouseEvent&) override;
private:
    double length() const;
    const sediment::Snapshot* snap = nullptr; sediment::Params par; SedimentProcessor& proc;
};

class SedimentEditor final : public juce::AudioProcessorEditor, private juce::Timer, public juce::FileDragAndDropTarget
{
public:
    explicit SedimentEditor (SedimentProcessor&);
    ~SedimentEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return proc.standalone(); }
    void filesDropped (const juce::StringArray&, int, int) override;
    void refresh();                             // what the timer does; the snapshot tool calls it too
    Rings& ringView() { return rings; }

    static constexpr int width = 1240, height = 900;

private:
    struct Page final : juce::Component { explicit Page (SedimentEditor& e) : ed (e) {} void paint (juce::Graphics& g) override { ed.paintPage (g); } SedimentEditor& ed; };
    void paintPage (juce::Graphics&);
    void timerCallback() override { refresh(); }
    void place();
    void open (const juce::File&);
    void say (const juce::String&);

    SedimentProcessor& proc; sediment::Snapshot snap;
    Page page { *this };
    Rings rings; ArcPanel arc; Protect protect;
    juce::OwnedArray<Bar> bars, treats, moves; std::unique_ptr<Bar> arcLength;
    WordButton listen, openFile, save, newSeed, rise, tide, steady, grid, follow, only, hear, lock, forget;
    juce::Label seed;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tips { this, 600 };
    juce::String timeText, barText, returnsText, takeText, infoText; bool forgetArmed = false; int forgetTicks = 0, sayTicks = 0; float levelIn = 0, levelOut = 0; juce::String said;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SedimentEditor)
};
