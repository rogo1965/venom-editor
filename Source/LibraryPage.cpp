#include "LibraryPage.h"

using venom::ModelType;

namespace { const juce::Colour kAccent { 0xff8fd14f }; }

//==============================================================================
juce::Rectangle<int> SlotGrid::cell (int i) const
{
    const int cols = 8, rows = 16;
    const float w = (float) getWidth() / cols, h = (float) getHeight() / rows;
    const int c = i / rows, r = i % rows;     // column-major: 001-016 down the first column
    return juce::Rectangle<float> (c * w, r * h, w, h).toNearestInt().reduced (1);
}

int SlotGrid::slotAt (juce::Point<int> p) const
{
    for (int i = 0; i < 128; ++i) if (cell (i).contains (p)) return i;
    return -1;
}

void SlotGrid::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff17191c));
    const auto& lib = proc.library;
    g.setFont (juce::Font (12.0f));
    for (int i = 0; i < 128; ++i)
    {
        auto r = cell (i);
        const bool has = ! lib.slots[(size_t) i].empty();
        g.setColour (i == selected ? kAccent.darker (0.4f) : has ? juce::Colour (0xff2c3035) : juce::Colour (0xff202328));
        g.fillRect (r);
        g.setColour (i == selected ? juce::Colours::white : juce::Colours::grey);
        g.drawText (juce::String (i + 1).paddedLeft ('0', 3), r.removeFromLeft (30), juce::Justification::centredRight);
        g.setColour (has ? juce::Colours::white : juce::Colours::darkgrey);
        g.drawText (has ? lib.nameAt (i) : "-", r.reduced (5, 0), juce::Justification::centredLeft);
    }
}

void SlotGrid::mouseDown (const juce::MouseEvent& e)
{
    const int s = slotAt (e.getPosition());
    if (s >= 0) { selected = s; repaint(); if (onSelect) onSelect(); }
}

void SlotGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (slotAt (e.getPosition()) >= 0 && onAudition) onAudition();
}

//==============================================================================
LibraryPage::LibraryPage (VenomEditorProcessor& p) : proc (p), grid (p)
{
    for (auto* c : std::initializer_list<juce::Component*> { &typeBox, &bankBox, &getButton, &sendButton, &cancelButton,
             &openButton, &saveBankButton, &saveOneButton, &auditionButton, &fromEditorButton, &writeSlotButton,
             &progress, &selLabel, &help, &grid })
        addAndMakeVisible (c);

    typeBox.addItem ("Singles", 1);
    typeBox.addItem ("Multis", 2);
    typeBox.setSelectedId (proc.library.type == ModelType::Multi ? 2 : 1, juce::dontSendNotification);
    typeBox.onChange = [this] { fillBanks(); };
    fillBanks();

    getButton.setTooltip ("Read all 128 patches of the chosen bank from the Venom (Singles ~30 s, Multis ~2 min)");
    getButton.onClick = [this]
    {
        proc.libReadBank (typeBox.getSelectedId() == 2 ? ModelType::Multi : ModelType::Single, bankBox.getSelectedId() - 1);
    };
    sendButton.setTooltip ("Write every patch in this list into the chosen Venom bank (user banks only)");
    sendButton.onClick = [this]
    {
        const int bank = bankBox.getSelectedId() - 1;
        const auto t = proc.library.type;
        if (! venom::isWritableBank (t, bank)) { progress.setText ("Bank " + venom::bankName (t, bank) + " is factory memory: choose "
                                                                   + (t == ModelType::Multi ? "Multi B." : "C or D."), juce::dontSendNotification); return; }
        confirm ("Send bank to Venom", "This overwrites ALL patches in Venom bank " + venom::bankName (t, bank)
                 + " that have a patch in the list.\nTip: save that bank to a .syx file first.\n\nContinue?",
                 [this, bank] { proc.libWriteBank (bank); });
    };
    cancelButton.onClick = [this] { proc.libCancel(); };

    openButton.setTooltip ("Open a .syx file: one patch goes into the editor; a bank fills this list");
    openButton.onClick = [this] { openFile(); };
    saveBankButton.onClick = [this] { saveBank(); };
    saveOneButton.onClick = [this] { saveSelected(); };

    auditionButton.setTooltip ("Load the selected patch into the editor and the Venom's edit buffer (or double-click it)");
    auditionButton.onClick = [this] { proc.libAudition (grid.selected); };
    fromEditorButton.setTooltip ("Put the editor's current patch into the selected slot of this list");
    fromEditorButton.onClick = [this] { proc.libFromEditor (grid.selected); };
    writeSlotButton.setTooltip ("Store only the selected patch into the Venom: chosen bank, same number");
    writeSlotButton.onClick = [this]
    {
        const int bank = bankBox.getSelectedId() - 1, n = grid.selected;
        const auto t = proc.library.type;
        if (proc.library.slots[(size_t) n].empty()) return;
        if (! venom::isWritableBank (t, bank)) { progress.setText ("Bank " + venom::bankName (t, bank) + " is factory memory.", juce::dontSendNotification); return; }
        confirm ("Write slot", "Overwrite Venom " + venom::bankName (t, bank) + juce::String (n + 1).paddedLeft ('0', 3)
                 + " with \"" + proc.library.nameAt (n) + "\"?", [this, bank, n] { proc.libWriteSlot (n, bank, n); progress.setText ("Written.", juce::dontSendNotification); });
    };

    grid.onSelect   = [this] { refresh(); };
    grid.onAudition = [this] { proc.libAudition (grid.selected); };

    help.setFont (juce::Font (11.5f));
    help.setColour (juce::Label::textColourId, juce::Colours::grey);
    help.setText ("Double-click a patch to hear it (loads into the editor + Venom edit buffer; nothing is stored). "
                  "Writable banks: Singles C and D, Multis B. Files: standard .syx (edit-buffer or bank dumps, e.g. from Edisyn or a "
                  "SysEx librarian). Vyzex's own library format can't be read - export to .syx from Vyzex first.",
                  juce::dontSendNotification);
    help.setJustificationType (juce::Justification::topLeft);
    refresh();
}

void LibraryPage::fillBanks()
{
    const bool multi = typeBox.getSelectedId() == 2;
    bankBox.clear (juce::dontSendNotification);
    if (multi) { bankBox.addItem ("Multi A (factory)", 1); bankBox.addItem ("Multi B (user)", 2); bankBox.setSelectedId (2, juce::dontSendNotification); }
    else
    {
        bankBox.addItem ("A (factory)", 1); bankBox.addItem ("B (factory)", 2);
        bankBox.addItem ("C (user)", 3); bankBox.addItem ("D (user)", 4);
        bankBox.setSelectedId (3, juce::dontSendNotification);
    }
}

void LibraryPage::confirm (const juce::String& title, const juce::String& msg, std::function<void()> action)
{
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, title, msg, "Yes", "Cancel", this,
        juce::ModalCallbackFunction::create ([action] (int r) { if (r == 1) action(); }));
}

void LibraryPage::refresh()
{
    const auto& lib = proc.library;
    int count = 0;
    for (auto& s : lib.slots) if (! s.empty()) ++count;
    const bool busy = proc.libraryBusy();
    progress.setText (proc.libraryProgress.isNotEmpty() ? proc.libraryProgress
                      : (count == 0 ? juce::String ("Empty - get a bank from the Venom or open a .syx file")
                                    : lib.source + "  (" + juce::String (count) + " " + (lib.type == ModelType::Multi ? "Multis" : "Singles") + ")"),
                      juce::dontSendNotification);
    const int n = grid.selected;
    selLabel.setText ("Selected: " + juce::String (n + 1).paddedLeft ('0', 3) + " " + lib.nameAt (n), juce::dontSendNotification);
    for (auto* b : { &getButton, &sendButton, &openButton, &auditionButton, &fromEditorButton, &writeSlotButton })
        b->setEnabled (! busy);
    cancelButton.setEnabled (busy);
    grid.repaint();
}

void LibraryPage::openFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Open Venom SysEx file", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.syx");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        juce::String err;
        auto entries = venom::readSyxFile (f, err);
        if (entries.empty()) { progress.setText (err, juce::dontSendNotification); return; }

        if (entries.size() == 1)
        {
            proc.loadIntoEditor (entries[0].type, entries[0].data, true);
            progress.setText ("Loaded " + f.getFileName() + " into the editor and the Venom's edit buffer.", juce::dontSendNotification);
            return;
        }
        VenomEditorProcessor::Library lib;
        lib.type = entries[0].type;
        lib.source = f.getFileName();
        int next = 0, skipped = 0;
        for (auto& e : entries)
        {
            if (e.type != lib.type) { ++skipped; continue; }
            const int slot = e.number >= 0 ? e.number : next;
            if (slot < 128) lib.slots[(size_t) slot] = e.data;
            next = slot + 1;
        }
        proc.library = lib;
        proc.libraryProgress.clear();
        typeBox.setSelectedId (lib.type == ModelType::Multi ? 2 : 1, juce::dontSendNotification);
        fillBanks();
        refresh();
        if (skipped) progress.setText (progress.getText() + "  (" + juce::String (skipped) + " patches of the other type skipped)", juce::dontSendNotification);
    });
}

void LibraryPage::saveBank()
{
    const auto& lib = proc.library;
    std::vector<juce::MidiMessage> msgs;
    const int bank = bankBox.getSelectedId() - 1;
    for (int i = 0; i < 128; ++i)
        if (! lib.slots[(size_t) i].empty())
            msgs.push_back (lib.type == ModelType::Single ? venom::makeStoredSingleDump (bank, i, lib.slots[(size_t) i])
                                                          : venom::makeStoredMultiDump (bank, i, lib.slots[(size_t) i]));
    if (msgs.empty()) { progress.setText ("Nothing to save.", juce::dontSendNotification); return; }

    chooser = std::make_unique<juce::FileChooser> ("Save bank as .syx",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Venom bank " + venom::bankName (lib.type, bank) + ".syx"), "*.syx");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, msgs] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("syx");
        progress.setText (venom::writeSyxFile (f, msgs) ? "Saved " + f.getFullPathName() : "Could not write the file", juce::dontSendNotification);
    });
}

void LibraryPage::saveSelected()
{
    const auto& lib = proc.library;
    const auto& d = lib.slots[(size_t) grid.selected];
    if (d.empty()) return;
    auto msg = venom::makeDump (lib.type, d);
    chooser = std::make_unique<juce::FileChooser> ("Save patch as .syx",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (lib.nameAt (grid.selected).trim() + ".syx"), "*.syx");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [this, msg] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        f = f.withFileExtension ("syx");
        progress.setText (venom::writeSyxFile (f, { msg }) ? "Saved " + f.getFullPathName() : "Could not write the file", juce::dontSendNotification);
    });
}

void LibraryPage::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff26292d)); }

void LibraryPage::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto row = r.removeFromTop (28);
    auto put = [&row] (juce::Component& c, int w) { c.setBounds (row.removeFromLeft (w).reduced (2)); };
    put (typeBox, 90); put (bankBox, 140); put (getButton, 160); put (sendButton, 160); put (cancelButton, 70);
    progress.setBounds (row.reduced (6, 0));

    r.removeFromTop (4);
    row = r.removeFromTop (28);
    put (openButton, 110); put (saveBankButton, 130); put (saveOneButton, 150);
    row.removeFromLeft (16);
    put (auditionButton, 130); put (fromEditorButton, 110); put (writeSlotButton, 150);
    selLabel.setBounds (row.reduced (6, 0));

    help.setBounds (r.removeFromBottom (32));
    grid.setBounds (r.reduced (0, 6));
}
