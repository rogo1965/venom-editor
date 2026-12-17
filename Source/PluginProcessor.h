#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <unordered_map>
#include "VenomMidiIO.h"
#include "VenomModel.h"
#include "VenomArp.h"
#include "VenomLibrary.h"
#include <array>

class VenomEditorProcessor : public juce::AudioProcessor,
                             private juce::AudioProcessorValueTreeState::Listener,
                             private juce::MidiKeyboardState::Listener,
                             private juce::Timer
{
public:
    using ModelType = venom::ModelType;

    VenomEditorProcessor();
    ~VenomEditorProcessor() override;

    // --- AudioProcessor -----------------------------------------------------------
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // --- Venom data ---------------------------------------------------------------
    VenomMidiIO& getIO() noexcept { return io; }
    venom::VenomModel& model (ModelType t) noexcept { return t == ModelType::Single ? single : t == ModelType::Multi ? multi : global; }

    int  getValue (ModelType, int defIndex);
    void setValue (ModelType, int defIndex, int value);   // from the UI
    void beginGesture (ModelType, int defIndex);
    void endGesture (ModelType, int defIndex);

    void fetch (ModelType);
    void send (ModelType);
    void selectPatch (ModelType, int bank, int number);
    void switchMode (ModelType);
    ModelType currentMode = ModelType::Single;          // message thread
    int currentBank[2] { 0, 0 }, currentProgram[2] { 0, 0 };

    juce::String getPatchName (ModelType);
    void setPatchName (ModelType, const juce::String&);

    // --- player ---------------------------------------------------------------------
    juce::MidiKeyboardState keyboardState;
    std::atomic<int> midiChannel { 1 };
    std::atomic<bool> autoChannel { true };        // follow the Venom's Global MIDI channel
    std::atomic<int> velocity { 100 };
    void sendToVenom (juce::MidiMessage m);
    void allNotesOff();

    std::atomic<bool> forwardTrackMidi { true };
    std::atomic<bool> sendPatchOnLoad  { true };

    std::function<void (ModelType)> onModelChanged;   // message thread
    std::function<void (const juce::String&)> onStatus;

    void onConnected();   // request Global + current mode's patch

    // --- arpeggiator patterns ---------------------------------------------------------
    venom::ArpHeader arpHeader;
    std::vector<venom::ArpEvent> arpEvents;
    int arpLengthTicks = 768;
    juce::String arpSource;                               // file name or "Venom B012"
    /** storeToBankB: write to Pattern B<number>. editTarget: -1 none, 0 Single, 1..4 Multi part.
        pointArp: set the Single / part's arpeggiator to use this pattern. */
    void sendArpPattern (bool storeToBankB, int editTarget, bool pointArp);
    void readArpPattern (int bank, int number);
    std::function<void()> onArpChanged;
    bool arpDirty = false;                 // imported but not yet sent: don't overwrite with Venom data
    void readCurrentArp();                 // pattern used by the current Single / Multi part
    int arpFollowPart = 0;                 // 0 = Single, 1..4 = Multi part to follow in Multi mode

    // --- librarian ------------------------------------------------------------------------
    struct Library
    {
        ModelType type = ModelType::Single;
        std::array<std::vector<juce::uint8>, 128> slots;    // edit-buffer layout, empty = no patch
        juce::String source;                                // "Venom bank C", file name...
        juce::String nameAt (int i) const { return slots[(size_t) i].empty() ? juce::String() : venom::nameFromData (type, slots[(size_t) i]); }
    };
    Library library;
    std::function<void()> onLibraryChanged;
    juce::String libraryProgress;
    bool libraryBusy() const { return job.kind != Job::None; }

    void libReadBank (ModelType, int bank);
    void libWriteBank (int bank);                          // write all library slots to a Venom bank
    void libWriteSlot (int slot, int bank, int number);
    void libCancel();
    void libAudition (int slot);                            // load slot into the editor + Venom edit buffer
    void libFromEditor (int slot);                          // copy the current editor patch into a slot
    void loadIntoEditor (ModelType, const std::vector<juce::uint8>& data, bool sendToVenom);
    /** Send the editor's patch to the edit buffer and store it in Venom memory (bank/number). */
    bool storeEditBuffer (ModelType, int bank, int number, juce::String& error);

    // --- follow the Venom front panel ---------------------------------------------------
    std::atomic<bool> followVenom { true };   // re-read when the patch is changed on the Venom
    void noteLocalEdit() { lastLocalEditMs = juce::Time::getMillisecondCounter(); }

    // --- editor window --------------------------------------------------------------------
    std::atomic<int> uiZoomPercent { 100 }, uiWidth { 1040 }, uiHeight { 780 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void parameterChanged (const juce::String& id, float newValue) override;
    void handleNoteOn (juce::MidiKeyboardState*, int, int, float) override;
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override;
    void handleDump (const venom::ParsedDump&);
    void handleArpDump (const venom::ParsedArp&);
    void timerCallback() override;
    struct Job
    {
        enum Kind { None, ReadSingles, ReadMultis, WaitIdle } kind = None;
        int bank = 0, index = 0, retries = 0, phase = 0;
        juce::uint32 deadline = 0;
    } job;
    void stepJob();
    void finishJob (const juce::String& msg);
    bool jobAccepts (const venom::ParsedDump&);
    void scheduleFollowFetch (int delayMs);
    juce::uint32 lastLocalEditMs = 0, lastPollMs = 0;
    int followToken = 0;
    bool pollInFlight = false;
    int lastArpRef = -1;
    juce::String pendingArpLabel;                   // bank*128+pattern the current Single points to
    void setByKey (ModelType, const char* key, int value);
    void pushModelToParameters (ModelType);
    juce::RangedAudioParameter* paramFor (ModelType, int defIndex);
    void sendEdits (ModelType, const std::vector<venom::RawEdit>&);
    void status (const juce::String& s) { if (onStatus) onStatus (s); }

    VenomMidiIO io;
    venom::VenomModel single { ModelType::Single }, multi { ModelType::Multi }, global { ModelType::Global };
    juce::AudioProcessorValueTreeState apvts;

    struct Ref { ModelType type; int index; };
    std::unordered_map<juce::String, Ref> idToRef;
    std::vector<juce::RangedAudioParameter*> singleParams, multiParams;
    std::atomic<bool> suppressSend { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VenomEditorProcessor)
};
