#include "ArpPage.h"
#include <map>

using venom::ArpEvent;

namespace
{
    const juce::Colour kAccent { 0xff8fd14f };
    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3) + " (" + juce::String (n) + ")"; }
}

//==============================================================================
juce::ComboBox& ArpPage::makeCombo (juce::ComboBox& c, const juce::String& tip)
{
    c.setTooltip (tip);
    addAndMakeVisible (c);
    return c;
}

ArpPage::ArpPage (VenomEditorProcessor& p) : proc (p)
{
    addAndMakeVisible (loadButton);
    addAndMakeVisible (fileLabel);
    fileLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    loadButton.onClick = [this] { chooseFile(); };

    for (auto* l : { &chanL, &startL, &lenL, &quantL, &modeL, &orderL, &rootL, &nameL, &slotL, &alsoL })
    {
        l->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
    }

    makeCombo (channelBox, "Which MIDI channel of the file to import (like the old control panel)");
    channelBox.addItem ("All", 1);
    for (int i = 1; i <= 16; ++i) channelBox.addItem (juce::String (i), i + 1);
    channelBox.setSelectedId (1, juce::dontSendNotification);

    makeCombo (startBox, "Bar of the MIDI file where the pattern starts (4/4)");
    for (int i = 1; i <= 64; ++i) startBox.addItem (juce::String (i), i);
    startBox.setSelectedId (1, juce::dontSendNotification);

    makeCombo (countBox, "Pattern length: up to 8 quarter notes or 16 eighth notes (2 bars max)");
    for (int i = 1; i <= 16; ++i) countBox.addItem (juce::String (i), i);
    countBox.setSelectedId (8, juce::dontSendNotification);
    makeCombo (unitBox, "Length units");
    unitBox.addItem ("quarters", 1);
    unitBox.addItem ("eighths", 2);
    unitBox.setSelectedId (1, juce::dontSendNotification);

    makeCombo (quantBox, "Snap note timing to a grid");
    quantBox.addItem ("Off", 1); quantBox.addItem ("1/32", 2); quantBox.addItem ("1/16", 3); quantBox.addItem ("1/8", 4);
    quantBox.addItem ("1/16 triplet", 5); quantBox.addItem ("1/8 triplet", 6);
    quantBox.setSelectedId (1, juce::dontSendNotification);

    addAndMakeVisible (ccToggle);
    ccToggle.setToggleState (true, juce::dontSendNotification);

    for (auto* c : { &channelBox, &startBox, &countBox, &unitBox, &quantBox })
        c->onChange = [this] { if (! updating) reimport(); };
    unitBox.onChange = [this]
    {
        if (updating) return;
        const int maxCount = unitBox.getSelectedId() == 1 ? 8 : 16;
        if (countBox.getSelectedId() > maxCount) countBox.setSelectedId (maxCount, juce::dontSendNotification);
        reimport();
    };
    ccToggle.onClick = [this] { reimport(); };

    makeCombo (modeBox, "Phrase: transposes with the key you play. Drum: plays as recorded. Standard: classic arp");
    modeBox.addItem ("Standard", 1); modeBox.addItem ("Phrase", 2); modeBox.addItem ("Drum", 3);
    modeBox.onChange = [this] { if (! updating) proc.arpHeader.mode = modeBox.getSelectedId() - 1; };

    makeCombo (orderBox, "Note order (Standard mode)");
    for (auto s : { "Up", "Down", "Up/Down Excl.", "Up/Down Incl.", "Down/Up Excl.", "Down/Up Incl.", "Chord" })
        orderBox.addItem (s, orderBox.getNumItems() + 1);
    orderBox.onChange = [this] { if (! updating) proc.arpHeader.noteOrder = orderBox.getSelectedId() - 1; };

    makeCombo (rootBox, "Phrase mode: playing this key plays the pattern untransposed");
    for (int n = 0; n < 128; ++n) rootBox.addItem (noteName (n), n + 1);
    rootBox.onChange = [this] { if (! updating) { proc.arpHeader.rootNote = rootBox.getSelectedId() - 1; updateInfo(); } };
    addAndMakeVisible (lowestButton);
    lowestButton.setTooltip ("Set the root note to the lowest note in the pattern");
    lowestButton.onClick = [this]
    {
        int lo = 128;
        for (auto& e : proc.arpEvents) if (e.type == ArpEvent::Note && e.b > 0) lo = juce::jmin (lo, e.a);
        if (lo < 128) rootBox.setSelectedId (lo + 1);
    };

    addAndMakeVisible (nameEditor);
    nameEditor.setEditable (true);
    nameEditor.setColour (juce::Label::outlineColourId, juce::Colours::grey);
    nameEditor.onTextChange = [this] { proc.arpHeader.name = nameEditor.getText().substring (0, 10); nameEditor.setText (proc.arpHeader.name, juce::dontSendNotification); };

    makeCombo (slotBankBox, "Pattern bank. Only bank B can be written; A is factory");
    slotBankBox.addItem ("A", 1); slotBankBox.addItem ("B", 2);
    slotBankBox.setSelectedId (2, juce::dontSendNotification);
    makeCombo (slotBox, "Pattern number");
    for (int n = 0; n < 128; ++n) slotBox.addItem (juce::String (n + 1).paddedLeft ('0', 3), n + 1);
    slotBox.onChange = [this] { if (! updating) proc.arpHeader.number = slotBox.getSelectedId() - 1; };

    makeCombo (targetBox, "Also load the pattern into an edit buffer so you can hear it right away");
    targetBox.addItem ("Nothing", 1); targetBox.addItem ("Single", 2);
    for (int k = 1; k <= 4; ++k) targetBox.addItem ("Multi part " + juce::String (k), 2 + k);
    targetBox.setSelectedId (2, juce::dontSendNotification);

    addAndMakeVisible (storeToggle);
    storeToggle.setToggleState (true, juce::dontSendNotification);
    storeToggle.setTooltip ("Write the pattern into the selected Bank B slot (overwrites it)");
    addAndMakeVisible (pointToggle);
    pointToggle.setToggleState (true, juce::dontSendNotification);
    pointToggle.setTooltip ("Set the Single (or Multi part) arpeggiator to this pattern, in Pattern mode, and switch it on");

    for (auto* b : { &sendButton, &readButton, &readCurrentButton, &exportButton }) addAndMakeVisible (b);
    readButton.setTooltip ("Read the pattern stored in the selected slot (A or B)");
    readCurrentButton.setTooltip ("Read the pattern the Venom's current Single (or the selected Multi part) is using");
    readCurrentButton.onClick = [this]
    {
        proc.arpDirty = false;
        const int t = targetBox.getSelectedId() - 2;
        proc.arpFollowPart = t >= 1 ? t : 1;
        proc.readCurrentArp();
    };
    targetBox.onChange = [this] { const int t = targetBox.getSelectedId() - 2; if (t >= 1) proc.arpFollowPart = t; };
    sendButton.setColour (juce::TextButton::buttonColourId, kAccent.darker (0.5f));
    sendButton.onClick = [this]
    {
        const bool store = storeToggle.getToggleState();
        if (store && slotBankBox.getSelectedId() != 2)
        {
            info.setText ("Bank A is read-only - choose bank B to store a pattern.", juce::dontSendNotification);
            return;
        }
        proc.arpHeader.number = slotBox.getSelectedId() - 1;
        proc.sendArpPattern (store, targetBox.getSelectedId() - 2, pointToggle.getToggleState());
    };
    readButton.onClick = [this] { proc.arpDirty = false; proc.readArpPattern (slotBankBox.getSelectedId() - 1, slotBox.getSelectedId() - 1); };
    exportButton.onClick = [this] { exportFile(); };

    addAndMakeVisible (info);
    info.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible (help);
    help.setFont (juce::Font (11.5f));
    help.setColour (juce::Label::textColourId, juce::Colours::grey);
    help.setText ("Editor: click = add note, drag = move, drag right edge = length, right-click/double-click = delete, "
                  "mouse wheel on a note = velocity, wheel = scroll pitch, up/down keys = transpose selected note, Ctrl+Z = undo. "
                  "Bottom lane: drag to draw the chosen controller, right-drag to erase.  Tip: a phrase pattern is max 2 bars (8 quarters / 16 eighths) at 96 ppq. Set the arp Mode to Phrase "
                  "and hold one key: the pattern plays transposed from the Root note. Store the Single on the Venom "
                  "to keep the arp settings.", juce::dontSendNotification);
    help.setJustificationType (juce::Justification::topLeft);

    // --- editor toolbar ---
    for (auto* l : { &snapL, &ccL, &velL }) { l->setJustificationType (juce::Justification::centredRight); addAndMakeVisible (l); }
    makeCombo (snapBox, "Grid for adding / moving notes");
    snapBox.addItem ("1/4", 96); snapBox.addItem ("1/8", 48); snapBox.addItem ("1/16", 24); snapBox.addItem ("1/32", 12);
    snapBox.addItem ("1/8T", 32); snapBox.addItem ("1/16T", 16); snapBox.addItem ("Off", 1);
    snapBox.setSelectedId (24, juce::dontSendNotification);
    snapBox.onChange = [this] { roll.setSnap (snapBox.getSelectedId()); };

    makeCombo (ccBox, "Which controller the bottom lane draws (max 5 different per pattern)");
    ccBox.addItem ("Mod Wheel (CC1)", 1);
    ccBox.addItem ("Pitch Bend", PatternEditor::kBend);
    for (auto [n, s] : std::initializer_list<std::pair<int, const char*>> {
             { 2, "Breath" }, { 7, "Volume" }, { 10, "Pan" }, { 11, "Expression" }, { 64, "Sustain" },
             { 71, "Resonance" }, { 74, "Cutoff" } })
        ccBox.addItem (juce::String (s) + " (CC" + juce::String (n) + ")", n);
    ccBox.addSeparator();
    for (int n = 1; n < 120; ++n)
        if (n != 1 && n != 2 && n != 7 && n != 10 && n != 11 && n != 64 && n != 71 && n != 74 && n != 32)
            ccBox.addItem ("CC " + juce::String (n), n + 2000);
    ccBox.setSelectedId (1, juce::dontSendNotification);
    ccBox.onChange = [this] { const int id = ccBox.getSelectedId(); roll.setControllerKey (id > 2000 ? id - 2000 : id); };

    velSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    velSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 34, 20);
    velSlider.setRange (1, 127, 1);
    velSlider.setValue (100, juce::dontSendNotification);
    velSlider.onValueChange = [this] { roll.setNewVelocity ((int) velSlider.getValue()); };
    addAndMakeVisible (velSlider);

    for (auto* b : { &clearCCButton, &undoButton, &clearAllButton }) addAndMakeVisible (b);
    clearCCButton.onClick  = [this] { roll.clearController(); };
    undoButton.onClick     = [this] { roll.undo(); };
    clearAllButton.onClick = [this] { roll.clearAll(); };
    clearAllButton.setTooltip ("Start an empty pattern (Undo brings it back)");

    roll.onChange  = [this] { editorChanged(); };
    roll.onMessage = [this] (const juce::String& s) { info.setText (s, juce::dontSendNotification); };
    addAndMakeVisible (roll);
    refreshFromProcessor();
}

ArpPage::~ArpPage() = default;

void ArpPage::refreshFromProcessor()
{
    const juce::ScopedValueSetter<bool> svs (updating, true);
    auto& h = proc.arpHeader;
    modeBox.setSelectedId (h.mode + 1, juce::dontSendNotification);
    orderBox.setSelectedId (h.noteOrder + 1, juce::dontSendNotification);
    rootBox.setSelectedId (h.rootNote + 1, juce::dontSendNotification);
    nameEditor.setText (h.name, juce::dontSendNotification);
    slotBox.setSelectedId (h.number + 1, juce::dontSendNotification);
    slotBankBox.setSelectedId (h.bank + 1, juce::dontSendNotification);
    fileLabel.setText (proc.arpSource.isEmpty() ? "No pattern loaded" : proc.arpSource, juce::dontSendNotification);
    roll.load (proc.arpEvents, proc.arpLengthTicks);
    roll.setRoot (h.rootNote);
    updateInfo();
}

void ArpPage::editorChanged()
{
    proc.arpEvents = roll.toEvents();
    proc.arpDirty = true;
    if (! proc.arpSource.endsWith ("(edited)")) proc.arpSource << "  (edited)";
    fileLabel.setText (proc.arpSource, juce::dontSendNotification);
    updateInfo();
}

void ArpPage::updateInfo()
{
    roll.setRoot (proc.arpHeader.rootNote);
    info.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    if (proc.arpEvents.empty()) { info.setText ("Load a MIDI file, read a pattern from the Venom, or click in the grid to draw notes.", juce::dontSendNotification); return; }
    int notes = 0, other = 0;
    for (auto& e : proc.arpEvents)
    {
        if (e.type != ArpEvent::Note) ++other;
        else if (e.b > 0) ++notes;
    }
    const int bytes = (int) proc.arpEvents.size() * 4 + 4;
    if (bytes > venom::kMaxPatternBytes) info.setColour (juce::Label::textColourId, juce::Colours::orangered);
    info.setText (juce::String (notes) + " notes, " + juce::String (other) + " controller events, "
                  + juce::String (bytes) + " / 1024 bytes" + juce::String (bytes > venom::kMaxPatternBytes ? " - TOO BIG, the end will be cut (thin out the CC lane)" : "") + ", length " + juce::String (proc.arpLengthTicks / 96.0, 1) + " quarter notes",
                  juce::dontSendNotification);
}

void ArpPage::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a MIDI file for the Venom arpeggiator",
                                                   currentFile.existsAsFile() ? currentFile.getParentDirectory()
                                                                              : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                   "*.mid;*.midi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            currentFile = f;
            proc.arpHeader.name = f.getFileNameWithoutExtension().substring (0, 10);
            reimport();
            // default root: lowest note
            int lo = 128;
            for (auto& e : proc.arpEvents) if (e.type == ArpEvent::Note && e.b > 0) lo = juce::jmin (lo, e.a);
            if (lo < 128) proc.arpHeader.rootNote = lo;
            refreshFromProcessor();
        });
}

void ArpPage::reimport()
{
    if (! currentFile.existsAsFile())
    {
        proc.arpLengthTicks = juce::jlimit (24, 768, countBox.getSelectedId() * (unitBox.getSelectedId() == 2 ? 48 : 96));
        roll.setLength (proc.arpLengthTicks);
        editorChanged();
        return;
    }
    venom::ImportOptions o;
    o.channel = channelBox.getSelectedId() - 1;
    o.startBar = startBox.getSelectedId();
    o.eighths = unitBox.getSelectedId() == 2;
    o.lengthCount = countBox.getSelectedId();
    o.includeControllers = ccToggle.getToggleState();
    const int q[] = { 0, 12, 24, 48, 16, 32 };
    o.quantizeTicks = q[juce::jlimit (0, 5, quantBox.getSelectedId() - 1)];

    auto r = venom::importMidiFile (currentFile, o);
    proc.arpEvents = r.events;
    proc.arpDirty = r.ok;
    proc.arpLengthTicks = r.lengthTicks;
    proc.arpSource = currentFile.getFileName();
    roll.load (proc.arpEvents, proc.arpLengthTicks);
    fileLabel.setText (currentFile.getFileName() + (r.warnings.isEmpty() ? juce::String() : "   -   " + r.warnings.joinIntoString ("  ")),
                       juce::dontSendNotification);
    updateInfo();
}

void ArpPage::exportFile()
{
    if (proc.arpEvents.empty()) return;
    chooser = std::make_unique<juce::FileChooser> ("Export pattern as MIDI file",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                       .getChildFile (proc.arpHeader.name.trim() + ".mid"),
                                                   "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            f = f.withFileExtension ("mid");
            info.setText (venom::exportMidiFile (proc.arpEvents, f, proc.arpHeader.name) ? "Exported " + f.getFullPathName()
                                                                                         : "Could not write " + f.getFullPathName(),
                          juce::dontSendNotification);
        });
}

void ArpPage::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff26292d));
    g.setColour (juce::Colour (0xff3a3f46));
    for (int y : { 44, 80, 116 }) g.drawHorizontalLine (y, 8.0f, (float) getWidth() - 8.0f);
}

void ArpPage::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto row = r.removeFromTop (28);
    loadButton.setBounds (row.removeFromLeft (140).reduced (2));
    fileLabel.setBounds (row.reduced (6, 0));

    r.removeFromTop (8);
    row = r.removeFromTop (28);
    auto put = [&row] (juce::Component& c, int w) { c.setBounds (row.removeFromLeft (w).reduced (2)); };
    put (chanL, 60); put (channelBox, 70);
    put (startL, 70); put (startBox, 60);
    put (lenL, 56); put (countBox, 56); put (unitBox, 96);
    put (quantL, 66); put (quantBox, 110);
    row.removeFromLeft (10);
    put (ccToggle, 200);

    r.removeFromTop (8);
    row = r.removeFromTop (28);
    put (modeL, 46); put (modeBox, 100);
    put (orderL, 80); put (orderBox, 130);
    put (rootL, 76); put (rootBox, 110); put (lowestButton, 110);
    put (nameL, 50); put (nameEditor, 120);

    r.removeFromTop (8);
    row = r.removeFromTop (28);
    put (slotL, 90); put (slotBankBox, 60); put (slotBox, 76);
    put (storeToggle, 130);
    put (alsoL, 100); put (targetBox, 120);
    put (pointToggle, 150);
    put (sendButton, 130);

    r.removeFromTop (6);
    row = r.removeFromTop (26);
    exportButton.setBounds (row.removeFromRight (110).reduced (2));
    readButton.setBounds (row.removeFromRight (90).reduced (2));
    readCurrentButton.setBounds (row.removeFromRight (110).reduced (2));
    info.setBounds (row);
    help.setBounds (r.removeFromBottom (44));
    r.removeFromTop (4);
    row = r.removeFromTop (28);
    put (snapL, 40); put (snapBox, 76);
    put (ccL, 44); put (ccBox, 150); put (clearCCButton, 86);
    put (velL, 96); put (velSlider, 150);
    row.removeFromLeft (10);
    put (undoButton, 60); put (clearAllButton, 80);
    roll.setBounds (r.reduced (0, 4));
}
