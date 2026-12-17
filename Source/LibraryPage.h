// LibraryPage.h — "Library" tab: banks of Singles / Multis from the Venom or .syx files.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class SlotGrid : public juce::Component
{
public:
    explicit SlotGrid (VenomEditorProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    int selected = 0;
    std::function<void()> onSelect, onAudition;
private:
    int slotAt (juce::Point<int>) const;
    juce::Rectangle<int> cell (int i) const;
    VenomEditorProcessor& proc;
};

class LibraryPage : public juce::Component
{
public:
    explicit LibraryPage (VenomEditorProcessor&);
    void resized() override;
    void paint (juce::Graphics&) override;
    void refresh();

private:
    void fillBanks();
    void openFile();
    void saveBank();
    void saveSelected();
    void confirm (const juce::String& title, const juce::String& msg, std::function<void()> action);

    VenomEditorProcessor& proc;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ComboBox typeBox, bankBox;
    juce::TextButton getButton { "Get bank from Venom" }, sendButton { "Send bank to Venom" }, cancelButton { "Cancel" };
    juce::TextButton openButton { "Open .syx..." }, saveBankButton { "Save bank .syx..." }, saveOneButton { "Save selected .syx..." };
    juce::TextButton auditionButton { "Load into editor" }, fromEditorButton { "Editor -> slot" }, writeSlotButton { "Write slot to Venom" };
    juce::Label progress, selLabel, help;
    SlotGrid grid;
};
