#pragma once

#include <juce_events/juce_events.h>

#include <functional>

namespace label
{

/**
    One Label per user, on Linux: starting Label again (say, double-clicking a song in the file
    manager) hands its command line to the running Label, which opens the song.

    JUCE does this itself on Windows and macOS (moreThanOneInstanceAllowed() returning false),
    but on Linux its message broadcast is unimplemented: the second Label saw the first one and
    quit, and the song it was asked to open was dropped. Here the first Label holds a lock and
    listens on a named pipe; a later one finds the lock taken, sends its command line down the
    pipe and quits.

    In plain C++ terms: InterProcessLock is a lock file the OS releases when its process ends
    (even in a crash), so a stale lock never blocks a new Label; the pipe's reading end stays
    open in the running Label, so any number of later launches can each send one message.
*/
class SingleInstance final : private juce::InterprocessConnection
{
public:
    /** onCommandLine is called on the message thread with each later launch's command line. */
    explicit SingleInstance (std::function<void (const juce::String&)> onCommandLine)
        : InterprocessConnection (true), received (std::move (onCommandLine))
    {
    }

    ~SingleInstance() override { disconnect(); }

    /** True if another Label is running: it was sent this command line, and this one should quit.
        False: this is the first Label, now listening for later ones. */
    bool handOff (const juce::String& commandLine)
    {
        if (lock.enter (0))
        {
            createPipe (pipeName(), -1);
            return false;
        }

        // The running Label may be starting up and not listening yet: try for a few seconds.
        for (int attempt = 0; attempt < 30; ++attempt)
        {
            Sender sender;

            if (sender.connectToPipe (pipeName(), 2000)
                && sender.sendMessage ({ commandLine.toRawUTF8(), commandLine.getNumBytesAsUTF8() }))
                return true;

            juce::Thread::sleep (100);
        }

        return true; // another Label holds the lock but isn't answering; still don't start a second one
    }

private:
    /** The sending end, in the Label that hands off (it sends one message and receives none). */
    struct Sender final : juce::InterprocessConnection
    {
        Sender() : InterprocessConnection (false) {}
        ~Sender() override { disconnect(); }
        void connectionMade() override {}
        void connectionLost() override {}
        void messageReceived (const juce::MemoryBlock&) override {}
    };

    static juce::String pipeName()
    {
        // In /tmp, shared by every user: one pipe per user.
        return juce::String (LABEL_PRODUCT_NAME) + "-" + juce::SystemStats::getLogonName() + "-open";
    }

    void connectionMade() override {}
    void connectionLost() override {}

    void messageReceived (const juce::MemoryBlock& message) override
    {
        if (received != nullptr)
            received (juce::String::fromUTF8 (static_cast<const char*> (message.getData()), (int) message.getSize()));
    }

    juce::InterProcessLock lock { juce::String (LABEL_PRODUCT_NAME) + "-single-instance" };
    std::function<void (const juce::String&)> received;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SingleInstance)
};

} // namespace label
