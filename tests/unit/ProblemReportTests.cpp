// What Help → Report a Problem… adds to a report (engine/bridge/ProblemReport.h).
#include "TestHelpers.h"
#include "bridge/ProblemReport.h"

using namespace label;
using namespace label::test;

TEST_CASE ("problem reports: the version, the system and the audio device")
{
    auto* audio = new juce::DynamicObject();
    audio->setProperty ("driver", "Windows Audio");
    audio->setProperty ("device", "Speakers");
    audio->setProperty ("sampleRate", 48000.0);
    audio->setProperty ("bufferSize", 480);
    const auto text = problemreport::system (juce::var (audio));
    CHECK (text.startsWith (LABEL_PRODUCT_NAME " " LABEL_PRODUCT_VERSION));
    CHECK (text.endsWith ("Audio: Windows Audio, Speakers, 48000 Hz, 480 samples"));
    CHECK (problemreport::system ({}).endsWith ("no device open"));
}

TEST_CASE ("problem reports: the last crash note, from where it happened, unless it's old")
{
    TempFolder temp;
    const auto now = juce::Time::getCurrentTime();
    CHECK (problemreport::lastCrash (temp.dir.getChildFile ("none"), now).text.isEmpty());

    const auto older = temp.dir.getChildFile ("2026-12-01 10-00-00.txt"), newer = temp.dir.getChildFile ("2026-12-02 10-00-00.txt");
    older.replaceWithText ("Label 0.9.0 crashed.\n\n0: Label: older + 0x1\n");
    newer.replaceWithText ("Label 0.9.0 crashed.\n\n0: Label: juce::SystemStats::getStackBacktrace + 0xa3\n1: KiUserExceptionDispatcher + 0x2e\n"
                           "2: Label: juce::var::getObject + 0xf\n3: Label: label::ai::songNotes + 0x259\n");
    older.setLastModificationTime (now - juce::RelativeTime::days (2));
    newer.setLastModificationTime (now - juce::RelativeTime::days (1));

    const auto crash = problemreport::lastCrash (temp.dir, now);
    CHECK (crash.text == "Label 0.9.0 crashed.\nLabel: juce::var::getObject + 0xf\nLabel: label::ai::songNotes + 0x259");
    CHECK (problemreport::lastCrash (temp.dir, now, 1).text == "Label 0.9.0 crashed.\nLabel: juce::var::getObject + 0xf");
    CHECK (problemreport::lastCrash (temp.dir, now + juce::RelativeTime::days (30)).text.isEmpty());

    // A note as crash/CrashNote writes it on Windows: the reason and every step.
    newer.replaceWithText ("LabelPluginHost 0.9.0 (build 6948a1f2) crashed.\r\n\r\nReason: access violation (0xc0000005), writing 0x0\r\n"
                           "0: Some Synth.vst3 + 0x1a2b\r\n1: LabelPluginHost.exe + 0x3c4d (main)\r\n");
    CHECK (problemreport::lastCrash (temp.dir, now).text == "LabelPluginHost 0.9.0 (build 6948a1f2) crashed.\naccess violation (0xc0000005), writing 0x0\n"
                                                             "Some Synth.vst3 + 0x1a2b\nLabelPluginHost.exe + 0x3c4d (main)");

    newer.deleteFile(); // another system's note has no such line: all of it
    CHECK (problemreport::lastCrash (temp.dir, now).text == "Label 0.9.0 crashed.\nLabel: older + 0x1");
}
