#include "PatternEditor.h"
#include <map>
#include <set>

using venom::ArpEvent;

namespace { const juce::Colour kAccent { 0xff8fd14f }; constexpr float kKeysW = 34.0f, kLaneH = 70.0f; }

PatternEditor::PatternEditor()
{
    setWantsKeyboardFocus (true);
    setTooltip ("Click: add note  |  drag: move  |  drag right edge: length  |  right-click / double-click: delete  |  "
                "wheel on note: velocity  |  wheel: scroll  |  lane below: draw CC (right-drag erases)  |  Ctrl+Z: undo");
}

//==============================================================================
void PatternEditor::load (const std::vector<ArpEvent>& ev, int len)
{
    notes.clear(); ctls.clear(); undoStack.clear(); selected = -1;
    length = juce::jlimit (24, 768, len);
    std::map<int, std::pair<int, int>> open;
    for (auto& e : ev)
    {
        if (e.type == ArpEvent::Note)
        {
            if (e.b > 0) { if (open.count (e.a)) notes.push_back ({ open[e.a].first, juce::jmax (1, e.time - open[e.a].first), e.a, open[e.a].second });
                           open[e.a] = { e.time, e.b }; }
            else if (open.count (e.a)) { notes.push_back ({ open[e.a].first, juce::jmax (1, e.time - open[e.a].first), e.a, open[e.a].second }); open.erase (e.a); }
        }
        else if (e.type == ArpEvent::Controller) ctls.push_back ({ e.a, e.time, e.b });
        else ctls.push_back ({ kBend, e.time, e.a | (e.b << 7) });
    }
    for (auto& [n, sv] : open) notes.push_back ({ sv.first, juce::jmax (1, length - 1 - sv.first), n, sv.second });

    // fit the pitch view to the notes
    if (! notes.empty())
    {
        int lo = 127, hi = 0;
        for (auto& n : notes) { lo = juce::jmin (lo, n.note); hi = juce::jmax (hi, n.note); }
        viewSpan = juce::jlimit (12, 60, hi - lo + 5);
        viewLo = juce::jlimit (0, 128 - viewSpan, (lo + hi) / 2 - viewSpan / 2);
    }
    repaint();
}

std::vector<ArpEvent> PatternEditor::toEvents() const
{
    std::vector<ArpEvent> ev;
    for (auto& n : notes)
    {
        const int s = juce::jlimit (0, length - 2, n.start);
        const int e = juce::jlimit (s + 1, length - 1, n.start + n.len);
        ev.push_back ({ s, ArpEvent::Note, n.note, n.vel });
        ev.push_back ({ e, ArpEvent::Note, n.note, 0 });
    }
    for (auto& c : ctls)
    {
        if (c.time >= length) continue;
        if (c.key == kBend) ev.push_back ({ c.time, ArpEvent::Bend, c.value & 0x7F, (c.value >> 7) & 0x7F });
        else                ev.push_back ({ c.time, ArpEvent::Controller, c.key, c.value });
    }
    std::stable_sort (ev.begin(), ev.end(), [] (const ArpEvent& x, const ArpEvent& y)
    {
        if (x.time != y.time) return x.time < y.time;
        auto rank = [] (const ArpEvent& e) { return e.type == ArpEvent::Note ? (e.b == 0 ? 0 : 2) : 1; };
        return rank (x) < rank (y);
    });
    return ev;
}

void PatternEditor::setLength (int ticks)
{
    length = juce::jlimit (24, 768, ticks);
    repaint();
}

int PatternEditor::numControllerKinds() const
{
    std::set<int> k;
    for (auto& c : ctls) k.insert (c.key);
    return (int) k.size();
}

void PatternEditor::pushUndo()
{
    undoStack.push_back ({ notes, ctls });
    if (undoStack.size() > 100) undoStack.erase (undoStack.begin());
}

void PatternEditor::undo()
{
    if (undoStack.empty()) return;
    notes = undoStack.back().first; ctls = undoStack.back().second;
    undoStack.pop_back();
    selected = -1;
    changed();
}

void PatternEditor::changed()
{
    repaint();
    if (onChange) onChange();
}

void PatternEditor::clearController()
{
    pushUndo();
    ctls.erase (std::remove_if (ctls.begin(), ctls.end(), [this] (const Ctl& c) { return c.key == ccKey; }), ctls.end());
    changed();
}

void PatternEditor::clearAll()
{
    pushUndo();
    notes.clear(); ctls.clear(); selected = -1;
    changed();
}

//==============================================================================
juce::Rectangle<float> PatternEditor::gridArea() const
{
    auto r = getLocalBounds().toFloat().reduced (4);
    r.removeFromBottom (kLaneH + 6);
    r.removeFromLeft (kKeysW);
    r.removeFromTop (14);
    return r;
}

juce::Rectangle<float> PatternEditor::laneArea() const
{
    auto r = getLocalBounds().toFloat().reduced (4);
    r = r.removeFromBottom (kLaneH);
    r.removeFromLeft (kKeysW);
    return r;
}

float PatternEditor::xFor (int t) const { auto g = gridArea(); return g.getX() + g.getWidth() * (float) t / 768.0f; }
int   PatternEditor::timeAt (float x) const { auto g = gridArea(); return juce::jlimit (0, 767, (int) ((x - g.getX()) / g.getWidth() * 768.0f)); }
float PatternEditor::yFor (int n) const { auto g = gridArea(); return g.getBottom() - (float) (n - viewLo + 1) * g.getHeight() / (float) viewSpan; }
int   PatternEditor::noteAt (float y) const { auto g = gridArea(); return juce::jlimit (0, 127, viewLo + (int) ((g.getBottom() - y) / g.getHeight() * (float) viewSpan)); }

juce::Rectangle<float> PatternEditor::noteRect (const Note& n) const
{
    const float rowH = gridArea().getHeight() / (float) viewSpan;
    const float x0 = xFor (n.start), x1 = juce::jmax (x0 + 3.0f, xFor (n.start + n.len));
    return { x0, yFor (n.note) + 1.0f, x1 - x0, juce::jmax (2.0f, rowH - 2.0f) };
}

int PatternEditor::hitNote (juce::Point<float> p, bool& onEdge) const
{
    for (int i = (int) notes.size() - 1; i >= 0; --i)
    {
        auto r = noteRect (notes[(size_t) i]);
        if (r.expanded (0, 1).contains (p))
        {
            onEdge = p.x > r.getRight() - juce::jmin (6.0f, r.getWidth() * 0.4f);
            return i;
        }
    }
    onEdge = false;
    return -1;
}

int PatternEditor::valueAtY (float y) const
{
    auto l = laneArea();
    const float v = juce::jlimit (0.0f, 1.0f, (l.getBottom() - y) / l.getHeight());
    return ccKey == kBend ? juce::roundToInt (v * 16383.0f) : juce::roundToInt (v * 127.0f);
}

//==============================================================================
void PatternEditor::paint (juce::Graphics& g)
{
    auto all = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff17191c));
    g.fillRoundedRectangle (all, 4.0f);

    auto grid = gridArea();
    const float rowH = grid.getHeight() / (float) viewSpan;

    // keyboard strip + rows
    for (int n = viewLo; n < viewLo + viewSpan; ++n)
    {
        const float y = yFor (n);
        const bool black = juce::MidiMessage::isMidiNoteBlack (n);
        g.setColour (black ? juce::Colour (0xff1f2226) : juce::Colour (0xff1a1c20));
        g.fillRect (grid.getX(), y, grid.getWidth(), rowH);
        g.setColour (black ? juce::Colour (0xff222222) : juce::Colour (0xffd8d8d8));
        g.fillRect (grid.getX() - kKeysW, y, kKeysW - 2, rowH - (black ? 0.0f : 0.5f));
        if (n % 12 == 0 && rowH > 7)
        {
            g.setColour (juce::Colours::black);
            g.setFont (juce::Font (juce::jmin (10.0f, rowH)));
            g.drawText (juce::MidiMessage::getMidiNoteName (n, true, true, 3), (int) (grid.getX() - kKeysW + 2), (int) y,
                        (int) kKeysW - 4, (int) rowH, juce::Justification::centredLeft);
        }
    }
    // root note
    if (root >= viewLo && root < viewLo + viewSpan)
    {
        g.setColour (juce::Colours::orange.withAlpha (0.25f));
        g.fillRect (grid.getX(), yFor (root), grid.getWidth(), rowH);
    }
    // time grid
    for (int t = 0; t <= 768; t += 24)
    {
        g.setColour (t % 384 == 0 ? juce::Colours::grey : t % 96 == 0 ? juce::Colour (0xff3a3f46) : juce::Colour (0xff25292e));
        g.drawVerticalLine ((int) xFor (t), grid.getY(), laneArea().getBottom());
    }
    g.setColour (juce::Colours::grey);
    g.setFont (juce::Font (10.0f));
    g.drawText ("Bar 1", (int) xFor (0) + 3, (int) all.getY() + 3, 40, 12, juce::Justification::left);
    g.drawText ("Bar 2", (int) xFor (384) + 3, (int) all.getY() + 3, 40, 12, juce::Justification::left);

    // area past the pattern length
    if (length < 768)
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRect (juce::Rectangle<float> (xFor (length), grid.getY(), grid.getRight() - xFor (length), laneArea().getBottom() - grid.getY()));
    }

    // notes
    for (int i = 0; i < (int) notes.size(); ++i)
    {
        auto& n = notes[(size_t) i];
        if (n.note < viewLo || n.note >= viewLo + viewSpan) continue;
        auto r = noteRect (n);
        g.setColour (kAccent.withAlpha (0.3f + 0.7f * (float) n.vel / 127.0f));
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (i == selected ? juce::Colours::white : kAccent.darker (0.6f));
        g.drawRoundedRectangle (r, 2.0f, i == selected ? 1.5f : 1.0f);
    }

    // controller lane
    auto lane = laneArea();
    g.setColour (juce::Colour (0xff202328));
    g.fillRect (lane);
    g.setColour (juce::Colour (0xff3a3f46));
    g.drawHorizontalLine ((int) lane.getCentreY(), lane.getX(), lane.getRight());
    for (auto& c : ctls)
    {
        const bool sel = c.key == ccKey;
        const float v = c.key == kBend ? (float) c.value / 16383.0f : (float) c.value / 127.0f;
        const float x = xFor (c.time);
        g.setColour (sel ? juce::Colours::skyblue : juce::Colours::grey.withAlpha (0.35f));
        g.fillRect (x, lane.getBottom() - v * lane.getHeight(), sel ? 3.0f : 2.0f, v * lane.getHeight());
    }
    g.setColour (juce::Colours::grey);
    g.setFont (juce::Font (10.0f));
    g.drawText (ccKey == kBend ? "Bend" : "CC " + juce::String (ccKey), (int) (lane.getX() - kKeysW), (int) lane.getY(), (int) kKeysW, 14,
                juce::Justification::centred);
}

//==============================================================================
void PatternEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto p = e.position;
    if (laneArea().contains (p))
    {
        pushUndo();
        drag = e.mods.isPopupMenu() ? Drag::CCErase : Drag::CC;
        if (drag == Drag::CC && numControllerKinds() >= 5
            && std::none_of (ctls.begin(), ctls.end(), [this] (const Ctl& c) { return c.key == ccKey; }))
        {
            drag = Drag::None;
            undoStack.pop_back();
            if (onMessage) onMessage ("The Venom allows max 5 different controllers per pattern.");
            return;
        }
        lastCC = p;
        drawCC (p, p, drag == Drag::CCErase);
        return;
    }
    if (! gridArea().contains (p)) return;

    bool edge = false;
    const int hit = hitNote (p, edge);
    if (hit >= 0 && e.mods.isPopupMenu())
    {
        pushUndo();
        notes.erase (notes.begin() + hit);
        selected = -1;
        changed();
        return;
    }
    pushUndo();
    if (hit >= 0)
    {
        selected = dragNote = hit;
        auto& n = notes[(size_t) hit];
        origStart = n.start; origPitch = n.note;
        grabOffset = timeAt (p.x) - n.start;
        drag = edge ? Drag::Resize : Drag::Move;
    }
    else
    {
        const int t = snapDown (timeAt (p.x));
        if (t >= length) { undoStack.pop_back(); return; }
        notes.push_back ({ t, juce::jmin (juce::jmax (snap, 6), length - 1 - t), noteAt (p.y), newVel });
        selected = dragNote = (int) notes.size() - 1;
        drag = Drag::Resize;
        repaint();
    }
}

void PatternEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::CC || drag == Drag::CCErase)
    {
        drawCC (lastCC, e.position, drag == Drag::CCErase);
        lastCC = e.position;
        return;
    }
    if (dragNote < 0 || dragNote >= (int) notes.size()) return;
    auto& n = notes[(size_t) dragNote];
    if (drag == Drag::Move)
    {
        const int t = snapTime (timeAt (e.position.x) - grabOffset);
        n.start = juce::jlimit (0, juce::jmax (0, length - 1 - n.len), t);
        n.note = juce::jlimit (0, 127, origPitch + (noteAt (e.position.y) - noteAt (e.mouseDownPosition.y)));
    }
    else if (drag == Drag::Resize)
    {
        int end = snapTime (timeAt (e.position.x));
        if (end <= n.start) end = n.start + juce::jmax (snap, 6);
        n.len = juce::jlimit (1, length - 1 - n.start, end - n.start);
    }
    repaint();
}

void PatternEditor::mouseUp (const juce::MouseEvent&)
{
    if (drag != Drag::None) changed();
    drag = Drag::None;
    dragNote = -1;
}

void PatternEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    bool edge = false;
    const int hit = hitNote (e.position, edge);
    if (hit >= 0)
    {
        // the first click of the double-click already pushed an undo state
        notes.erase (notes.begin() + hit);
        selected = -1;
        changed();
    }
}

void PatternEditor::mouseMove (const juce::MouseEvent& e)
{
    bool edge = false;
    const int hit = gridArea().contains (e.position) ? hitNote (e.position, edge) : -1;
    setMouseCursor (hit < 0 ? (laneArea().contains (e.position) ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor)
                            : edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor);
}

void PatternEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    bool edge = false;
    const int hit = gridArea().contains (e.position) ? hitNote (e.position, edge) : -1;
    const int dir = w.deltaY > 0 ? 1 : -1;
    if (hit >= 0)
    {
        auto& n = notes[(size_t) hit];
        n.vel = juce::jlimit (1, 127, n.vel + dir * 6);
        selected = hit;
        if (onMessage) onMessage ("Velocity " + juce::String (n.vel));
        changed();
    }
    else if (e.mods.isCommandDown())   // Ctrl/Cmd + wheel = vertical zoom
    {
        const int centre = viewLo + viewSpan / 2;
        viewSpan = juce::jlimit (12, 72, viewSpan - dir * 4);
        viewLo = juce::jlimit (0, 128 - viewSpan, centre - viewSpan / 2);
        repaint();
    }
    else
    {
        viewLo = juce::jlimit (0, 128 - viewSpan, viewLo + dir * 2);
        repaint();
    }
}

bool PatternEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)) { undo(); return true; }
    if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && juce::isPositiveAndBelow (selected, (int) notes.size()))
    {
        pushUndo();
        notes.erase (notes.begin() + selected);
        selected = -1;
        changed();
        return true;
    }
    if ((k == juce::KeyPress::upKey || k == juce::KeyPress::downKey) && juce::isPositiveAndBelow (selected, (int) notes.size()))
    {
        pushUndo();
        auto& n = notes[(size_t) selected];
        n.note = juce::jlimit (0, 127, n.note + (k == juce::KeyPress::upKey ? (k.getModifiers().isShiftDown() ? 12 : 1)
                                                                          : (k.getModifiers().isShiftDown() ? -12 : -1)));
        changed();
        return true;
    }
    return false;
}

void PatternEditor::drawCC (juce::Point<float> from, juce::Point<float> to, bool erase)
{
    const int step = juce::jmax (6, snap / 2 > 0 ? juce::jmin (snap, 12) : 6);   // CC resolution: 1/32 or finer
    int t0 = timeAt (from.x), t1 = timeAt (to.x);
    float y0 = from.y, y1 = to.y;
    if (t1 < t0) { std::swap (t0, t1); std::swap (y0, y1); }
    t0 = (t0 / step) * step; t1 = (t1 / step) * step;

    for (int t = t0; t <= t1; t += step)
    {
        if (t >= length) break;
        ctls.erase (std::remove_if (ctls.begin(), ctls.end(), [&] (const Ctl& c) { return c.key == ccKey && c.time >= t && c.time < t + step; }),
                    ctls.end());
        if (! erase)
        {
            const float f = t1 == t0 ? 1.0f : (float) (t - t0) / (float) (t1 - t0);
            ctls.push_back ({ ccKey, t, valueAtY (y0 + (y1 - y0) * f) });
        }
    }
    std::sort (ctls.begin(), ctls.end(), [] (const Ctl& a, const Ctl& b) { return a.time < b.time; });
    repaint();
}
