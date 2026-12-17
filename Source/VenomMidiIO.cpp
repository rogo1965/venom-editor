#include "VenomMidiIO.h"

namespace
{
    juce::String describe (const juce::MidiMessage& m)
    {
        if (m.isSysEx())
        {
            juce::String s ("SysEx " + juce::String (m.getRawDataSize()) + "B:");
            const auto* d = m.getRawData();
            for (int i = 6; i < juce::jmin (m.getRawDataSize(), 12); ++i)
                s << " " << juce::String::toHexString ((int) d[i]).paddedLeft ('0', 2).toUpperCase();
            return s;
        }
        return m.getDescription();
    }
}

VenomMidiIO::VenomMidiIO() : juce::Thread ("Venom MIDI IO")
{
    for (auto& arr : pending)
        for (auto& p : arr) p.store (-1);
    startThread (juce::Thread::Priority::high);
}

VenomMidiIO::~VenomMidiIO()
{
    alive->store (false);
    stopThread (2000);
    close();
}

VenomMidiIO::PortList VenomMidiIO::listPorts()
{
    return { juce::MidiInput::getAvailableDevices(), juce::MidiOutput::getAvailableDevices() };
}

bool VenomMidiIO::openByName (const juce::String& nameFilter)
{
    auto ports = listPorts();
    juce::String inId, outId;
    for (auto& d : ports.inputs)  if (d.name.containsIgnoreCase (nameFilter)) { inId = d.identifier; break; }
    for (auto& d : ports.outputs) if (d.name.containsIgnoreCase (nameFilter)) { outId = d.identifier; break; }
    if (outId.isEmpty()) return false;
    return open (inId, outId);
}

bool VenomMidiIO::open (const juce::String& inputIdentifier, const juce::String& outputIdentifier)
{
    close();
    const juce::ScopedLock sl (portLock);
    output = juce::MidiOutput::openDevice (outputIdentifier);
    if (output != nullptr) outputName = output->getName();
    if (inputIdentifier.isNotEmpty())
    {
        input = juce::MidiInput::openDevice (inputIdentifier, this);
        if (input != nullptr) { inputName = input->getName(); input->start(); }
    }
    return output != nullptr;
}

void VenomMidiIO::close()
{
    const juce::ScopedLock sl (portLock);
    if (input != nullptr) input->stop();
    input.reset();
    output.reset();
    inputName.clear();
    outputName.clear();
}

juce::String VenomMidiIO::getStatus() const
{
    const juce::ScopedLock sl (portLock);
    if (output == nullptr) return "Not connected";
    return "Out: " + outputName + (input != nullptr ? "  |  In: " + inputName : "  |  In: (none)");
}

juce::String VenomMidiIO::getLastSent() const     { const juce::ScopedLock sl (monitorLock); return lastSent; }
juce::String VenomMidiIO::getLastReceived() const { const juce::ScopedLock sl (monitorLock); return lastReceived; }

void VenomMidiIO::queueParam (venom::ModelType t, int address, int value) noexcept
{
    if (! juce::isPositiveAndBelow (address, kMaxAddr)) return;
    pending[(size_t) t][(size_t) address].store (juce::jlimit (0, 16383, value));
    anyPending.store (true);
    notify();
}

void VenomMidiIO::queueShortMessage (const juce::MidiMessage& m) noexcept
{
    const int len = m.getRawDataSize();
    if (len < 1 || len > 3) return;
    const juce::SpinLock::ScopedLockType sl (shortWriteLock);
    int start1, size1, start2, size2;
    shortFifo.prepareToWrite (1, start1, size1, start2, size2);
    if (size1 + size2 == 0) return; // full
    auto& s = shortBuffer[(size_t) (size1 > 0 ? start1 : start2)];
    std::memcpy (s.b, m.getRawData(), (size_t) len);
    s.len = (juce::uint8) len;
    shortFifo.finishedWrite (1);
    notify();
}

bool VenomMidiIO::isIdle() const
{
    if (anyPending.load() || shortFifo.getNumReady() > 0) return false;
    const juce::ScopedLock sl (sysExLock);
    return sysExQueue.empty();
}

void VenomMidiIO::queueSysEx (const juce::MidiMessage& m, int pauseAfterMs)
{
    { const juce::ScopedLock sl (sysExLock); sysExQueue.push_back ({ m, pauseAfterMs }); }
    notify();
}

void VenomMidiIO::noteSent (const juce::MidiMessage& m)
{
    ++sentCount;
    const juce::ScopedLock sl (monitorLock);
    lastSent = describe (m);
}

void VenomMidiIO::sendNow (const juce::MidiMessage& m)
{
    {
        const juce::ScopedLock sl (portLock);
        if (output == nullptr) return;
        output->sendMessageNow (m);
    }
    noteSent (m);
}

void VenomMidiIO::run()
{
    while (! threadShouldExit())
    {
        // 1) Notes first — timing matters most for playing.
        while (shortFifo.getNumReady() > 0)
        {
            int start1, size1, start2, size2;
            shortFifo.prepareToRead (1, start1, size1, start2, size2);
            if (size1 + size2 == 0) break;
            const auto s = shortBuffer[(size_t) (size1 > 0 ? start1 : start2)];
            shortFifo.finishedRead (1);
            sendNow (juce::MidiMessage (s.b, (int) s.len));
        }

        // 2) One queued SysEx (requests, dumps, mode switches).
        juce::MidiMessage next;
        int pause = -1;
        bool have = false;
        {
            const juce::ScopedLock sl (sysExLock);
            if (! sysExQueue.empty()) { next = sysExQueue.front().first; pause = sysExQueue.front().second; sysExQueue.pop_front(); have = true; }
        }
        if (have)
        {
            sendNow (next);
            wait (pause >= 0 ? pause : (next.getRawDataSize() > 32 ? 300 : 40)); // Venom needs time to digest dumps
            continue;
        }

        // 3) Coalesced single-parameter edits.
        if (anyPending.exchange (false))
        {
            for (int t = 0; t < 3 && ! threadShouldExit(); ++t)
                for (int a = 0; a < kMaxAddr && ! threadShouldExit(); ++a)
                {
                    const int v = pending[(size_t) t][(size_t) a].exchange (-1);
                    if (v < 0) continue;
                    sendNow (venom::makeParamEdit ((venom::ModelType) t, a, v));
                    wait (sysExGapMs.load());
                }
            continue;
        }
        wait (5);
    }
}

void VenomMidiIO::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock()) return;
    ++receivedCount;
    { const juce::ScopedLock sl (monitorLock); lastReceived = describe (m); }

    if (! m.isSysEx())
    {
        juce::MessageManager::callAsync ([this, m, flag = alive] { if (flag->load() && onShortMessageIn) onShortMessageIn (m); });
        return;
    }
    if (! venom::isVenomSysEx (m)) return;

    if (auto dump = venom::parseDump (m))
    {
        sendNow (venom::makeCancel()); // CANCEL, not ACK (ACK makes the Venom resend)
        auto d = *dump;
        juce::MessageManager::callAsync ([this, d, flag = alive] { if (flag->load() && onDump) onDump (d); });
    }
    else if (auto arp = venom::parseArpDump (m))
    {
        sendNow (venom::makeCancel());
        auto a = *arp;
        juce::MessageManager::callAsync ([this, a, flag = alive] { if (flag->load() && onArpDump) onArpDump (a); });
    }
}
