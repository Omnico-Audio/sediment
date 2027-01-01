#include "PluginEditor.h"

using namespace sediment;

//======================================================================================= look
juce::Font look::font (float size, bool bold)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size, bold ? juce::Font::bold : juce::Font::plain));
}
juce::String look::time (double s) { const int t = (int) std::max (0.0, s); return juce::String (t / 60) + ":" + juce::String (t % 60).paddedLeft ('0', 2); }
juce::Colour look::stone (const Slice& s)
{
    const float b = std::pow (juce::jlimit (0.0f, 1.0f, (s.bright - 0.22f) / 0.55f), 0.9f);  // most music sits in the middle: spread it out
    const auto plain = juce::Colour (0xff1b2023).interpolatedWith (juce::Colour (0xffa9b2b0), b);
    const auto pitched = juce::Colour (0xff23405f).interpolatedWith (juce::Colour (0xff7fa3bd), b);
    return plain.interpolatedWith (pitched, s.tonal);
}
static float textWidth (const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth (f, s); }
static void text (juce::Graphics& g, const juce::String& s, float x, float y, float w, juce::Colour c, float size, juce::Justification j = juce::Justification::left, bool bold = false)
{
    g.setColour (c); g.setFont (look::font (size, bold)); g.drawText (s, juce::Rectangle<float> (x, y, w, size + 6), j, false);
}
static const juce::String dot = juce::String::fromUTF8 (" \xc2\xb7 ");
static float hash (std::int64_t a, int b)
{
    auto h = (juce::uint64) a * 0x9E3779B97F4A7C15ull ^ (juce::uint64) (b + 77) * 0xC2B2AE3D27D4EB4Full; h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33;
    return (float) (h >> 40) / 16777216.0f;
}

int WordButton::idealWidth() const { return (int) std::ceil (textWidth (look::font (14), getButtonText())) + 8; }
void WordButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    g.setColour (isEnabled() ? colour.withMultipliedAlpha (down ? 0.6f : 1.0f) : look::line); g.setFont (look::font (14));
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centredLeft, false);
    if ((over || hasKeyboardFocus (false)) && isEnabled()) g.fillRect (0.0f, (float) getHeight() / 2 + 10.0f, textWidth (look::font (14), getButtonText()), 1.0f);
}

Bar::Bar (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& l, const juce::String& h, const juce::String& tip) : label (l), hint (h)
{
    setSliderStyle (juce::Slider::LinearHorizontal); setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); setTooltip (tip); setTitle (l); setDescription (h);
    setWantsKeyboardFocus (true);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, *this);
    setDoubleClickReturnValue (true, s.getParameter (id)->convertFrom0to1 (s.getParameter (id)->getDefaultValue()));
}
void Bar::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled() || e.mods.isPopupMenu()) return;
    if (e.mods.isAltDown()) { setValue (getDoubleClickReturnValue(), juce::sendNotificationSync); return; }
    dragged = valueToProportionOfLength (getValue()); dragFrom = e.position; dragging = std::make_unique<juce::Slider::ScopedDragNotification> (*this);
}
void Bar::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == nullptr) return;
    const auto by = e.position - dragFrom; dragFrom = e.position;
    const double across = by.x / std::max (200.0f, (float) getWidth()), up = -by.y / 200.0f;       // the handle keeps up with the mouse on a wide bar
    dragged = juce::jlimit (0.0, 1.0, dragged + (across + up) * (e.mods.isShiftDown() ? 0.2 : 1.0));
    setValue (proportionOfLengthToValue (dragged), juce::sendNotificationSync);
}
void Bar::mouseUp (const juce::MouseEvent&) { dragging.reset(); }
void Bar::paint (juce::Graphics& g)
{
    const float w = (float) getWidth(), y = 20.0f, x = (float) valueToProportionOfLength (getValue()) * w;
    text (g, label, 0, 0, w, look::ink2, 12); text (g, hint, 0, 28, w + 4, look::mute, 10.5f); text (g, getTextFromValue (getValue()), 0, -3, w, look::ink, 15, juce::Justification::right);
    g.setColour (look::track); g.fillRoundedRectangle (0, y, w, 6, 3);
    g.setColour (look::accent); g.fillRoundedRectangle (0, y, x, 6, 3);
    g.setColour (look::ink); g.fillRect (juce::jlimit (0.0f, w - 3, x - 1.5f), y - 3, 3.0f, 12.0f);
    if (hasKeyboardFocus (true)) { g.setColour (look::ink2); g.drawRect (getLocalBounds(), 1); }
}

Protect::Protect (juce::AudioProcessorValueTreeState& s) : state (s) { setTooltip ("Sediment never steps in on the tall steps. Used by Grid timing only."); }
void Protect::paint (juce::Graphics& g)
{
    text (g, "PROTECTED BEATS", 0, 0, (float) getWidth(), look::ink2, 12); text (g, active ? "kept free of glitches" : "used by Grid only", 0, 1, (float) getWidth(), look::mute, 10.5f, juce::Justification::right);
    const float w = (float) getWidth() / 16.0f, b = (float) getHeight();
    for (int i = 0; i < 16; ++i)
    {
        const bool on = state.getRawParameterValue ("protect" + juce::String (i + 1))->load() > 0.5f;
        const float h = on ? 18.0f : i % 4 ? 4.0f : 7.0f;
        g.setColour ((on ? look::ink : look::line).withMultipliedAlpha (active ? 1.0f : 0.35f)); g.fillRect (w * (float) i, b - h, w - 2, h);
    }
}
void Protect::set (int step, bool on)
{
    if (step < 0 || step > 15) return;
    auto* p = state.getParameter ("protect" + juce::String (step + 1));
    if ((p->getValue() > 0.5f) != on) { p->beginChangeGesture(); p->setValueNotifyingHost (on ? 1.0f : 0.0f); p->endChangeGesture(); repaint(); }
}
void Protect::mouseDown (const juce::MouseEvent& e)
{
    const int step = juce::jlimit (0, 15, e.x * 16 / std::max (1, getWidth()));
    painting = state.getRawParameterValue ("protect" + juce::String (step + 1))->load() < 0.5f; set (step, painting);
}
void Protect::mouseDrag (const juce::MouseEvent& e) { set (e.x * 16 / std::max (1, getWidth()), painting); }

//======================================================================================= rings
Rings::Rings (SedimentProcessor& p) : proc (p) { setTitle ("The song as rings"); }

float Rings::radius (double age) const
{
    const double view = 180.0 * snap->sampleRate / snap->barLength;
    return R - (R - inner) * (float) std::pow (juce::jlimit (0.0, 1.0, age / view), 0.78);
}
juce::Point<float> Rings::point (double turn, float r) const
{
    const auto a = (turn - 0.25) * juce::MathConstants<double>::twoPi; return { cx + r * (float) std::cos (a), cy + r * (float) std::sin (a) };
}
juce::Path Rings::arcShape (double from, double to, float rOut, float rIn, bool taper) const
{
    const int n = std::max (2, (int) std::ceil ((to - from) * 72));
    juce::Path q; q.startNewSubPath (point (from, rOut));
    for (int i = 1; i <= n; ++i)
    {
        const float u = (float) i / (float) n, h = taper ? std::pow (1.0f - u, 0.6f) * 0.92f + 0.06f : 1.0f;
        q.lineTo (point (from + (to - from) * u, rIn + (rOut - rIn) * h));
    }
    for (int i = n; i >= 0; --i) q.lineTo (point (from + (to - from) * i / n, rIn));
    q.closeSubPath(); return q;
}
double Rings::sliceTurns (size_t i) const
{
    const auto& s = snap->slices; const double max = 1.2 * snap->sampleRate;
    const double len = i + 1 < s.size() ? std::min (max, (double) (s[i + 1].start - s[i].start)) : max * 0.4;
    return std::min (0.6, len * 0.96 / snap->barLength);
}

void Rings::update (const Snapshot& s, const Params& p)
{
    snap = &s; par = p;
    left.assign (s.slices.size(), 1.0f); const float keep = 1.0f - p.erosion * 0.01f * 0.62f; int seen = 0;
    for (const auto& e : s.events)
    {
        if (e.at > s.position) break;
        const auto it = std::lower_bound (s.slices.begin(), s.slices.end(), e.source, [] (const Slice& a, std::int64_t v) { return a.start < v; });
        if (it != s.slices.end() && it->start == e.source) { left[(size_t) (it - s.slices.begin())] *= it->locked ? 0.999f : keep; ++seen; if (choosing() && it->chosen) left[(size_t) (it - s.slices.begin())] = std::max (p.chosenFloor(), left[(size_t) (it - s.slices.begin())]); }
    }
    // the rings only change when a bar ends, something returns, or a setting does
    juce::int64 key = (juce::int64) std::llround (s.barStart / 64) * 31 + seen; for (auto v : { (juce::int64) s.slices.size(), (juce::int64) s.take, (juce::int64) p.memorySeconds, (juce::int64) p.erosion }) key = key * 1000003 + v;
    for (const auto& x : s.slices) { if (x.locked) key = key * 31 + x.start; if (choosing() && x.chosen) key = key * 37 + x.start; }
    key = key * 2 + (choosing() ? 1 : 0);
    if (key != cacheKey) { cacheKey = key; cache = {}; }
    repaint();
}

void Rings::drawRings()
{
    juce::Graphics g (cache); g.addTransform (juce::AffineTransform::scale (cacheScale));
    const double memory = par.memorySeconds * snap->sampleRate / snap->barLength, view = 180.0 * snap->sampleRate / snap->barLength;
    const int heardBars = std::max (0, -(int) std::floor (turns (0)));
    for (int k = 1; k <= std::min ((int) std::ceil (view), heardBars); ++k)
    {
        juce::Path ring; const float a = radius (k - 1), b = radius (k); ring.addEllipse (cx - a, cy - a, a * 2, a * 2); ring.addEllipse (cx - b, cy - b, b * 2, b * 2); ring.setUsingNonZeroWinding (false);
        g.setColour (look::silt.darker (0.03f * hash (k - (int) (snap->barStart / snap->barLength), 3)).withMultipliedAlpha (k > memory + 1 ? 0.3f : 1.0f)); g.fillPath (ring);
    }
    for (size_t i = 0; i < snap->slices.size(); ++i)
    {
        const auto& s = snap->slices[i]; const int ring = ringOf (s.start);
        if (ring < 1 || ring > view + 1) continue;
        const double t = turns (s.start), from = t - std::floor (t), len = sliceTurns (i); const float out = radius (ring - 1), in = radius (ring), h = (0.35f + 0.65f * s.loud) * (out - in);
        const float dim = choosing() ? (s.chosen ? 1.0f : 0.18f) : ring > memory + 1 && ! s.locked ? 0.18f : 1.0f, l = left[i];
        const auto c = look::stone (s);
        if (l >= 0.9995f) { g.setColour (c.withAlpha (dim)); g.fillPath (arcShape (from, from + len, in + h, in, true)); }
        else
        {
            const int n = std::max (5, (int) (len * 60));                       // worn: pieces are missing, and what is left is stained
            for (int j = 0; j < n; ++j)
            {
                const bool gone = hash (s.start, j) > l; const double a = from + len * j / n, b = from + len * (j + 1.02) / n;
                g.setColour (gone ? look::accent.withAlpha (0.6f * dim) : c.interpolatedWith (look::accent, 0.55f).withAlpha (dim));
                g.fillPath (arcShape (a, b, in + (gone ? 0.25f : 1.0f) * h, in, false));
            }
        }
        if (choosing() && s.chosen) { g.setColour (look::ink); g.strokePath (arcShape (from, from + len, out, in, false), juce::PathStrokeType (1.4f)); }
        if (s.locked) { const auto q = point (from + std::min (0.02, len / 2), (in + out) / 2); g.setColour (look::ink); g.drawEllipse (q.x - 8, q.y - 8, 16, 16, 1.6f); }
    }
    for (int s = 30; s < (int) par.memorySeconds; s += 30)
    {
        const float y = cy - radius (s * snap->sampleRate / snap->barLength); g.setColour (look::bg); g.fillRect (cx - 36, y - 7, 34.0f, 14.0f);
        text (g, look::time (s), cx - 36, y - 9, 32, look::ink, 11.5f, juce::Justification::right);
    }
    if (memory < view - 0.5) { const float r = radius (memory); g.setColour (look::ink); g.drawEllipse (cx - r, cy - r, r * 2, r * 2, 1.0f); }
    g.setColour (look::ink); const float r = inner - 6; g.fillEllipse (cx - r, cy - r, r * 2, r * 2);
    text (g, look::time (par.memorySeconds), cx - r, cy - 14, r * 2, look::bg, 15, juce::Justification::centred); text (g, "ago", cx - r, cy + 2, r * 2, look::bg, 12, juce::Justification::centred);
}

void Rings::paint (juce::Graphics& g)
{
    if (snap == nullptr) return;
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (cache.isNull() || std::abs (scale - cacheScale) > 0.01f)
    {
        cacheScale = scale; cache = juce::Image (juce::Image::ARGB, (int) std::ceil ((float) getWidth() * scale), (int) std::ceil ((float) getHeight() * scale), true);
        drawRings();
    }
    g.drawImage (cache, getLocalBounds().toFloat());

    if (par.timing == Timing::grid)
        for (int i = 0; i < 16; ++i) if ((par.protectedSteps >> i) & 1u) { g.setColour (look::ink); g.drawLine ({ point (i / 16.0, R + 62), point (i / 16.0, R + 74) }, 3.0f); }

    // the bar being played stands up from the rim
    const double now = turns (snap->position);
    for (size_t i = 0; i < snap->slices.size(); ++i)
    {
        const auto& s = snap->slices[i]; const double t = turns (s.start);
        if (t < 0 || s.start > snap->position) continue;
        const double to = std::min (now, t + sliceTurns (i)); if (to <= t) continue;
        const int n = std::max (1, (int) ((to - t) * 48)); g.setColour (look::stone (s));
        for (int j = 0; j < n; ++j)
        {
            const float h = (6 + s.loud * s.loud * 42) * (0.55f + 0.45f * hash (s.start, j)) * (1 - 0.5f * (float) j / (float) n);
            g.fillPath (arcShape (t + (to - t) * j / n, t + (to - t) * (j + 1.03) / n, R + 3 + h, R + 3, false));
        }
    }
    if (snap->position >= 0) { g.setColour (look::ink); g.drawLine ({ point (now, R), point (now, R + 78) }, 1.6f); }

    if (const auto* s = selectedSlice())
    {
        const int ring = ringOf (s->start); const double t = turns (s->start), from = t - std::floor (t);
        if (ring >= 1) { g.setColour (look::accent); g.fillPath (arcShape (from, from + sliceTurns ((size_t) (s - snap->slices.data())), radius (ring - 1) + 1, radius (ring) - 1, false)); }
    }

    // returns: out of their ring, round the short way, to where they land
    const double fly = 0.3 * snap->barLength, stay = 0.95 * snap->barLength; const Event* last = nullptr; juce::Point<float> lastAt; float lastAlpha = 0;
    auto it = std::lower_bound (snap->events.begin(), snap->events.end(), (std::int64_t) (snap->position - stay), [] (const Event& e, std::int64_t v) { return e.at < v; });
    for (; it != snap->events.end() && (double) it->at < (double) snap->position + fly; ++it)
    {
        const auto& e = *it; const double d = (double) (snap->position - e.at); const float t = d >= 0 ? 1.0f : (float) (1 + d / fly), z = t * t * (3 - 2 * t);
        const float alpha = d >= 0 ? 1.0f - (float) ((d / stay) * (d / stay)) : 0.35f + 0.65f * z;
        const double a0 = turns (e.source) - std::floor (turns (e.source)) + 0.01, a1raw = turns (e.at) - std::floor (turns (e.at)) + 0.01; double da = a1raw - a0; if (da > 0.5) da -= 1; if (da < -0.5) da += 1;
        const float r0 = radius (ringOf (e.source) - 0.5), r1 = R + 34 + 34 * hash (e.at, 1);
        auto at = [&] (float q) { return point (a0 + da * q, r0 + (r1 - r0) * q * q * (1.6f - 0.6f * q)); };
        juce::Path path; path.startNewSubPath (at (0)); for (int i = 1; i <= 40; ++i) path.lineTo (at (z * (float) i / 40));
        juce::Path dotted; const float dash[] = { 1.5f, 4.0f }; juce::PathStrokeType (1.5f).createDashedStroke (dotted, path, dash, 2); g.setColour (look::accent.withAlpha (alpha)); g.fillPath (dotted);
        const auto p = at (z);
        {
            juce::Graphics::ScopedSaveState save (g); const float size = 0.75f + 0.75f * z;
            g.addTransform (juce::AffineTransform::rotation ((hash (e.at, 2) - 0.5f) * 0.7f).translated (p.x, p.y));
            g.setColour ((d >= 0 && d < 0.05 * snap->barLength ? look::ink : look::accent).withAlpha (std::min (1.0f, alpha + 0.15f)));
            const int n = 9; const float w = (16 + 26 * std::min (1.0f, (float) e.sourceLength / (float) snap->sampleRate)) * size, h = 15 * size;
            for (int i = 0; i < n; ++i)
            {
                if (hash (e.source, 40 + i) > 0.15f + e.left * 0.9f) continue;
                const float x = ((float) i / n - 0.5f) * w * (1.7f - 0.7f * e.left), y = (hash (e.source, 60 + i) - 0.5f) * (1 - e.left) * h * 1.3f, hh = h * (0.45f + 0.55f * hash (e.source, 80 + i)) * (0.5f + 0.5f * e.left);
                juce::Path s; s.addQuadrilateral (x, y - hh / 2, x + w / n + 0.6f, y - hh / 2 + 2, x + w / n - 1, y + hh / 2, x + 0.5f, y + hh / 2 - 1); g.fillPath (s);
            }
        }
        if (d >= 0) { last = &e; lastAt = p; lastAlpha = alpha; }
    }
    if (last != nullptr)
    {
        const bool right = lastAt.x > cx, low = lastAt.y > cy; const float x = right ? 748.0f - 220 : 2.0f, more = last->faults ? 17.0f : 0.0f, y = low ? 696.0f - more : 0.0f;
        const juce::Point<float> from (right ? 690.0f : 60.0f, low ? 692.0f - more : 58.0f + more); const auto j = right ? juce::Justification::right : juce::Justification::left; const float al = std::min (1.0f, lastAlpha * 1.6f);
        g.setColour (look::ink2.withAlpha (al)); g.drawLine ({ from, from + (lastAt - from) * 0.82f }, 1.0f);
        const char* const names[] = { "crumble", "silt", "drag", "shear", "clean" };
        juce::StringArray did; if (last->piece > 0 && last->treatment != Treatment::shear) did.add ("rolled"); if (last->reverse) did.add ("reversed");
        if (last->semitones != 0) did.add ((last->semitones > 0 ? "up " : "down ") + juce::String (std::abs (last->semitones))); if (last->pace < 1.0f) did.add ("slowed"); if (last->speedTo != 1.0f) did.add (last->speedTo < 1 ? "stopping" : "speeding up"); if (last->cuts) did.add ("cut in");
        text (g, "from " + look::time ((double) last->source / snap->sampleRate), x, y, 220, look::ink.withAlpha (al), 14, j);
        text (g, juce::String (names[(int) last->treatment]) + ", " + juce::String (juce::roundToInt (last->left * 100)) + "% left", x, y + 17, 220, look::mute.withAlpha (al), 13, j);
        text (g, did.joinIntoString (", "), right ? x - 100 : x, y + 34, 320, look::mute.withAlpha (al), 13, j);
        did.clear(); if (last->faults & faultTear) did.add ("torn"); if (last->faults & faultStick) did.add ("stuck"); if (last->faults & faultRot) did.add ("rotten"); if (last->faults & faultStall) did.add ("stalling");
        text (g, did.joinIntoString (", "), right ? x - 100 : x, y + 51, 320, look::accent.withAlpha (al), 13, j);
    }
    if (snap->slices.empty())
        text (g, proc.standalone() ? "Open a track, or drop one here" : "Play the song from the start", 0, cy - R / 2, 750, look::mute, 15, juce::Justification::centred);
}

const Slice* Rings::selectedSlice() const
{
    if (snap == nullptr || selected < 0) return nullptr;
    const auto it = std::lower_bound (snap->slices.begin(), snap->slices.end(), selected, [] (const Slice& a, std::int64_t v) { return a.start < v; });
    return it != snap->slices.end() && it->start == selected ? &*it : nullptr;
}

void Rings::mouseDown (const juce::MouseEvent& e)
{
    selected = -1;
    if (snap != nullptr)
    {
        const float dx = e.position.x - cx, dy = e.position.y - cy, r = std::hypot (dx, dy); double a = std::atan2 (dy, dx) / juce::MathConstants<double>::twoPi + 0.25; a -= std::floor (a);
        float best = 9.0f;                                                      // pixels: thin rings need a forgiving click
        for (size_t i = 0; i < snap->slices.size(); ++i)
        {
            const auto& s = snap->slices[i]; const int ring = ringOf (s.start); if (ring < 1 || r < inner - 6) continue;
            const double t = turns (s.start), from = t - std::floor (t); double off = a - from; if (off < 0) off += 1;
            const float away = std::abs (r - (radius (ring - 1) + radius (ring)) * 0.5f) + (off > sliceTurns (i) ? 5.0f : 0.0f);
            if (off < sliceTurns (i) + 0.01 && away < best) { best = away; selected = s.start; }
        }
    }
    if (par.chosenOnly)                                                         // a click switches a layer on or off
        if (const auto* s = selectedSlice()) { const bool on = ! s->chosen; proc.chooseSlice (s->start, on); if (! on) selected = -1; }
    if (onSelect) onSelect();
}

//======================================================================================= arc panel
ArcPanel::ArcPanel (SedimentProcessor& p) : proc (p)
{
    setTitle ("The whole song with its arc"); setTooltip (p.standalone() ? "The whole song. Click to jump." : "The song as far as Sediment has heard it, with every return.");
}
double ArcPanel::length() const
{
    if (proc.standalone() && proc.trackLength() > 0) return (double) proc.trackLength() / snap->sampleRate;
    return std::ceil (std::max (8.0, (double) std::max (snap->heardUntil, snap->position) / snap->sampleRate + 0.5) / 4.0) * 4.0;
}
void ArcPanel::update (const Snapshot& s, const Params& p) { snap = &s; par = p; repaint(); }
void ArcPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (snap != nullptr && proc.standalone()) proc.jumpTo ((std::int64_t) (juce::jlimit (0.0, 1.0, (double) e.x / getWidth()) * (double) proc.trackLength()));
}
void ArcPanel::paint (juce::Graphics& g)
{
    if (snap == nullptr) return;
    const float w = (float) getWidth(), h = (float) getHeight(), base = h - 17, floor = base - 14, high = floor - 6; const double total = length(), sr = snap->sampleRate;
    auto X = [&] (double at) { return (float) (at / sr / total) * w; };
    auto arcAt = [&] (double sec) { if (par.arc == Arc::steady) return 1.0f; const double x = sec / par.arcSeconds; if (par.arc == Arc::tide) return (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * x)); const double y = std::min (1.0, x); return (float) (y * y * (3 - 2 * y)); };
    g.setColour (look::silt); g.fillRect (0.0f, base - 12, w, 12.0f);
    for (const auto& s : snap->slices) { g.setColour (look::stone (s)); g.fillRect (X ((double) s.start), base - 1 - s.loud * 10, std::max (1.0f, w / 420), s.loud * 10); }
    juce::Path curve; for (int i = 0; i <= 120; ++i) { const float x = w * (float) i / 120, y = floor - high * arcAt (total * i / 120); if (i) curve.lineTo (x, y); else curve.startNewSubPath (x, y); }
    auto fill = curve; fill.lineTo (w, floor); fill.lineTo (0, floor); fill.closeSubPath(); g.setColour (look::accent.withAlpha (0.13f)); g.fillPath (fill);
    for (const auto& e : snap->events) { g.setColour (look::accent.withAlpha (e.at > snap->position ? 0.35f : 0.9f)); const float hh = std::max (2.0f, high * arcAt ((double) e.at / sr) * e.left); g.fillRect (X ((double) e.at), floor - hh, 1.2f, hh); }
    g.setColour (look::accent); g.strokePath (curve, juce::PathStrokeType (1.5f));
    if (snap->position >= 0)
    {
        const float x = X ((double) snap->position), m = std::max (0.0f, X ((double) snap->position - par.memorySeconds * sr));
        g.setColour (look::ink2); g.fillRect (m, base + 1, x - m, 2.0f); g.setColour (look::ink); g.fillRect (juce::jlimit (0.0f, w - 1.5f, x), 0.0f, 1.5f, base + 3);
    }
    const int gap = total > 660 ? 120 : total > 120 ? 60 : total > 60 ? 30 : total > 24 ? 10 : 2;
    for (int s = 0; s <= total; s += gap) { const float x = (float) (s / total) * w; if (x < w - 14 || s == 0) text (g, look::time (s), s ? x - 20 : 0, h - 14, 40, look::mute, 10.5f, s ? juce::Justification::centred : juce::Justification::left); }
}

//======================================================================================= editor
SedimentEditor::SedimentEditor (SedimentProcessor& p)
    : AudioProcessorEditor (p), proc (p), rings (p), arc (p), protect (p.apvts),
      listen ("[ LISTEN ]", "Play the track through Sediment (Space)"), openFile ("[Open track]", "Choose a WAV, AIFF or FLAC file, or drop one on the window"),
      save ("[Save result]", "Write the whole track with its returns to a WAV file"), newSeed ("[New seed]", "Roll a different set of returns"),
      rise ("[Rise]", "Returns grow until the end of the arc, then stay"), tide ("[Tide]", "Returns swell and drain away once per arc"), steady ("[Steady]", "Returns at full strength from the first moment: for loops and short clips"),
      grid ("[Grid]", "Returns land on sixteenths of the DAW's tempo"), follow ("[Follow]", "Returns land on the track's own attacks: for music played without a click"),
      only ("[Returns only]", "Leave the track out and hear the returns by themselves"), hear ("[Hear]", "Hear this slice as it was"), lock ("[Lock]", "A locked slice never wears, and stays available after it leaves the memory"),
      forget ("[Forget]", "Empty the memory and listen again from nothing"),
      chosen ("[Chosen layers only]", "On: glitches come only from the layers you click in the rings. Click a layer again to let it go. Off: they come from the whole memory"),
      clear ("[Clear]", "Let go of every chosen layer")
{
    Engine::prepare (snap); addAndMakeVisible (page);
    auto add = [this] (juce::Component& c) { page.addAndMakeVisible (c); };
    add (rings); add (arc); add (protect);
    auto bar = [&] (juce::OwnedArray<Bar>& to, const char* id, const char* name, const char* hint, const char* tip) { add (*to.add (new Bar (p.apvts, id, name, hint, tip))); };
    bar (bars, "memory", "MEMORY", "how far back it can reach", "How far back a return can come from: one second to three minutes"); bar (bars, "recall", "RECALL", "left: sounds unlike this moment. right: sounds like it", "Right: slices that resemble the sound playing now. Left: its opposite");
    bar (bars, "erosion", "EROSION", "how worn each return gets", "How much a slice loses each time it comes back"); bar (bars, "often", "HOW OFTEN", "how busy it gets", "How often Sediment steps in at the top of the arc");
    bar (bars, "mix", "MIX", "past the middle, returns push the track aside", "Up to the middle, returns are added to the track. Past it, the track gives way to them while they sound");
    bar (bars, "wait", "WAIT", "how soon a sound can return", "How old a sound must be before it can return. Short: glitches start at once, even on one bar. Long: only echoes from further back");
    bar (bars, "slow", "SLOW", "drags every glitch down", "Every return plays slower, lower and longer, down to a fifth of its speed. Rolls run down instead of speeding up. The track itself is not slowed");
    bar (bars, "break", "BREAK", "how badly it malfunctions", "Returns fail as they play: bands tear apart, one sticks and lets go by chance, samples rot, the transport stalls. Gentle at first, out of hand past the middle, and worse for worn sounds");
    bar (treats, "crumble", "CRUMBLE", "breaks it into grains", "Drops grains out of the slice and shuffles them"); bar (treats, "silt", "SILT", "muffles it, like mud", "Dulls the slice, as if heard through mud");
    bar (treats, "drag", "DRAG", "slower and lower", "Slows the slice and lowers its pitch"); bar (treats, "shear", "SHEAR", "a short, fading stutter", "Repeats its attack in a short stutter");
    bar (moves, "roll", "ROLL", "repeats in time", "How many returns repeat in short pieces, in time, sometimes faster and faster. Shear already repeats, so it never rolls");
    bar (moves, "reverse", "REVERSE", "plays backwards", "How many returns play backwards and arrive at their attack");
    bar (moves, "pitch", "PITCH", "shifts the note", "How many returns move to the note playing now, or by an octave when there is no clear note. Drag has its own pitch");
    bar (moves, "speed", "SPEED", "slows or speeds up", "How many returns slow to a stop like tape, or speed up");
    bar (moves, "cut", "CUT IN", "replaces the track for a moment", "How many returns take the track's place for a moment. The rest play along with it. In Grid, the track is always back for a protected beat");
    arcLength = std::make_unique<Bar> (p.apvts, "arclength", "ARC LENGTH", "how long Rise and Tide take to build", "From one to ten minutes"); add (*arcLength);
    for (auto* b : { &listen, &openFile, &save, &newSeed, &rise, &tide, &steady, &grid, &follow, &only, &hear, &lock, &forget, &chosen, &clear }) add (*b);
    add (seed); seed.setEditable (true); seed.setFont (look::font (15)); seed.setColour (juce::Label::textColourId, look::ink); seed.setColour (juce::Label::textWhenEditingColourId, look::ink);
    seed.setColour (juce::TextEditor::highlightColourId, look::track); seed.setColour (juce::Label::outlineWhenEditingColourId, look::line); seed.setBorderSize ({ 0, 2, 0, 2 }); seed.setTitle ("Seed"); seed.setTooltip ("Same seed and settings, same returns. Click to type one");

    auto set = [this] (const char* id, float v) { auto* q = proc.apvts.getParameter (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); };
    seed.onTextChange = [this, set] { set ("seed", (float) juce::jlimit (0, 9999, seed.getText().retainCharacters ("0123456789").getIntValue())); };
    newSeed.onClick = [set] { set ("seed", (float) juce::Random::getSystemRandom().nextInt (10000)); };
    rise.onClick = [set] { set ("arc", 0); }; tide.onClick = [set] { set ("arc", 1); }; steady.onClick = [set] { set ("arc", 2); }; only.onClick = [this, set] { set ("only", proc.apvts.getRawParameterValue ("only")->load() > 0.5f ? 0.0f : 1.0f); }; grid.onClick = [set] { set ("timing", 0); }; follow.onClick = [set] { set ("timing", 1); };
    listen.onClick = [this] { if (proc.trackLength() > 0) proc.setPlaying (! proc.isPlaying()); else openFile.triggerClick(); };
    openFile.onClick = [this] { chooser = std::make_unique<juce::FileChooser> ("Open a track", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) open (c.getResult()); }); };
    save.onClick = [this] { if (proc.trackLength() == 0) { say ("Open a track first."); return; }
        chooser = std::make_unique<juce::FileChooser> ("Save the result", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile (proc.trackName() + " - Sediment.wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [this] (const juce::FileChooser& c)
        { if (c.getResult() == juce::File()) return; const auto problem = proc.saveResult (c.getResult().withFileExtension ("wav")); say (problem.isEmpty() ? "Saved " + c.getResult().withFileExtension ("wav").getFileName() : problem); }); };
    hear.onClick = [this] { if (rings.selected >= 0) proc.hearSlice (rings.selected); };
    lock.onClick = [this] { if (const auto* s = rings.selectedSlice()) proc.lockSlice (s->start, ! s->locked); };
    forget.onClick = [this] { if (forgetArmed) { proc.forget(); forgetArmed = false; rings.selected = -1; say ("Forgotten. Play the song from the start."); } else { forgetArmed = true; forgetTicks = 90; } };
    chosen.onClick = [this, set]
    {
        const bool on = proc.apvts.getRawParameterValue ("chosen")->load() < 0.5f; set ("chosen", on ? 1.0f : 0.0f);
        if (on && snap.chosen == 0 && rings.selectedSlice() != nullptr) proc.chooseSlice (rings.selected, true);      // the one already picked is the one meant
    };
    clear.onClick = [this] { proc.chooseNone(); rings.selected = -1; };
    rings.onSelect = [this] { refresh(); };

    const bool alone = p.standalone(); listen.setVisible (alone); openFile.setVisible (alone); save.setVisible (alone); forget.setVisible (! alone);
    if (alone) { setWantsKeyboardFocus (true); }
    page.setBounds (0, 0, width, height); place();
    setResizable (true, true); getConstrainer()->setFixedAspectRatio ((double) width / height); setResizeLimits (width / 2, height / 2, width * 2, height * 2);
    setSize (width * 4 / 5, height * 4 / 5); refresh(); startTimerHz (30);
}
SedimentEditor::~SedimentEditor() { stopTimer(); }

void SedimentEditor::place()
{
    rings.setBounds (34, 74, 750, 750); const int x = 834, w = 372; int y = 80;
    for (auto* b : bars) { b->setBounds (x, y, w, 44); y += 50; } y -= 150;
    bars[0]->setBounds (x, 80, 174, 44); bars[5]->setBounds (x + 198, 80, 174, 44);      // these share rows
    bars[3]->setBounds (x, 230, 174, 44); bars[6]->setBounds (x + 198, 230, 174, 44);
    bars[2]->setBounds (x, 180, 174, 44); bars[7]->setBounds (x + 198, 180, 174, 44);
    y += 14; for (int i = 0; i < 4; ++i) treats[i]->setBounds (x + (i % 2) * 198, y + (i / 2) * 48, 174, 44);
    y += 96; for (int i = 0; i < 5; ++i) moves[i]->setBounds (x + (i % 3) * 128, y + (i / 3) * 48, i == 4 ? 244 : 116, 44);
    y += 98; protect.setBounds (x, y, w, 40); y += 56;
    steady.setBounds (x + 30, y, 72, 28); rise.setBounds (x + 101, y, 54, 28); tide.setBounds (x + 153, y, 52, 28); grid.setBounds (x + 256, y, 54, 28); follow.setBounds (x + 306, y, 72, 28);
    y += 34; arcLength->setBounds (x, y, w, 44); y += 48; arc.setBounds (x, y, w, 824 - y);
    int bx = 160; listen.setBounds (bx, 14, 92, 32); bx += 94; openFile.setBounds (bx, 14, 112, 32); bx += 116; save.setBounds (bx, 14, 120, 32);
    seed.setBounds (948, 18, 48, 24); newSeed.setBounds (1008, 14, 92, 32); only.setBounds (1082, 848, 124, 32); chosen.setBounds (908, 848, 168, 32); clear.setBounds (842, 848, 64, 32); hear.setBounds (34, 848, 56, 32); lock.setBounds (90, 848, 72, 32); forget.setBounds (160, 14, 220, 32);
}

void SedimentEditor::say (const juce::String& s) { said = s; sayTicks = 150; }
void SedimentEditor::open (const juce::File& f) { const auto problem = proc.openTrack (f); rings.selected = -1; say (problem.isEmpty() ? "Opened " + f.getFileName() : problem); }
void SedimentEditor::filesDropped (const juce::StringArray& f, int, int) { if (f.size() > 0) open (juce::File (f[0])); }
bool SedimentEditor::keyPressed (const juce::KeyPress& k) { if (proc.standalone() && k == juce::KeyPress::spaceKey) { listen.triggerClick(); return true; } return false; }

void SedimentEditor::refresh()
{
    proc.snapshot (snap); const auto p = proc.params(); rings.update (snap, p); arc.update (snap, p);
    const bool g = p.timing == Timing::grid; if (protect.active != g) protect.active = g;
    protect.repaint(); rise.setColour (p.arc == Arc::rise ? look::accent : look::mute); tide.setColour (p.arc == Arc::tide ? look::accent : look::mute); steady.setColour (p.arc == Arc::steady ? look::accent : look::mute);
    only.setColour (proc.apvts.getRawParameterValue ("only")->load() > 0.5f ? look::accent : look::mute); arcLength->setEnabled (p.arc != Arc::steady); arcLength->setAlpha (p.arc == Arc::steady ? 0.35f : 1.0f);
    chosen.setColour (p.chosenOnly ? look::accent : look::mute); clear.setVisible (p.chosenOnly && snap.chosen > 0);
    levelIn = std::max (proc.takePeakIn(), levelIn * 0.88f); levelOut = std::max (proc.takePeakOut(), levelOut * 0.88f);
    grid.setColour (g ? look::accent : look::mute); follow.setColour (g ? look::mute : look::accent);
    listen.setText (proc.isPlaying() ? "[ STOP ]" : "[ LISTEN ]"); listen.setColour (proc.isPlaying() ? look::accent : look::ink);
    if (forgetArmed && --forgetTicks <= 0) forgetArmed = false;
    forget.setText (forgetArmed ? "[Click again to forget]" : "[Forget]"); forget.setColour (forgetArmed ? look::accent : look::ink);
    if (! seed.isBeingEdited()) seed.setText (juce::String (p.seed), juce::dontSendNotification);

    int seen = 0; for (const auto& e : snap.events) if (e.at <= snap.position) ++seen;
    const double sec = (double) std::max<std::int64_t> (0, snap.position) / snap.sampleRate; timeText = look::time (sec);
    returnsText = juce::String (seen) + (seen == 1 ? " return so far" : " returns so far"); takeText = snap.events.empty() ? "----" : juce::String::toHexString ((int) snap.take).toUpperCase().paddedLeft ('0', 4);
    barText = "heard " + look::time ((double) snap.heardUntil / snap.sampleRate);

    const auto* s = rings.selectedSlice(); hear.setVisible (s != nullptr); lock.setVisible (s != nullptr);
    if (sayTicks > 0) { --sayTicks; infoText = said; hear.setVisible (false); lock.setVisible (false); }
    else if (s != nullptr)
    {
        int n = 0; float l = 1; const float keep = 1.0f - p.erosion * 0.01f * 0.62f; for (const auto& e : snap.events) if (e.source == s->start && e.at <= snap.position) { ++n; if (! s->locked) l *= keep; if (p.chosenOnly && s->chosen) l = std::max (p.chosenFloor(), l); }
        const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; juce::String note;
        if (s->tonal > 0.5f && s->hz > 0) { const int m = juce::roundToInt (69 + 12 * std::log2 (s->hz / 440.0f)); note = dot + names[((m % 12) + 12) % 12] + juce::String (m / 12 - 1); }
        infoText = "From " + look::time ((double) s->start / snap.sampleRate) + dot + (s->bright < 0.33f ? "dark" : s->bright < 0.6f ? "middling" : "bright") + note + dot
                 + (n ? "returned " + juce::String (n) + (n > 1 ? " times, " : " time, ") + juce::String (juce::roundToInt (l * 100)) + "% left" : juce::String ("not returned yet"));
        lock.setText (s->locked ? "[Unlock]" : "[Lock]"); lock.setColour (s->locked ? look::accent : look::ink);
    }
    else if (snap.full) infoText = "Sediment remembers the first 20 minutes. After that the track passes through.";
    else if (snap.slices.empty() && ! proc.standalone()) infoText = "Press play in your DAW. Returns start as soon as there is something to bring back.";
    else if (p.chosenOnly) infoText = snap.chosen == 0 ? juce::String ("Click layers in the rings to choose them. Until you do, glitches come from all of them.")
                                    : juce::String (snap.chosen) + (snap.chosen == 1 ? " layer" : " layers") + " chosen" + dot + "click a layer to add it or let it go" + dot + "each can return once it has played";
    else infoText = juce::StringArray { "rim = now", "centre = oldest", "once round = one bar", "blue = pitched", "red = returned", "circle = locked", "click one to pick it" }.joinIntoString (dot);
    page.repaint();
}

void SedimentEditor::paintPage (juce::Graphics& g)
{
    g.fillAll (look::bg); text (g, "SEDIMENT", 34, 19, 100, look::ink, 17, juce::Justification::left, true); text (g, juce::String (JucePlugin_VersionString), 114, 21, 40, look::mute, 12);
    const float x = proc.standalone() ? 490.0f : 390.0f; text (g, timeText, x, 16, 60, look::ink, 20); text (g, barText, x + 62, 21, 90, look::mute, 13); text (g, returnsText, x + 160, 21, 170, look::mute, 13);
    for (int i = 0; i < 2; ++i)                                                 // in and out, so a silent track is easy to tell from a silent plugin
    {
        const float v = i ? levelOut : levelIn, top = 18.0f + (float) i * 14, on = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (v, -60.0f) + 60.0f) / 60.0f);
        text (g, i ? "OUT" : "IN", 790, top - 4, 30, look::mute, 10.5f); g.setColour (look::track); g.fillRect (816.0f, top, 70.0f, 5.0f); g.setColour (v > 1.0f ? look::accent : look::ink); g.fillRect (816.0f, top, 70.0f * on, 5.0f);
    }
    text (g, "SEED", 912, 22, 40, look::mute, 12); text (g, "TAKE", 1118, 22, 40, look::mute, 12); text (g, takeText, 1158, 19, 60, look::ink, 16);
    g.setColour (look::line); g.fillRect (834.0f, 336.0f, 372.0f, 1.0f); g.fillRect (834.0f, (float) protect.getBottom() + 8, 372.0f, 1.0f);
    text (g, "ARC", 834, (float) rise.getY() + 5, 40, look::mute, 12); text (g, "TIMING", 1040, (float) rise.getY() + 5, 60, look::mute, 12);
    text (g, infoText, lock.isVisible() ? 172.0f : 34.0f, 855, 1170, lock.isVisible() || sayTicks > 0 ? look::ink : look::mute, 13);
}
void SedimentEditor::paint (juce::Graphics& g) { g.fillAll (look::bg); }
void SedimentEditor::resized() { page.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) width)); }
