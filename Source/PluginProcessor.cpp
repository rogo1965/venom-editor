#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace venom;

namespace
{
    juce::String paramId (ModelType t, const Def& d) { return (t == ModelType::Single ? "s_" : "m_") + juce::String (d.key); }

    juce::String paramName (ModelType t, const Def& d)
    {
        juce::String s (t == ModelType::Multi ? "M " : "");
        s << d.section << " " << d.label;
        return s.substring (0, 60);
    }

    void addParams (juce::AudioProcessorValueTreeState::ParameterLayout& layout, ModelType t)
    {
        const VenomModel tmp (t);
        for (int i = 0; i < tmp.numDefs; ++i)
        {
            const Def& d = tmp.defs[i];
            const juce::ParameterID pid { paramId (t, d), 1 };
            const int def = tmp.defaultValue (i);
            switch (d.kind)
            {
                case Kind::Choice:
                {
                    juce::StringArray c;
                    for (int k = 0; k < d.numChoices; ++k) c.add (juce::String (d.choices[k]).trim());
                    layout.add (std::make_unique<juce::AudioParameterChoice> (pid, paramName (t, d), c, def));
                    break;
                }
                case Kind::Bool:
                    layout.add (std::make_unique<juce::AudioParameterBool> (pid, paramName (t, d), def != 0));
                    break;
                case Kind::Int:
                {
                    const Def* dp = &d;
                    layout.add (std::make_unique<juce::AudioParameterInt> (pid, paramName (t, d), d.min, d.max, def,
                        juce::AudioParameterIntAttributes().withStringFromValueFunction (
                            [dp] (int v, int) { return VenomModel::display (*dp, v); })));
                    break;
                }
            }
        }
    }
}

VenomEditorProcessor::VenomEditorProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "VENOM", createLayout())
{
    for (auto t : { ModelType::Single, ModelType::Multi })
    {
        auto& m = model (t);
        auto& vec = t == ModelType::Single ? singleParams : multiParams;
        for (int i = 0; i < m.numDefs; ++i)
        {
            const auto id = paramId (t, m.defs[i]);
            idToRef[id] = { t, i };
            vec.push_back (apvts.getParameter (id));
            apvts.addParameterListener (id, this);
        }
    }

    io.onDump = [this] (const ParsedDump& d) { handleDump (d); };
    io.onArpDump = [this] (const ParsedArp& a) { handleArpDump (a); };
    io.onShortMessageIn = [this] (const juce::MidiMessage& m)
    {
        // Patch changed on the Venom (it sends bank select + program change): follow it.
        if (m.isProgramChange() || (m.isController() && (m.getControllerNumber() == 0 || m.getControllerNumber() == 32)))
        {
            if (m.isController() && m.getControllerNumber() == 0)
            {
                const int v = m.getControllerValue();
                if (v <= 3) currentBank[0] = v; else if (v <= 5) currentBank[1] = v - 4;
            }
            if (m.isProgramChange()) currentProgram[currentMode == ModelType::Multi ? 1 : 0] = m.getProgramChangeNumber();
            if (followVenom.load()) scheduleFollowFetch (350);
            return;
        }
        if (m.isNoteOn() && m.getChannel() != midiChannel.load())
            status ("Venom keys send on channel " + juce::String (m.getChannel())
                    + " but the player uses " + juce::String (midiChannel.load()));
    };

    keyboardState.addListener (this);
    startTimer (50);
    if (io.openByName ("Venom"))
        juce::MessageManager::callAsync ([this, flag = alive] { if (flag->load()) onConnected(); });
}

VenomEditorProcessor::~VenomEditorProcessor()
{
    alive->store (false);
    stopTimer();
    keyboardState.removeListener (this);
    for (auto& kv : idToRef) apvts.removeParameterListener (kv.first, this);
}

juce::AudioProcessorValueTreeState::ParameterLayout VenomEditorProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    addParams (layout, ModelType::Single);
    addParams (layout, ModelType::Multi);
    return layout;
}

juce::RangedAudioParameter* VenomEditorProcessor::paramFor (ModelType t, int i)
{
    if (t == ModelType::Single) return singleParams[(size_t) i];
    if (t == ModelType::Multi)  return multiParams[(size_t) i];
    return nullptr;
}

// ---------------------------------------------------------------------------------------
int VenomEditorProcessor::getValue (ModelType t, int i)
{
    return model (t).get (i);
}

void VenomEditorProcessor::setValue (ModelType t, int i, int value)
{
    if (auto* p = paramFor (t, i))
    {
        p->setValueNotifyingHost (p->convertTo0to1 ((float) value)); // -> parameterChanged -> Venom
        return;
    }
    // Global: not a DAW parameter
    if (juce::String (global.defs[i].key) == "midioutmode") { status ("MIDI Out mode can only be changed on the Venom"); return; }
    std::vector<RawEdit> edits;
    global.set (i, value, &edits);
    sendEdits (ModelType::Global, edits);
    if (juce::String (global.defs[i].key) == "globalchannel" && autoChannel.load())
        midiChannel = global.get (i) + 1;
}

void VenomEditorProcessor::beginGesture (ModelType t, int i) { if (auto* p = paramFor (t, i)) p->beginChangeGesture(); }
void VenomEditorProcessor::endGesture   (ModelType t, int i) { if (auto* p = paramFor (t, i)) p->endChangeGesture(); }

void VenomEditorProcessor::sendEdits (ModelType t, const std::vector<RawEdit>& edits)
{
    if (! edits.empty()) noteLocalEdit();
    for (auto& e : edits) io.queueParam (t, e.address, e.value);
}

void VenomEditorProcessor::parameterChanged (const juce::String& id, float newValue)
{
    auto it = idToRef.find (id);
    if (it == idToRef.end()) return;
    auto& m = model (it->second.type);
    std::vector<RawEdit> edits;
    m.set (it->second.index, juce::roundToInt (newValue), suppressSend.load() ? nullptr : &edits);
    if (! suppressSend.load()) noteLocalEdit();
    sendEdits (it->second.type, edits);
}

void VenomEditorProcessor::pushModelToParameters (ModelType t)
{
    auto& m = model (t);
    const auto bytesCopy = m.bytes;   // param updates re-encode; keep the exact received bytes
    suppressSend = true;
    for (int i = 0; i < m.numDefs; ++i)
        if (auto* p = paramFor (t, i))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) m.get (i)));
    suppressSend = false;
    m.bytes = bytesCopy;
}

// ---------------------------------------------------------------------------------------
void VenomEditorProcessor::handleDump (const ParsedDump& d)
{
    if (jobAccepts (d)) return;          // librarian is reading a bank
    if (d.stored)
    {
        // a single stored patch arrived outside a bank read: put it in the library
        if (library.type != d.type) { library = Library(); library.type = d.type; }
        library.slots[(size_t) juce::jlimit (0, 127, d.number)] = d.data;
        if (onLibraryChanged) onLibraryChanged();
        return;
    }
    auto& m = model (d.type);
    const bool fromPoll = pollInFlight;
    pollInFlight = false;
    if (fromPoll && juce::Time::getMillisecondCounter() - lastLocalEditMs < 2500)
        return;                                       // you were editing: don't let an old reading win
    if (fromPoll && m.bytes == d.data && d.type == currentMode)
        return;                                       // nothing changed on the Venom
    const bool changed = m.bytes != d.data;
    m.bytes = d.data;
    if (changed) pushModelToParameters (d.type);

    // follow the arp pattern this patch uses
    if (d.type == ModelType::Single)
    {
        const int ref = m.get (m.indexOf ("arpbank")) * 128 + m.get (m.indexOf ("arppattern"));
        if (ref != lastArpRef || ! fromPoll) { lastArpRef = ref; readCurrentArp(); }
    }
    else if (d.type == ModelType::Multi && ! fromPoll)
        readCurrentArp();

    juce::String msg;
    if (d.type == ModelType::Global)
    {
        const int ch = m.get (m.indexOf ("globalchannel")) + 1;
        if (autoChannel.load()) midiChannel = ch;
        msg = "Global settings received - Venom listens on MIDI channel " + juce::String (ch);
    }
    else
    {
        currentMode = d.type;
        msg = juce::String (d.type == ModelType::Single ? "Single" : "Multi") + " received: " + m.getName();
    }
    if (! d.checksumOk) msg << "  (checksum mismatch - data may be wrong)";
    status (msg);
    if (onModelChanged) onModelChanged (d.type);
}

void VenomEditorProcessor::onConnected()
{
    fetch (ModelType::Global);
    fetch (currentMode);
}

void VenomEditorProcessor::fetch (ModelType t)
{
    io.queueSysEx (makeRequest (t));
}

void VenomEditorProcessor::send (ModelType t)
{
    if (t == ModelType::Global)
    {
        // Edisyn sends Global settings one by one; do the same (skip read-only MIDI Out mode).
        for (int i = 0; i < global.numDefs; ++i)
        {
            if (juce::String (global.defs[i].key) == "midioutmode") continue;
            std::vector<RawEdit> e;
            global.set (i, global.get (i), &e);
            sendEdits (t, e);
        }
        return;
    }
    io.queueSysEx (makeDump (t, model (t).bytes));
    for (auto& m : makeSwitchMode (t)) io.queueSysEx (m);
    currentMode = t;
}

void VenomEditorProcessor::switchMode (ModelType t)
{
    for (auto& m : makeSwitchMode (t)) io.queueSysEx (m);
    currentMode = t;
}

void VenomEditorProcessor::selectPatch (ModelType t, int bank, int number)
{
    const int k = t == ModelType::Multi ? 1 : 0;
    currentBank[k] = bank;
    currentProgram[k] = number;
    currentMode = t;
    io.queueSysEx (makeSelectPatch (t, bank, number));
    for (auto& m : makeSwitchMode (t)) io.queueSysEx (m);
    // The Venom needs ~500 ms to switch before it can dump the new edit buffer.
    juce::Timer::callAfterDelay (700, [this, t, flag = alive] { if (flag->load()) fetch (t); });
}

juce::String VenomEditorProcessor::getPatchName (ModelType t) { return model (t).getName(); }

void VenomEditorProcessor::setPatchName (ModelType t, const juce::String& name)
{
    std::vector<RawEdit> e;
    model (t).setName (name, &e);
    sendEdits (t, e);
}

// --- arpeggiator patterns ------------------------------------------------------------
void VenomEditorProcessor::setByKey (ModelType t, const char* key, int value)
{
    const int i = model (t).indexOf (key);
    if (i >= 0) { beginGesture (t, i); setValue (t, i, value); endGesture (t, i); }
}

void VenomEditorProcessor::sendArpPattern (bool storeToBankB, int editTarget, bool pointArp)
{
    if (arpEvents.empty()) { status ("No pattern loaded"); return; }
    auto h = arpHeader;
    h.bank = 1;           // only bank B is writable
    h.sourceSingle = false;

    if (storeToBankB)
    {
        io.queueSysEx (makeArpHeaderDump (-1, h));
        io.queueSysEx (makeArpPatternDump (-1, h, arpEvents));
    }
    if (editTarget >= 0)
    {
        io.queueSysEx (makeArpHeaderDump (editTarget, h));
        io.queueSysEx (makeArpPatternDump (editTarget, h, arpEvents));
    }
    if (pointArp && storeToBankB)
    {
        if (editTarget <= 0)
        {
            setByKey (ModelType::Single, "arpsrc", 0);          // Pattern
            setByKey (ModelType::Single, "arpbank", 1);
            setByKey (ModelType::Single, "arppattern", h.number);
            setByKey (ModelType::Single, "arpmode", h.mode);
            setByKey (ModelType::Single, "arprootnote", h.rootNote);
            setByKey (ModelType::Single, "arpenable", 1);
        }
        else
        {
            const juce::String p ("part" + juce::String (editTarget));
            setByKey (ModelType::Multi, (p + "arpsource").toRawUTF8(), 2); // Pattern
            setByKey (ModelType::Multi, (p + "arpbank").toRawUTF8(), 1);
            setByKey (ModelType::Multi, (p + "arppattern").toRawUTF8(), h.number);
            setByKey (ModelType::Multi, (p + "arpmode").toRawUTF8(), h.mode);
            setByKey (ModelType::Multi, (p + "arprootnote").toRawUTF8(), h.rootNote);
            setByKey (ModelType::Multi, (p + "arpenable").toRawUTF8(), 1);
        }
    }

    arpDirty = false;
    lastArpRef = 128 + h.number;
    const auto bytes = (int) encodeEvents (arpEvents).size();
    juce::String msg ("Pattern \"" + h.name + "\" sent (" + juce::String ((int) arpEvents.size()) + " events, "
                      + juce::String (bytes) + " bytes)");
    if (storeToBankB) msg << " to Pattern B" << juce::String (h.number + 1).paddedLeft ('0', 3);
    if (editTarget == 0) msg << ", Single edit buffer";
    if (editTarget > 0)  msg << ", Multi part " << editTarget;
    status (msg);
}

void VenomEditorProcessor::readCurrentArp()
{
    const int target = currentMode == ModelType::Multi ? juce::jlimit (1, 4, arpFollowPart) : 0;
    io.queueSysEx (makeArpRequest (false, target, 0, 0));   // header (which slot, mode, root...)
    io.queueSysEx (makeArpRequest (true, target, 0, 0));    // the pattern itself
}

void VenomEditorProcessor::scheduleFollowFetch (int delayMs)
{
    const int token = ++followToken;
    juce::Timer::callAfterDelay (delayMs, [this, token, flag = alive]
    {
        if (! flag->load() || token != followToken) return;   // debounce: only the last change counts
        fetch (currentMode);
    });
}

void VenomEditorProcessor::timerCallback()
{
    if (job.kind != Job::None) { stepJob(); return; }
    // Safety net for front-panel changes the Venom doesn't announce over MIDI:
    // every ~2 s, when idle and you haven't touched anything, re-read the edit buffer.
    const auto now = juce::Time::getMillisecondCounter();
    if (pollInFlight && now - lastPollMs > 1500) pollInFlight = false;   // no answer: forget it
    if (! followVenom.load() || ! io.isOpen() || ! io.isIdle()) return;
    if (now - lastLocalEditMs < 3000 || now - lastPollMs < 2000) return;
    lastPollMs = now;
    pollInFlight = true;
    fetch (currentMode);
}

// --- librarian ---------------------------------------------------------------------------
void VenomEditorProcessor::libReadBank (ModelType t, int bank)
{
    if (! io.isOpen()) { status ("Not connected"); return; }
    library = Library();
    library.type = t;
    library.source = "Venom bank " + bankName (t, bank);
    job = {};
    job.kind = t == ModelType::Multi ? Job::ReadMultis : Job::ReadSingles;
    job.bank = bank;
    if (onLibraryChanged) onLibraryChanged();
}

bool VenomEditorProcessor::jobAccepts (const ParsedDump& d)
{
    if (job.kind == Job::ReadSingles && d.stored && d.type == ModelType::Single && d.number == job.index && job.phase == 1)
    {
        library.slots[(size_t) job.index] = d.data;
        ++job.index; job.phase = 0; job.retries = 0;
        if (onLibraryChanged) onLibraryChanged();
        return true;
    }
    if (job.kind == Job::ReadMultis && ! d.stored && d.type == ModelType::Multi && job.phase == 2)
    {
        library.slots[(size_t) job.index] = d.data;
        ++job.index; job.phase = 0; job.retries = 0;
        if (onLibraryChanged) onLibraryChanged();
        return true;
    }
    return job.kind != Job::None && (d.stored || d.type == ModelType::Multi);   // ignore stray dumps while busy
}

void VenomEditorProcessor::stepJob()
{
    const auto now = juce::Time::getMillisecondCounter();
    auto progress = [this] (const juce::String& what)
    {
        libraryProgress = what + " " + juce::String (job.index) + " / 128";
        if (onLibraryChanged) onLibraryChanged();
    };

    if (job.kind == Job::WaitIdle)
    {
        if (io.isIdle()) finishJob ("Done: " + library.source + " written to the Venom");
        else if (now > job.deadline) { job.deadline = now + 500; libraryProgress = "Writing to the Venom..."; if (onLibraryChanged) onLibraryChanged(); }
        return;
    }
    if (job.index >= 128) { finishJob ("Read " + library.source + " (128 patches)"); return; }

    if (job.kind == Job::ReadSingles)
    {
        if (job.phase == 0)
        {
            io.queueSysEx (makeStoredRequest (ModelType::Single, job.bank, job.index));
            job.phase = 1; job.deadline = now + 2000;
            progress ("Reading");
        }
        else if (now > job.deadline)
        {
            if (++job.retries > 1) { ++job.index; job.retries = 0; }   // give up on this one
            job.phase = 0;
        }
    }
    else if (job.kind == Job::ReadMultis)
    {
        // Multi stored dumps are broken in the Venom firmware (Edisyn): select each one, then read the edit buffer.
        if (job.phase == 0)
        {
            io.queueSysEx (makeSelectPatch (ModelType::Multi, job.bank, job.index));
            for (auto& m : makeSwitchMode (ModelType::Multi)) io.queueSysEx (m);
            job.phase = 1; job.deadline = now + 700;
            progress ("Reading");
        }
        else if (job.phase == 1 && now > job.deadline)
        {
            io.queueSysEx (makeRequest (ModelType::Multi));
            job.phase = 2; job.deadline = now + 2000;
        }
        else if (job.phase == 2 && now > job.deadline)
        {
            if (++job.retries > 1) { ++job.index; job.retries = 0; }
            job.phase = 0;
        }
    }
}

void VenomEditorProcessor::finishJob (const juce::String& msg)
{
    job = {};
    libraryProgress = msg;
    lastLocalEditMs = juce::Time::getMillisecondCounter();   // don't let Follow Venom jump in right away
    status (msg);
    if (onLibraryChanged) onLibraryChanged();
}

void VenomEditorProcessor::libCancel()
{
    if (job.kind != Job::None) finishJob ("Cancelled");
}

void VenomEditorProcessor::libWriteSlot (int slot, int bank, int number)
{
    const auto& d = library.slots[(size_t) slot];
    if (d.empty()) return;
    if (library.type == ModelType::Single) io.queueSysEx (makeStoredSingleDump (bank, number, d));
    else
    {
        io.queueSysEx (makeDump (ModelType::Multi, d));
        io.queueSysEx (makeStoreCommand (ModelType::Multi, bank, number), 600);
    }
}

void VenomEditorProcessor::libWriteBank (int bank)
{
    if (! io.isOpen()) { status ("Not connected"); return; }
    if (! isWritableBank (library.type, bank)) { status ("Bank " + bankName (library.type, bank) + " is factory memory - choose a user bank"); return; }
    int n = 0;
    for (int i = 0; i < 128; ++i)
        if (! library.slots[(size_t) i].empty()) { libWriteSlot (i, bank, i); ++n; }
    job = {};
    job.kind = Job::WaitIdle;
    job.deadline = juce::Time::getMillisecondCounter();
    library.source = juce::String (n) + " patches -> bank " + bankName (library.type, bank);
    libraryProgress = "Writing " + juce::String (n) + " patches...";
    if (onLibraryChanged) onLibraryChanged();
}

void VenomEditorProcessor::loadIntoEditor (ModelType t, const std::vector<juce::uint8>& data, bool sendToVenom)
{
    auto& m = model (t);
    if (data.size() != m.bytes.size()) return;
    m.bytes = data;
    pushModelToParameters (t);
    currentMode = t;
    noteLocalEdit();
    if (sendToVenom) send (t);
    if (t == ModelType::Single)
    {
        lastArpRef = -1;
        if (sendToVenom) juce::Timer::callAfterDelay (900, [this, flag = alive] { if (flag->load() && ! arpDirty) readCurrentArp(); });
    }
    if (onModelChanged) onModelChanged (t);
}

void VenomEditorProcessor::libAudition (int slot)
{
    const auto& d = library.slots[(size_t) slot];
    if (d.empty()) return;
    loadIntoEditor (library.type, d, true);
    status ("Loaded \"" + library.nameAt (slot) + "\" into the editor and the Venom's edit buffer");
}

void VenomEditorProcessor::libFromEditor (int slot)
{
    if (library.type != currentMode)
    {
        bool empty = true;
        for (auto& s : library.slots) if (! s.empty()) { empty = false; break; }
        if (! empty) { status ("The library holds " + juce::String (library.type == ModelType::Single ? "Singles" : "Multis") + " - switch the editor mode first"); return; }
        library.type = currentMode;
    }
    library.slots[(size_t) slot] = model (currentMode).bytes;
    if (onLibraryChanged) onLibraryChanged();
}

bool VenomEditorProcessor::storeEditBuffer (ModelType t, int bank, int number, juce::String& error)
{
    if (! io.isOpen()) { error = "Not connected"; return false; }
    if (! isWritableBank (t, bank)) { error = "Bank " + bankName (t, bank) + " is factory memory (use " + juce::String (t == ModelType::Multi ? "Multi B" : "C or D") + ")"; return false; }
    io.queueSysEx (makeDump (t, model (t).bytes));
    for (auto& m : makeSwitchMode (t)) io.queueSysEx (m);
    io.queueSysEx (makeStoreCommand (t, bank, number), 600);
    noteLocalEdit();
    status ("Stored \"" + model (t).getName() + "\" to " + bankName (t, bank) + juce::String (number + 1).paddedLeft ('0', 3));
    return true;
}

void VenomEditorProcessor::readArpPattern (int bank, int number)
{
    io.queueSysEx (makeArpRequest (false, -1, bank, number));
    io.queueSysEx (makeArpRequest (true, -1, bank, number));
    status ("Requested pattern " + juce::String (bank == 0 ? "A" : "B") + juce::String (number + 1).paddedLeft ('0', 3) + "...");
}

void VenomEditorProcessor::handleArpDump (const ParsedArp& a)
{
    // An imported pattern you haven't sent yet is never replaced by the automatic follow.
    if (arpDirty && ! a.stored)
    {
        if (! a.isPattern)
        {
            const auto h = decodeHeader (a.data);
            status ("Venom patch uses pattern " + juce::String (h.bank == 0 ? "A" : "B") + juce::String (h.number + 1).paddedLeft ('0', 3)
                    + " - your imported pattern is kept (press Read Current to view the Venom's)");
        }
        return;
    }
    if (! a.isPattern)
    {
        arpHeader = decodeHeader (a.data);     // edit buffer header says which slot is in use
        if (a.stored) { arpHeader.bank = a.bank; arpHeader.number = a.number; }
        pendingArpLabel = juce::String (arpHeader.bank == 0 ? "A" : "B") + juce::String (arpHeader.number + 1).paddedLeft ('0', 3);
    }
    else
    {
        const auto ev = decodeEvents (a.data);
        const bool same = ev.size() == arpEvents.size()
                          && std::equal (ev.begin(), ev.end(), arpEvents.begin(), [] (const ArpEvent& x, const ArpEvent& y)
                                         { return x.time == y.time && x.type == y.type && x.a == y.a && x.b == y.b; });
        arpEvents = ev;
        arpLengthTicks = 768;
        arpDirty = false;
        arpSource = "Venom pattern " + pendingArpLabel + " \"" + arpHeader.name + "\""
                    + (a.stored ? juce::String() : (currentMode == ModelType::Multi ? "  (used by Multi part " + juce::String (juce::jlimit (1, 4, arpFollowPart)) + ")"
                                                                                    : "  (used by the current Single)"));
        if (! same) status ("Pattern received: " + pendingArpLabel + " " + arpHeader.name + ", " + juce::String ((int) arpEvents.size()) + " events");
    }
    if (onArpChanged) onArpChanged();
}

// --- player -----------------------------------------------------------------------------
void VenomEditorProcessor::sendToVenom (juce::MidiMessage m)
{
    if (m.getChannel() > 0) m.setChannel (juce::jlimit (1, 16, midiChannel.load()));
    io.queueShortMessage (m);
}

void VenomEditorProcessor::handleNoteOn (juce::MidiKeyboardState*, int, int note, float)
{
    sendToVenom (juce::MidiMessage::noteOn (1, note, (juce::uint8) juce::jlimit (1, 127, velocity.load())));
}

void VenomEditorProcessor::handleNoteOff (juce::MidiKeyboardState*, int, int note, float)
{
    sendToVenom (juce::MidiMessage::noteOff (1, note));
}

void VenomEditorProcessor::allNotesOff()
{
    keyboardState.allNotesOff (0);
    for (int ch = 1; ch <= 16; ++ch)
    {
        io.queueShortMessage (juce::MidiMessage::allNotesOff (ch));
        io.queueShortMessage (juce::MidiMessage::allSoundOff (ch));
    }
}

void VenomEditorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    buffer.clear();
    if (forwardTrackMidi.load() && io.isOpen())
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (! m.isSysEx()) sendToVenom (m);
        }
    midi.clear();
}

// --- state ------------------------------------------------------------------------------
void VenomEditorProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    state.setProperty ("singleRaw", juce::MemoryBlock (single.bytes.data(), single.bytes.size()).toBase64Encoding(), nullptr);
    state.setProperty ("multiRaw",  juce::MemoryBlock (multi.bytes.data(),  multi.bytes.size()).toBase64Encoding(), nullptr);
    state.setProperty ("mode", (int) currentMode, nullptr);
    state.setProperty ("forwardMidi", forwardTrackMidi.load(), nullptr);
    state.setProperty ("sendOnLoad", sendPatchOnLoad.load(), nullptr);
    state.setProperty ("midiChannel", midiChannel.load(), nullptr);
    state.setProperty ("autoChannel", autoChannel.load(), nullptr);
    state.setProperty ("uiZoom", uiZoomPercent.load(), nullptr);
    state.setProperty ("followVenom", followVenom.load(), nullptr);
    state.setProperty ("uiW", uiWidth.load(), nullptr);
    state.setProperty ("uiH", uiHeight.load(), nullptr);
    {
        auto ev = encodeEvents (arpEvents);
        auto hd = encodeHeader (arpHeader);
        state.setProperty ("arpEvents", juce::MemoryBlock (ev.data(), ev.size()).toBase64Encoding(), nullptr);
        state.setProperty ("arpHeader", juce::MemoryBlock (hd.data(), hd.size()).toBase64Encoding(), nullptr);
        state.setProperty ("arpNumber", arpHeader.number, nullptr);
        state.setProperty ("arpSource", arpSource, nullptr);
        state.setProperty ("arpLength", arpLengthTicks, nullptr);
    }
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void VenomEditorProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto state = juce::ValueTree::fromXml (*xml);

    forwardTrackMidi = (bool) state.getProperty ("forwardMidi", true);
    sendPatchOnLoad  = (bool) state.getProperty ("sendOnLoad", true);
    midiChannel      = juce::jlimit (1, 16, (int) state.getProperty ("midiChannel", 1));
    autoChannel      = (bool) state.getProperty ("autoChannel", true);
    currentMode      = (int) state.getProperty ("mode", 0) == 1 ? ModelType::Multi : ModelType::Single;
    followVenom      = (bool) state.getProperty ("followVenom", true);
    uiZoomPercent    = juce::jlimit (50, 200, (int) state.getProperty ("uiZoom", 100));
    uiWidth          = juce::jlimit (600, 3000, (int) state.getProperty ("uiW", 1040));
    uiHeight         = juce::jlimit (400, 2400, (int) state.getProperty ("uiH", 780));
    {
        juce::MemoryBlock ev, hd;
        if (ev.fromBase64Encoding (state.getProperty ("arpEvents").toString()) && ev.getSize() >= 4)
            arpEvents = decodeEvents (std::vector<juce::uint8> ((const juce::uint8*) ev.getData(), (const juce::uint8*) ev.getData() + ev.getSize()));
        if (hd.fromBase64Encoding (state.getProperty ("arpHeader").toString()) && hd.getSize() == 20)
            arpHeader = decodeHeader (std::vector<juce::uint8> ((const juce::uint8*) hd.getData(), (const juce::uint8*) hd.getData() + hd.getSize()));
        arpHeader.number = (int) state.getProperty ("arpNumber", arpHeader.number);
        arpSource = state.getProperty ("arpSource", "").toString();
        arpLengthTicks = (int) state.getProperty ("arpLength", 768);
    }

    suppressSend = true;
    apvts.replaceState (state);
    suppressSend = false;

    auto loadRaw = [&state] (const char* prop, VenomModel& m)
    {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (state.getProperty (prop).toString()) && mb.getSize() == m.bytes.size())
            std::memcpy (m.bytes.data(), mb.getData(), mb.getSize());
    };
    loadRaw ("singleRaw", single);
    loadRaw ("multiRaw", multi);

    if (sendPatchOnLoad.load())
    {
        if (currentMode == ModelType::Multi) send (ModelType::Multi);
        else                                 send (ModelType::Single);
    }

    juce::MessageManager::callAsync ([this, flag = alive]
    {
        if (flag->load() && onModelChanged) { onModelChanged (ModelType::Single); onModelChanged (ModelType::Multi); }
    });
}

juce::AudioProcessorEditor* VenomEditorProcessor::createEditor() { return new VenomEditorUI (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VenomEditorProcessor(); }
