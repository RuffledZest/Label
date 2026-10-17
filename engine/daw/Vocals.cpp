#include "daw/Vocals.h"
#include "daw/Instruments.h"

namespace label::vocals
{

namespace
{
    const juce::Identifier lyricProperty ("lyric");
}

te::Plugin::Ptr create (te::Edit& edit)
{
    return edit.getPluginCache().createNewPlugin (VocalPlugin::xmlTypeName, {});
}

bool isVocal (const te::Track& track)
{
    return instruments::kindOf (track) == "vocal";
}

VocalPlugin* pluginOf (te::AudioTrack& track)
{
    for (auto* plugin : track.pluginList)
        if (auto* vocal = dynamic_cast<VocalPlugin*> (plugin))
            return vocal;

    return nullptr;
}

juce::String lyricOf (const te::MidiNote& note)
{
    const auto lyric = note.state.getProperty (lyricProperty).toString();
    return lyric.isNotEmpty() ? lyric : juce::String (defaultLyric);
}

void setLyric (te::MidiNote& note, const juce::String& lyric, juce::UndoManager* um)
{
    note.state.setProperty (lyricProperty, lyric.trim(), um);
}

std::vector<vocal::VocalNote> notesOf (te::AudioTrack& track)
{
    std::vector<vocal::VocalNote> notes;

    for (auto* clip : track.getClips())
    {
        auto* midi = dynamic_cast<te::MidiClip*> (clip);

        if (midi == nullptr || midi->isMuted())
            continue;

        const auto visible = midi->getPosition().time;

        for (auto* note : midi->getSequence().getNotes())
        {
            if (note->isMute())
                continue;

            const auto range = note->getEditTimeRange (*midi).getIntersectionWith (visible);

            if (range.getLength().inSeconds() < 0.01)
                continue;

            notes.push_back ({ range.getStart().inSeconds(), range.getEnd().inSeconds(), note->getNoteNumber(),
                               lyricOf (*note), (float) note->getVelocity() / 100.0f });
        }
    }

    return notes;
}

juce::String updateRenderer (te::AudioTrack& track)
{
    auto* plugin = pluginOf (track);

    if (plugin == nullptr)
        return {};

    const auto folder = plugin->getVoiceFolder();
    juce::String error;
    std::shared_ptr<const vocal::Voicebank> bank;

    if (folder != juce::File())
    {
        juce::SharedResourcePointer<vocal::VocalEngine> engine;
        bank = engine->getVoicebank (folder, error);
    }

    // A muted track still renders: unmuting it should be instant.
    plugin->getRenderer().setScore (bank, notesOf (track));
    return error;
}

bool waitUntilRendered (te::Edit& edit, int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;

    for (auto* track : te::getAudioTracks (edit))
    {
        if (auto* plugin = pluginOf (*track))
        {
            const auto left = (int) end - (int) juce::Time::getMillisecondCounter();

            if (left <= 0 || ! plugin->getRenderer().waitUntilReady (left))
                return false;
        }
    }

    return true;
}

} // namespace label::vocals
