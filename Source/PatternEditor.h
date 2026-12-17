// PatternEditor.h — piano-roll editor for Venom arp patterns (2 bars max, 96 ppq) with a controller lane.
//
// Notes:   click empty space = add note (drag right to set its length)
//          drag a note = move it (time + pitch)     drag its right edge = change length
//          right-click / double-click / Delete = remove      mouse wheel over a note = velocity
//          mouse wheel over empty space = scroll pitch      Ctrl+Z = undo
// CC lane: drag = draw values for the selected controller      right-drag = erase
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "VenomArp.h"

class PatternEditor : public juce::Component, public juce::SettableTooltipClient
{
public:
    struct Note { int start, len, note, vel; };
    struct Ctl  { int key, time, value; };       // key: CC number, or kBend for pitch bend (0..16383)
    static constexpr int kBend = 1000;

    PatternEditor();

    void load (const std::vector<venom::ArpEvent>&, int lengthTicks);   // replaces content, clears undo
    std::vector<venom::ArpEvent> toEvents() const;
    void setLength (int ticks);
    void setRoot (int n)          { root = n; repaint(); }
    void setSnap (int ticks)      { snap = juce::jmax (1, ticks); }
    void setControllerKey (int k) { ccKey = k; repaint(); }
    void setNewVelocity (int v)   { newVel = juce::jlimit (1, 127, v); }
    void clearController();
    void clearAll();
    void undo();
    int  numControllerKinds() const;

    std::function<void()> onChange;
    std::function<void (const juce::String&)> onMessage;

    void paint (juce::Graphics&) override;
    void resized() override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::Rectangle<float> gridArea() const;
    juce::Rectangle<float> laneArea() const;
    juce::Rectangle<float> noteRect (const Note&) const;
    float xFor (int t) const;
    int   timeAt (float x) const;
    float yFor (int note) const;
    int   noteAt (float y) const;
    int   snapTime (int t) const { return snap <= 1 ? t : (int) std::floor ((double) t / snap + 0.5) * snap; }
    int   snapDown (int t) const { return snap <= 1 ? t : (t / snap) * snap; }
    int   hitNote (juce::Point<float>, bool& onEdge) const;
    void  pushUndo();
    void  changed();
    void  drawCC (juce::Point<float> from, juce::Point<float> to, bool erase);
    int   valueAtY (float y) const;

    std::vector<Note> notes;
    std::vector<Ctl> ctls;
    std::vector<std::pair<std::vector<Note>, std::vector<Ctl>>> undoStack;
    int length = 768, root = 60, snap = 24, ccKey = 1, newVel = 100;
    int viewLo = 42, viewSpan = 30;

    enum class Drag { None, Move, Resize, CC, CCErase };
    Drag drag = Drag::None;
    int dragNote = -1, origStart = 0, origPitch = 0, grabOffset = 0;
    juce::Point<float> lastCC;
    int selected = -1;
};
