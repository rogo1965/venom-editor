#include "PluginEditor.h"
#include <map>

using venom::ModelType;
using venom::Kind;

namespace
{
    const juce::Colour kBg     { 0xff1d1f22 };
    const juce::Colour kPanel  { 0xff26292d };
    const juce::Colour kBox    { 0xff2c3035 };
    const juce::Colour kAccent { 0xff8fd14f };   // Venom green
    constexpr int kCellW = 80, kCellH = 96;

    juce::Font makeFont (float size, bool bold = false)
    {
       #if JUCE_MAJOR_VERSION >= 8
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
       #else
        return juce::Font (size, bold ? juce::Font::bold : juce::Font::plain);
       #endif
    }

    bool isMultiTab (const juce::String& tab) { return tab.startsWith ("Multi"); }
}

//==============================================================================
ParamControl::ParamControl (VenomEditorProcessor& p, ModelType t, int i)
    : proc (p), type (t), index (i), def (p.model (t).defs[i])
{
    name.setText (def.label, juce::dontSendNotification);
    name.setJustificationType (juce::Justification::centred);
    name.setFont (makeFont (11.5f));
    name.setMinimumHorizontalScale (0.7f);
    addAndMakeVisible (name);

    if (def.kind == Kind::Choice)
    {
        for (int k = 0; k < def.numChoices; ++k)
            combo.addItem (juce::String (def.choices[k]).trim() + (def.numChoices > 40 ? " (" + juce::String (k) + ")" : ""), k + 1);
        combo.onChange = [this]
        {
            if (! updating && combo.getSelectedId() > 0)
            {
                proc.beginGesture (type, index);
                proc.setValue (type, index, combo.getSelectedId() - 1);
                proc.endGesture (type, index);
            }
        };
        addAndMakeVisible (combo);
    }
    else if (def.kind == Kind::Bool)
    {
        toggle.setButtonText ({});
        toggle.onClick = [this]
        {
            if (updating) return;
            proc.beginGesture (type, index);
            proc.setValue (type, index, toggle.getToggleState() ? 1 : 0);
            proc.endGesture (type, index);
        };
        addAndMakeVisible (toggle);
    }
    else
    {
        knob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::TextBoxBelow, false, kCellW - 8, 18);
        knob.setRange (def.min, def.max, 1);
        knob.setColour (juce::Slider::rotarySliderFillColourId, kAccent);
        knob.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff4a4f57));
        knob.setColour (juce::Slider::thumbColourId, juce::Colours::white);
        knob.setDoubleClickReturnValue (true, p.model (t).defaultValue (i));
        const auto* d = &def;
        knob.textFromValueFunction = [d] (double v) { return venom::VenomModel::display (*d, juce::roundToInt (v)); };
        knob.valueFromTextFunction = [d] (const juce::String& s) { return (double) (s.getIntValue() + d->offset); };
        knob.updateText();
        knob.onDragStart  = [this] { proc.beginGesture (type, index); };
        knob.onDragEnd    = [this] { proc.endGesture (type, index); };
        knob.onValueChange = [this] { if (! updating) proc.setValue (type, index, (int) knob.getValue()); };
        addAndMakeVisible (knob);
    }
    refresh();
}

int ParamControl::cellsWide() const { return def.kind == Kind::Choice ? 2 : 1; }

void ParamControl::refresh()
{
    const int v = proc.getValue (type, index);
    if (v == shown) return;
    shown = v;
    const juce::ScopedValueSetter<bool> svs (updating, true);
    if (def.kind == Kind::Choice)      combo.setSelectedId (v + 1, juce::dontSendNotification);
    else if (def.kind == Kind::Bool)   toggle.setToggleState (v != 0, juce::dontSendNotification);
    else if (! knob.isMouseButtonDown()) knob.setValue (v, juce::dontSendNotification);
}

void ParamControl::resized()
{
    auto r = getLocalBounds().reduced (3);
    name.setBounds (r.removeFromTop (16));
    if (def.kind == Kind::Choice)    combo.setBounds (r.withSizeKeepingCentre (r.getWidth(), 24));
    else if (def.kind == Kind::Bool) toggle.setBounds (r.withSizeKeepingCentre (26, 26));
    else                             knob.setBounds (r);
}

//==============================================================================
SectionBox::SectionBox (const juce::String& t) : title (t) { setName (t); }

void SectionBox::add (std::unique_ptr<ParamControl> c)
{
    addAndMakeVisible (*c);
    controls.push_back (std::move (c));
}

juce::Point<int> SectionBox::layoutFor (int maxWidth)
{
    int totalCells = 0;
    for (auto& c : controls) totalCells += c->cellsWide();
    const int maxCells = juce::jmax (2, (maxWidth - 12) / kCellW);
    const int rowCells = juce::jmin (totalCells, maxCells);

    int x = 0, y = 0;
    for (auto& c : controls)
    {
        const int w = c->cellsWide();
        if (x + w > rowCells) { x = 0; ++y; }
        c->setBounds (6 + x * kCellW, 22 + y * kCellH, w * kCellW, kCellH);
        x += w;
    }
    const int width = juce::jmax (rowCells * kCellW + 12, 120);
    return { width, 22 + (y + 1) * kCellH + 6 };
}

void SectionBox::paint (juce::Graphics& g)
{
    g.setColour (kBox);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 5.0f);
    g.setColour (kAccent);
    g.setFont (makeFont (13.0f, true));
    g.drawText (title, 8, 3, getWidth() - 16, 16, juce::Justification::centredLeft);
}

//==============================================================================
void PageComponent::addSection (std::unique_ptr<SectionBox> s)
{
    addAndMakeVisible (*s);
    sections.push_back (std::move (s));
}

int PageComponent::layoutForWidth (int width)
{
    int x = 6, y = 6, rowH = 0;
    for (auto& s : sections)
    {
        auto size = s->layoutFor (width - 12);
        if (x > 6 && x + size.x > width - 6) { x = 6; y += rowH + 6; rowH = 0; }
        s->setBounds (x, y, size.x, size.y);
        x += size.x + 6;
        rowH = juce::jmax (rowH, size.y);
    }
    const int h = y + rowH + 6;
    setSize (width, h);
    return h;
}

void PageComponent::refresh()
{
    for (auto& s : sections)
        for (auto& c : s->controls) c->refresh();
}

//==============================================================================
PlayerPanel::PlayerPanel (VenomEditorProcessor& p)
    : proc (p), keyboard (p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    for (auto* s : { &pitchWheel, &modWheel })
    {
        s->setSliderStyle (juce::Slider::LinearBarVertical);
        s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s->setColour (juce::Slider::trackColourId, kAccent.withAlpha (0.6f));
        addAndMakeVisible (s);
    }
    pitchWheel.setRange (-8192, 8191, 1);
    pitchWheel.setValue (0, juce::dontSendNotification);
    pitchWheel.onValueChange = [this] { proc.sendToVenom (juce::MidiMessage::pitchWheel (1, (int) pitchWheel.getValue() + 8192)); };
    pitchWheel.onDragEnd = [this] { pitchWheel.setValue (0); };
    modWheel.setRange (0, 127, 1);
    modWheel.onValueChange = [this] { proc.sendToVenom (juce::MidiMessage::controllerEvent (1, 1, (int) modWheel.getValue())); };

    velocitySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    velocitySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 36, 20);
    velocitySlider.setRange (1, 127, 1);
    velocitySlider.setValue (proc.velocity.load(), juce::dontSendNotification);
    velocitySlider.onValueChange = [this] { proc.velocity = (int) velocitySlider.getValue(); };
    addAndMakeVisible (velocitySlider);

    for (auto* l : { &pitchLabel, &modLabel, &velLabel, &octLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setFont (makeFont (12.0f));
        addAndMakeVisible (l);
    }
    octDown.onClick = [this] { setOctave (octave - 1); };
    octUp.onClick   = [this] { setOctave (octave + 1); };
    panic.onClick   = [this] { proc.allNotesOff(); };
    addAndMakeVisible (octDown);
    addAndMakeVisible (octUp);
    addAndMakeVisible (panic);

    keyboard.setKeyWidth (22.0f);
    keyboard.setAvailableRange (24, 108);
    keyboard.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccent);
    keyboard.setWantsKeyboardFocus (true);
    addAndMakeVisible (keyboard);
    setOctave (octave);
}

void PlayerPanel::setOctave (int o)
{
    octave = juce::jlimit (1, 7, o);
    keyboard.setLowestVisibleKey (octave * 12 + 12);
    keyboard.setKeyPressBaseOctave (octave + 1);
    octLabel.setText ("C" + juce::String (octave - 1), juce::dontSendNotification); // Ableton naming (C3 = 60)
}

void PlayerPanel::paint (juce::Graphics& g)
{
    g.setColour (kPanel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
}

void PlayerPanel::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto wheels = r.removeFromLeft (80);
    auto labels = wheels.removeFromBottom (16);
    pitchLabel.setBounds (labels.removeFromLeft (40));
    modLabel.setBounds (labels);
    pitchWheel.setBounds (wheels.removeFromLeft (40).reduced (6, 0));
    modWheel.setBounds (wheels.reduced (6, 0));
    r.removeFromLeft (8);
    auto controls = r.removeFromLeft (150);
    velLabel.setBounds (controls.removeFromTop (16));
    velocitySlider.setBounds (controls.removeFromTop (24));
    controls.removeFromTop (6);
    auto octRow = controls.removeFromTop (26);
    octDown.setBounds (octRow.removeFromLeft (50));
    octUp.setBounds (octRow.removeFromRight (50));
    octLabel.setBounds (octRow);
    controls.removeFromTop (6);
    panic.setBounds (controls.removeFromTop (26));
    r.removeFromLeft (8);
    keyboard.setKeyWidth (juce::jmax (16.0f, (float) r.getWidth() / 49.0f)); // 49 white keys in C1..C8
    keyboard.setBounds (r);
}

//==============================================================================
VenomEditorUI::VenomEditorUI (VenomEditorProcessor& p)
    : AudioProcessorEditor (p), proc (p), player (p)
{
    for (auto* c : std::initializer_list<juce::Component*> {
             &inBox, &outBox, &channelBox, &rescanButton, &connectButton,
             &singleButton, &multiButton, &bankBox, &programBox, &prevButton, &nextButton,
             &fetchButton, &sendButton, &fetchGlobalButton, &nameLabel, &nameEditor,
             &statusLabel, &monitorLabel, &forwardToggle, &sendOnLoadToggle, &tabs, &player,
             &zoomBox, &showKeysToggle, &followToggle, &patchMenuButton })
        content.addAndMakeVisible (c);
    addAndMakeVisible (content);
    content.onResize = [this] { layoutContent(); };
    content.onPaint  = [this] (juce::Graphics& g) { paintContent (g); };

    // --- window zoom + keyboard show/hide ---
    for (int z : { 60, 70, 80, 90, 100, 110, 125, 150, 175, 200 })
        zoomBox.addItem ("Zoom " + juce::String (z) + "%", z);
    zoomBox.setSelectedId (proc.uiZoomPercent.load(), juce::dontSendNotification);
    zoomBox.setTooltip ("Scale the whole window. Drag the bottom-right corner to resize.");
    zoomBox.onChange = [this] { applyZoom (zoomBox.getSelectedId()); };
    showKeysToggle.setToggleState (true, juce::dontSendNotification);
    showKeysToggle.setTooltip ("Show / hide the on-screen keyboard to get more room for the editor");
    showKeysToggle.onClick = [this] { layoutContent(); };
    followToggle.setToggleState (proc.followVenom.load(), juce::dontSendNotification);
    followToggle.setTooltip ("When you change the patch on the Venom itself, the editor re-reads it (and its arp pattern) automatically");
    followToggle.onClick = [this] { proc.followVenom = followToggle.getToggleState(); };

    // --- connection ---
    inBox.setTextWhenNothingSelected ("MIDI In (from Venom)");
    outBox.setTextWhenNothingSelected ("MIDI Out (to Venom)");
    channelBox.addItem ("Auto", 100);
    for (int ch = 1; ch <= 16; ++ch) channelBox.addItem ("Ch " + juce::String (ch), ch);
    channelBox.setSelectedId (proc.autoChannel.load() ? 100 : proc.midiChannel.load(), juce::dontSendNotification);
    channelBox.setTooltip ("MIDI channel for the keyboard/track notes. Auto = the Venom's Global MIDI channel.");
    channelBox.onChange = [this]
    {
        const int id = channelBox.getSelectedId();
        proc.autoChannel = (id == 100);
        if (id == 100) proc.fetch (ModelType::Global);
        else proc.midiChannel = id;
    };
    rescanButton.onClick  = [this] { refreshPorts(); };
    connectButton.onClick = [this] { connectSelected(); };

    // --- mode + patch browser ---
    singleButton.setClickingTogglesState (false);
    multiButton.setClickingTogglesState (false);
    singleButton.onClick = [this] { setMode (ModelType::Single, true); };
    multiButton.onClick  = [this] { setMode (ModelType::Multi, true); };
    singleButton.setTooltip ("Put the Venom in Single mode and edit the Single patch");
    multiButton.setTooltip ("Put the Venom in Multi mode and edit the Multi (4 parts, FX)");

    for (int n = 0; n < 128; ++n) programBox.addItem (juce::String (n + 1).paddedLeft ('0', 3), n + 1);
    bankBox.onChange    = [this] { choosePatch (bankBox.getSelectedId() - 1, programBox.getSelectedId() - 1); };
    programBox.onChange = [this] { choosePatch (bankBox.getSelectedId() - 1, programBox.getSelectedId() - 1); };
    auto step = [this] (int dir)
    {
        const int k = uiMode == ModelType::Multi ? 1 : 0, nb = uiMode == ModelType::Multi ? 2 : 4;
        int b = proc.currentBank[k], n = proc.currentProgram[k] + dir;
        if (n > 127) { n = 0;   b = (b + 1) % nb; }
        if (n < 0)   { n = 127; b = (b + nb - 1) % nb; }
        choosePatch (b, n);
    };
    prevButton.onClick = [step] { step (-1); };
    nextButton.onClick = [step] { step (+1); };

    fetchButton.setTooltip ("Read the Venom's current Single/Multi into the editor");
    sendButton.setTooltip ("Write the editor's Single/Multi into the Venom's edit buffer (store it on the Venom to keep it)");
    fetchGlobalButton.setTooltip ("Read the Venom's Global settings (MIDI channel etc.)");
    fetchButton.onClick = [this] { proc.fetch (uiMode); setStatus ("Requested " + juce::String (uiMode == ModelType::Multi ? "Multi" : "Single") + "..."); };
    sendButton.onClick  = [this] { proc.send (uiMode); setStatus ("Sent to the Venom's edit buffer - store it on the Venom to keep it."); };
    fetchGlobalButton.onClick = [this] { proc.fetch (ModelType::Global); setStatus ("Requested Global settings..."); };

    nameEditor.setEditable (true);
    nameEditor.setColour (juce::Label::outlineColourId, juce::Colours::grey);
    nameEditor.onTextChange = [this] { proc.setPatchName (uiMode, nameEditor.getText().substring (0, 10)); };

    forwardToggle.setToggleState (proc.forwardTrackMidi.load(), juce::dontSendNotification);
    forwardToggle.onClick = [this] { proc.forwardTrackMidi = forwardToggle.getToggleState(); };
    sendOnLoadToggle.setToggleState (proc.sendPatchOnLoad.load(), juce::dontSendNotification);
    sendOnLoadToggle.onClick = [this] { proc.sendPatchOnLoad = sendOnLoadToggle.getToggleState(); };

    monitorLabel.setFont (makeFont (11.0f));
    monitorLabel.setColour (juce::Label::textColourId, juce::Colours::grey);

    proc.onModelChanged = [this] (ModelType t)
    {
        if (t != ModelType::Global && t != uiMode) setMode (t, false);
        refreshPatchBar();
        if (proc.autoChannel.load()) channelBox.setText ("Auto (" + juce::String (proc.midiChannel.load()) + ")", juce::dontSendNotification);
    };
    proc.onStatus = [this] (const juce::String& s) { setStatus (s); };

    tabs.setTabBarDepth (28);
    tabs.setOutline (0);
    buildPages();

    proc.onArpChanged = [this] { if (arpPage != nullptr) arpPage->refreshFromProcessor(); };
    proc.onLibraryChanged = [this] { if (libraryPage != nullptr) libraryPage->refresh(); };
    patchMenuButton.setTooltip ("Store the patch in the Venom's memory, or load / save it as a .syx file");
    patchMenuButton.onClick = [this] { showPatchMenu(); };

    refreshPorts();
    setMode (proc.currentMode, false);
    setResizable (true, true);
    applyZoom (proc.uiZoomPercent.load());
    startTimerHz (12);
}

VenomEditorUI::~VenomEditorUI()
{
    proc.onModelChanged = nullptr;
    proc.onStatus = nullptr;
    proc.onArpChanged = nullptr;
    proc.onLibraryChanged = nullptr;
}

void VenomEditorUI::showPatchMenu()
{
    const auto t = uiMode;
    const int k = t == ModelType::Multi ? 1 : 0;
    const int bank = proc.currentBank[k], num = proc.currentProgram[k];
    const juce::String slot = venom::bankName (t, bank) + juce::String (num + 1).paddedLeft ('0', 3);
    const bool writable = venom::isWritableBank (t, bank);

    juce::PopupMenu m;
    m.addItem (1, "Store \"" + proc.getPatchName (t) + "\" to Venom " + slot + (writable ? juce::String() : juce::String ("  (factory bank: choose ") + (t == ModelType::Multi ? "Multi B" : "bank C or D") + " first)"), writable);
    m.addSeparator();
    m.addItem (2, "Save " + juce::String (t == ModelType::Multi ? "Multi" : "Single") + " as .syx...");
    m.addItem (3, "Load .syx into the editor...");
    m.addSeparator();
    m.addItem (4, "Open the Library tab");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&patchMenuButton), [this, t, bank, num, slot] (int r)
    {
        if (r == 1)
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Store to Venom",
                "Overwrite " + slot + " in the Venom's memory with \"" + proc.getPatchName (t) + "\"?", "Store", "Cancel", this,
                juce::ModalCallbackFunction::create ([this, t, bank, num] (int ok)
                {
                    juce::String err;
                    if (ok == 1 && ! proc.storeEditBuffer (t, bank, num, err)) setStatus (err);
                }));
        }
        else if (r == 2)
        {
            auto msg = venom::makeDump (t, proc.model (t).bytes);
            fileChooser = std::make_unique<juce::FileChooser> ("Save patch",
                juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (proc.getPatchName (t).trim() + ".syx"), "*.syx");
            fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                [this, msg] (const juce::FileChooser& fc)
                {
                    auto f = fc.getResult();
                    if (f == juce::File()) return;
                    f = f.withFileExtension ("syx");
                    setStatus (venom::writeSyxFile (f, { msg }) ? "Saved " + f.getFullPathName() : "Could not write " + f.getFullPathName());
                });
        }
        else if (r == 3)
        {
            fileChooser = std::make_unique<juce::FileChooser> ("Load patch", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.syx");
            fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                juce::String err;
                auto entries = venom::readSyxFile (f, err);
                if (entries.empty()) { setStatus (err); return; }
                proc.loadIntoEditor (entries[0].type, entries[0].data, true);
                setStatus ("Loaded " + f.getFileName() + (entries.size() > 1 ? " (first of " + juce::String ((int) entries.size()) + " patches - use the Library tab for banks)" : juce::String()));
            });
        }
        else if (r == 4)
        {
            for (int i = 0; i < tabs.getNumTabs(); ++i) if (tabs.getTabNames()[i] == "Library") tabs.setCurrentTabIndex (i);
        }
    });
}

void VenomEditorUI::applyZoom (int percent)
{
    proc.uiZoomPercent = juce::jlimit (50, 200, percent);
    const float z = zoom();
    const juce::ScopedValueSetter<bool> svs (applyingZoom, true);
    setResizeLimits (juce::roundToInt (kMinW * z), juce::roundToInt (kMinH * z),
                     juce::roundToInt (kMaxW * z), juce::roundToInt (kMaxH * z));
    setSize (juce::roundToInt (proc.uiWidth.load() * z), juce::roundToInt (proc.uiHeight.load() * z));
    resized();
}

void VenomEditorUI::buildPages()
{
    juce::StringArray tabOrder;
    std::map<juce::String, std::pair<PageComponent*, std::map<juce::String, SectionBox*>>> byTab;

    for (auto t : { ModelType::Single, ModelType::Multi, ModelType::Global })
    {
        auto& m = proc.model (t);
        for (int i = 0; i < m.numDefs; ++i)
        {
            const auto& d = m.defs[i];
            juce::String tab (d.tab);
            if (! byTab.count (tab))
            {
                tabOrder.add (tab);
                byTab[tab] = { new PageComponent(), {} };
            }
            auto& entry = byTab[tab];
            juce::String sec (d.section);
            if (! entry.second.count (sec))
            {
                auto box = std::make_unique<SectionBox> (sec);
                entry.second[sec] = box.get();
                entry.first->addSection (std::move (box));
            }
            entry.second[sec]->add (std::make_unique<ParamControl> (proc, t, i));
        }
    }

    const juce::StringArray preferred { "Osc", "Filter", "Env", "LFO", "Mod Matrix", "FX", "Arp", "Voice",
                                        "Multi Parts", "Multi FX", "Multi Arp", "Global" };
    juce::StringArray ordered;
    for (auto& t : preferred) if (tabOrder.contains (t)) ordered.add (t);
    for (auto& t : tabOrder)  if (! ordered.contains (t)) ordered.add (t);

    for (auto& kv : byTab)
    {
        auto& secs = kv.second.first->sections;
        std::stable_sort (secs.begin(), secs.end(), [] (const auto& a, const auto& b)
        {
            auto key = [] (SectionBox& s) { auto n = s.getName(); return (n == "Mixer" ? "zz" : "") + n; };
            return key (*a).compareNatural (key (*b)) < 0;
        });
    }

    for (auto& tab : ordered)
    {
        auto* vp = new juce::Viewport();
        vp->setScrollBarsShown (true, false);
        vp->setViewedComponent (byTab[tab].first, true);
        const auto colour = isMultiTab (tab) ? juce::Colour (0xff2b2f3a) : tab == "Global" ? juce::Colour (0xff3a2f2b) : kPanel;
        tabs.addTab (tab, colour, vp, true);
        pages.push_back ({ byTab[tab].first, vp });
        if (tab == "Arp")
        {
            arpPage = new ArpPage (proc);
            tabs.addTab ("Arp Patterns", juce::Colour (0xff26292d), arpPage, true);
            pages.push_back ({ nullptr, nullptr });
        }
        if (tab == "Global")
        {
            libraryPage = new LibraryPage (proc);
            tabs.addTab ("Library", juce::Colour (0xff2b3a2f), libraryPage, true);
            pages.push_back ({ nullptr, nullptr });
        }
    }
}

void VenomEditorUI::layoutPages()
{
    for (auto& [page, vp] : pages)
        if (page != nullptr) page->layoutForWidth (juce::jmax (300, tabs.getWidth() - vp->getScrollBarThickness() - 4));
}

void VenomEditorUI::setMode (ModelType t, bool tellVenom)
{
    uiMode = t;
    singleButton.setToggleState (t == ModelType::Single, juce::dontSendNotification);
    multiButton.setToggleState (t == ModelType::Multi, juce::dontSendNotification);
    for (auto* b : { &singleButton, &multiButton })
        b->setColour (juce::TextButton::buttonOnColourId, kAccent.darker (0.3f));

    bankBox.clear (juce::dontSendNotification);
    if (t == ModelType::Multi) { bankBox.addItem ("Multi A", 1); bankBox.addItem ("Multi B (User)", 2); }
    else { bankBox.addItem ("A (Factory)", 1); bankBox.addItem ("B (Factory)", 2); bankBox.addItem ("C (User)", 3); bankBox.addItem ("D (User)", 4); }
    refreshPatchBar();

    if (tellVenom)
    {
        proc.switchMode (t);
        juce::Timer::callAfterDelay (400, [safe = juce::Component::SafePointer<VenomEditorUI> (this), t]
        {
            if (safe != nullptr) safe->proc.fetch (t);
        });
        setStatus (t == ModelType::Multi ? "Venom switched to Multi mode" : "Venom switched to Single mode");
        // jump to the matching tab
        for (int i = 0; i < tabs.getNumTabs(); ++i)
            if (isMultiTab (tabs.getTabNames()[i]) == (t == ModelType::Multi)) { tabs.setCurrentTabIndex (i); break; }
    }
}

void VenomEditorUI::refreshPatchBar()
{
    const int k = uiMode == ModelType::Multi ? 1 : 0;
    bankBox.setSelectedId (proc.currentBank[k] + 1, juce::dontSendNotification);
    programBox.setSelectedId (proc.currentProgram[k] + 1, juce::dontSendNotification);
    if (! nameEditor.isBeingEdited())
        nameEditor.setText (proc.getPatchName (uiMode), juce::dontSendNotification);
}

void VenomEditorUI::choosePatch (int bank, int program)
{
    if (bank < 0 || program < 0) return;
    proc.selectPatch (uiMode, bank, program);
    refreshPatchBar();
    const juce::String letters (uiMode == ModelType::Multi ? "AB" : "ABCD");
    setStatus ("Selecting " + juce::String (uiMode == ModelType::Multi ? "Multi " : "")
               + letters.substring (bank, bank + 1) + juce::String (program + 1).paddedLeft ('0', 3) + "...");
}

void VenomEditorUI::refreshPorts()
{
    auto ports = VenomMidiIO::listPorts();
    inputs = ports.inputs;
    outputs = ports.outputs;
    inBox.clear (juce::dontSendNotification);
    outBox.clear (juce::dontSendNotification);
    for (int i = 0; i < inputs.size(); ++i)
    {
        inBox.addItem (inputs[i].name, i + 1);
        if (inputs[i].name.containsIgnoreCase ("venom") && inBox.getSelectedId() == 0) inBox.setSelectedId (i + 1, juce::dontSendNotification);
    }
    for (int i = 0; i < outputs.size(); ++i)
    {
        outBox.addItem (outputs[i].name, i + 1);
        if (outputs[i].name.containsIgnoreCase ("venom") && outBox.getSelectedId() == 0) outBox.setSelectedId (i + 1, juce::dontSendNotification);
    }
}

void VenomEditorUI::connectSelected()
{
    const int ii = inBox.getSelectedId() - 1, oi = outBox.getSelectedId() - 1;
    const auto inId  = juce::isPositiveAndBelow (ii, inputs.size())  ? inputs[ii].identifier  : juce::String();
    const auto outId = juce::isPositiveAndBelow (oi, outputs.size()) ? outputs[oi].identifier : juce::String();
    if (! proc.getIO().open (inId, outId)) { setStatus ("Could not open port (in use by another app?)"); return; }
    setStatus ("Connected - reading Global settings and current patch...");
    proc.onConnected();
}

void VenomEditorUI::setStatus (const juce::String& s)
{
    transientStatus = s;
    transientTicks = 12 * 6;
    statusLabel.setText (s, juce::dontSendNotification);
}

void VenomEditorUI::timerCallback()
{
    if (transientTicks > 0 && --transientTicks == 0) transientStatus.clear();
    if (transientStatus.isEmpty()) statusLabel.setText (proc.getIO().getStatus(), juce::dontSendNotification);

    auto& io = proc.getIO();
    monitorLabel.setText ("MIDI out #" + juce::String (io.sentCount.load()) + ": " + io.getLastSent()
                          + "     in #" + juce::String (io.receivedCount.load()) + ": " + io.getLastReceived()
                          + "     notes on ch " + juce::String (proc.midiChannel.load()),
                          juce::dontSendNotification);

    const int cur = tabs.getCurrentTabIndex();
    if (juce::isPositiveAndBelow (cur, (int) pages.size()) && pages[(size_t) cur].first != nullptr)
        pages[(size_t) cur].first->refresh();
    if (! nameEditor.isBeingEdited() && nameEditor.getText() != proc.getPatchName (uiMode))
        nameEditor.setText (proc.getPatchName (uiMode), juce::dontSendNotification);
}

void VenomEditorUI::paint (juce::Graphics& g) { g.fillAll (kBg); }

void VenomEditorUI::resized()
{
    const float z = zoom();
    const int lw = juce::roundToInt (getWidth() / z), lh = juce::roundToInt (getHeight() / z);
    if (! applyingZoom) { proc.uiWidth = lw; proc.uiHeight = lh; }
    content.setTransform (juce::AffineTransform::scale (z));
    content.setBounds (0, 0, lw, lh);
}

void VenomEditorUI::paintContent (juce::Graphics& g)
{
    g.fillAll (kBg);
    g.setColour (kAccent);
    g.setFont (makeFont (20.0f, true));
    g.drawText ("VENOM EDITOR", 12, 8, 300, 24, juce::Justification::centredLeft);
    g.setColour (juce::Colours::grey);
    g.setFont (makeFont (12.0f));
    g.drawText ("for M-Audio Venom  v0.6", 170, 8, 220, 24, juce::Justification::centredLeft);
}

void VenomEditorUI::layoutContent()
{
    auto r = content.getLocalBounds().reduced (10);
    {
        auto top = r.removeFromTop (30);
        zoomBox.setBounds (top.removeFromRight (120).reduced (2, 3));
        showKeysToggle.setBounds (top.removeFromRight (100).reduced (2, 3));
        followToggle.setBounds (top.removeFromRight (130).reduced (2, 3));
    }

    auto row = r.removeFromTop (26);
    connectButton.setBounds (row.removeFromRight (80).reduced (2, 0));
    rescanButton.setBounds (row.removeFromRight (70).reduced (2, 0));
    channelBox.setBounds (row.removeFromRight (100).reduced (2, 0));
    inBox.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2, 0));
    outBox.setBounds (row.reduced (2, 0));
    r.removeFromTop (6);

    row = r.removeFromTop (26);
    singleButton.setBounds (row.removeFromLeft (64).reduced (2, 0));
    multiButton.setBounds (row.removeFromLeft (64).reduced (2, 0));
    row.removeFromLeft (8);
    bankBox.setBounds (row.removeFromLeft (130).reduced (2, 0));
    prevButton.setBounds (row.removeFromLeft (30).reduced (2, 0));
    programBox.setBounds (row.removeFromLeft (70).reduced (2, 0));
    nextButton.setBounds (row.removeFromLeft (30).reduced (2, 0));
    row.removeFromLeft (8);
    fetchButton.setBounds (row.removeFromLeft (64).reduced (2, 0));
    sendButton.setBounds (row.removeFromLeft (64).reduced (2, 0));
    nameLabel.setBounds (row.removeFromLeft (46));
    nameEditor.setBounds (row.removeFromLeft (130).reduced (2, 0));
    fetchGlobalButton.setBounds (row.removeFromRight (100).reduced (2, 0));
    patchMenuButton.setBounds (row.removeFromLeft (80).reduced (2, 0));
    r.removeFromTop (6);

    row = r.removeFromTop (24);
    forwardToggle.setBounds (row.removeFromLeft (220));
    sendOnLoadToggle.setBounds (row.removeFromLeft (240));
    statusLabel.setBounds (row);
    monitorLabel.setBounds (r.removeFromTop (18));
    r.removeFromTop (4);

    player.setVisible (showKeysToggle.getToggleState());
    if (player.isVisible())
    {
        player.setBounds (r.removeFromBottom (juce::jlimit (90, 130, r.getHeight() / 5)));
        r.removeFromBottom (8);
    }
    tabs.setBounds (r);
    layoutPages();
}
