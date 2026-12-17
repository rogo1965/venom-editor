// ArpPage.h — "Arp Patterns" tab: import a MIDI file as a Venom arpeggiator pattern
// (replaces the old M-Audio control panel / Vyzex Pattern Import), read patterns back, export to .mid.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PatternEditor.h"

class ArpPage : public juce::Component
{
public:
    explicit ArpPage (VenomEditorProcessor&);
    ~ArpPage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshFromProcessor();

private:
    void chooseFile();
    void reimport();
    void exportFile();
    void updateInfo();
    juce::ComboBox& makeCombo (juce::ComboBox&, const juce::String& tooltip);

    VenomEditorProcessor& proc;
    juce::File currentFile;
    std::unique_ptr<juce::FileChooser> chooser;

    // import
    juce::TextButton loadButton { "Load MIDI File..." };
    juce::Label fileLabel;
    juce::Label chanL { {}, "Channel" }, startL { {}, "Start bar" }, lenL { {}, "Length" }, quantL { {}, "Quantize" };
    juce::ComboBox channelBox, startBox, countBox, unitBox, quantBox;
    juce::ToggleButton ccToggle { "Include CC / pitch bend" };

    // header
    juce::Label modeL { {}, "Mode" }, orderL { {}, "Note order" }, rootL { {}, "Root note" }, nameL { {}, "Name" };
    juce::ComboBox modeBox, orderBox, rootBox;
    juce::TextButton lowestButton { "= lowest note" };
    juce::Label nameEditor;

    // send / read
    juce::Label slotL { {}, "Pattern slot" }, alsoL { {}, "Also load into" };
    juce::ComboBox slotBankBox, slotBox, targetBox;
    juce::ToggleButton storeToggle { "Store in Venom" }, pointToggle { "Set arp to use it" };
    juce::TextButton sendButton { "Send to Venom" }, readButton { "Read slot" }, readCurrentButton { "Read current" }, exportButton { "Export .mid..." };

    // editor toolbar
    juce::Label snapL { {}, "Snap" }, ccL { {}, "Draw" }, velL { {}, "New note vel." };
    juce::ComboBox snapBox, ccBox;
    juce::Slider velSlider;
    juce::TextButton clearCCButton { "Clear lane" }, undoButton { "Undo" }, clearAllButton { "Clear all" };
    void editorChanged();

    juce::Label info, help;
    PatternEditor roll;
    bool updating = false;
};
