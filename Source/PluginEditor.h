#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "ArpPage.h"
#include "LibraryPage.h"

/** One knob / menu / switch bound to a Venom parameter. */
class ParamControl : public juce::Component
{
public:
    ParamControl (VenomEditorProcessor&, venom::ModelType, int defIndex);
    void refresh();
    void resized() override;
    int cellsWide() const;

private:
    VenomEditorProcessor& proc;
    venom::ModelType type;
    int index;
    const venom::Def& def;
    juce::Label name;
    juce::Slider knob;
    juce::ComboBox combo;
    juce::ToggleButton toggle;
    bool updating = false;
    int shown = -99999;
};

/** A titled box of controls, e.g. "Env 1 (Amp)". */
class SectionBox : public juce::Component
{
public:
    SectionBox (const juce::String& title);
    void add (std::unique_ptr<ParamControl>);
    juce::Point<int> layoutFor (int maxWidth);    // returns size, positions children
    void paint (juce::Graphics&) override;
    std::vector<std::unique_ptr<ParamControl>> controls;
private:
    juce::String title;
};

/** A tab page: sections flowed left-to-right, scrollable. */
class PageComponent : public juce::Component
{
public:
    void addSection (std::unique_ptr<SectionBox>);
    int layoutForWidth (int width);
    void refresh();
    std::vector<std::unique_ptr<SectionBox>> sections;
};

class PlayerPanel : public juce::Component
{
public:
    explicit PlayerPanel (VenomEditorProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
private:
    void setOctave (int o);
    VenomEditorProcessor& proc;
    juce::Slider pitchWheel, modWheel, velocitySlider;
    juce::Label pitchLabel { {}, "Pitch" }, modLabel { {}, "Mod" }, velLabel { {}, "Velocity" };
    juce::TextButton octDown { "Oct -" }, octUp { "Oct +" }, panic { "Panic" };
    juce::Label octLabel;
    juce::MidiKeyboardComponent keyboard;
    int octave = 3;
};

/** Holds the whole UI at its logical size; the editor scales it for the zoom setting. */
struct ScaledContent : public juce::Component
{
    std::function<void()> onResize;
    std::function<void (juce::Graphics&)> onPaint;
    void resized() override { if (onResize) onResize(); }
    void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
};

class VenomEditorUI : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VenomEditorUI (VenomEditorProcessor&);
    ~VenomEditorUI() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshPorts();
    void connectSelected();
    void setMode (venom::ModelType, bool tellVenom);
    void choosePatch (int bank, int program);
    void refreshPatchBar();
    void buildPages();
    void layoutPages();
    void setStatus (const juce::String&);
    void layoutContent();
    void paintContent (juce::Graphics&);
    void applyZoom (int percent);
    float zoom() const { return (float) proc.uiZoomPercent.load() / 100.0f; }

    ScaledContent content;
    juce::ComboBox zoomBox;
    juce::ToggleButton showKeysToggle { "Keyboard" };
    juce::ToggleButton followToggle { "Follow Venom" };
    ArpPage* arpPage = nullptr;   // owned by tabs
    LibraryPage* libraryPage = nullptr;
    juce::TextButton patchMenuButton { "Patch..." };
    std::unique_ptr<juce::FileChooser> fileChooser;
    void showPatchMenu();
    bool applyingZoom = false;
    static constexpr int kMinW = 760, kMinH = 520, kMaxW = 2400, kMaxH = 1800;

    VenomEditorProcessor& proc;
    venom::ModelType uiMode = venom::ModelType::Single;

    juce::ComboBox inBox, outBox, channelBox;
    juce::TextButton rescanButton { "Rescan" }, connectButton { "Connect" };

    juce::TextButton singleButton { "Single" }, multiButton { "Multi" };
    juce::ComboBox bankBox, programBox;
    juce::TextButton prevButton { "<" }, nextButton { ">" };
    juce::TextButton fetchButton { "Fetch" }, sendButton { "Send" };
    juce::TextButton fetchGlobalButton { "Read Global" };
    juce::Label nameLabel { {}, "Name" }, nameEditor, statusLabel, monitorLabel;
    juce::ToggleButton forwardToggle { "Play Venom from this track" };
    juce::ToggleButton sendOnLoadToggle { "Send patch when project loads" };

    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::vector<std::pair<PageComponent*, juce::Viewport*>> pages;   // owned by tabs
    PlayerPanel player;

    juce::Array<juce::MidiDeviceInfo> inputs, outputs;
    juce::String transientStatus;
    int transientTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VenomEditorUI)
};
