#include "daw/ProjectFormat.h"

namespace label::format
{

using namespace tracktion::literals;

namespace
{
    juce::var object()                              { return juce::var (new juce::DynamicObject()); }
    void set (juce::var& o, const char* key, juce::var value) { o.getDynamicObject()->setProperty (key, std::move (value)); }

    double number (const juce::var& o, const char* key, double fallback)
    {
        const auto& v = o[key];
        return (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : fallback;
    }

    bool flag (const juce::var& o, const char* key, bool fallback)
    {
        const auto& v = o[key];
        return v.isBool() ? (bool) v : fallback;
    }

    juce::String sourcePathFor (const juce::File& file, const juce::File& bundleDir)
    {
        if (file.isAChildOf (bundleDir))
            return file.getRelativePathFrom (bundleDir).replaceCharacter ('\\', '/');

        return file.getFullPathName();
    }

    juce::File resolveSource (const juce::String& path, const juce::File& bundleDir)
    {
        return juce::File::isAbsolutePath (path) ? juce::File (path) : bundleDir.getChildFile (path);
    }

    juce::var writeClip (te::WaveAudioClip& clip, const juce::File& bundleDir)
    {
        const auto position = clip.getPosition();

        auto c = object();
        set (c, "name", clip.getName());
        set (c, "source", sourcePathFor (clip.getSourceFileReference().getFile(), bundleDir));
        set (c, "start", position.getStart().inSeconds());
        set (c, "length", position.getLength().inSeconds());
        set (c, "offset", position.getOffset().inSeconds());
        set (c, "gainDb", clip.getGainDB());
        return c;
    }

    juce::var writeTrack (te::AudioTrack& track, const juce::File& bundleDir)
    {
        auto t = object();
        set (t, "type", "audio");
        set (t, "name", track.getName());
        set (t, "colour", "#" + track.getColour().toDisplayString (false));
        set (t, "mute", track.isMuted (false));
        set (t, "solo", track.isSolo (false));

        if (auto* vp = track.getVolumePlugin())
        {
            set (t, "volumeDb", vp->getVolumeDb());
            set (t, "pan", vp->getPan());
        }

        juce::Array<juce::var> clips;

        for (auto* clip : track.getClips())
            if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip))
                clips.add (writeClip (*wave, bundleDir));

        set (t, "clips", clips);
        return t;
    }
}

juce::var write (te::Edit& edit, const juce::File& bundleDir)
{
    auto project = object();
    set (project, "format", formatName);
    set (project, "version", currentVersion);
    set (project, "savedWith", juce::String (LABEL_PRODUCT_NAME) + " " + LABEL_PRODUCT_VERSION);

    auto tempo = object();
    auto& tempoSequence = edit.tempoSequence;
    set (tempo, "bpm", tempoSequence.getTempo (0)->getBpm());

    auto* timeSig = tempoSequence.getTimeSig (0);
    set (tempo, "timeSignature", juce::Array<juce::var> { timeSig->numerator.get(), timeSig->denominator.get() });
    set (project, "tempo", tempo);

    auto master = object();
    if (auto mv = edit.getMasterVolumePlugin())
        set (master, "volumeDb", mv->getVolumeDb());
    set (project, "master", master);

    juce::Array<juce::var> tracks;

    for (auto* track : te::getAudioTracks (edit))
        tracks.add (writeTrack (*track, bundleDir));

    set (project, "tracks", tracks);
    return project;
}

juce::Result migrate (juce::var& project)
{
    if (project["format"].toString() != formatName)
        return juce::Result::fail ("This isn't a " LABEL_PRODUCT_NAME " project file.");

    const auto version = (int) project["version"];

    if (version < 1)
        return juce::Result::fail ("The project file has no valid version.");

    if (version > currentVersion)
        return juce::Result::fail ("This project was saved by a newer version of " LABEL_PRODUCT_NAME
                                   ". Update the app to open it.");

    // Migration steps go here, oldest first, each one bumping "version" by one. For example:
    //   if ((int) project["version"] == 1) { ...rename fields...; set (project, "version", 2); }

    return juce::Result::ok();
}

juce::Result read (const juce::var& input, te::Edit& edit, const juce::File& bundleDir, juce::StringArray& warnings)
{
    auto project = input;

    if (auto result = migrate (project); result.failed())
        return result;

    const auto& tempo = project["tempo"];
    edit.tempoSequence.getTempo (0)->setBpm (juce::jlimit (20.0, 999.0, number (tempo, "bpm", 120.0)));

    if (auto* sig = tempo["timeSignature"].getArray(); sig != nullptr && sig->size() == 2)
    {
        auto* timeSig = edit.tempoSequence.getTimeSig (0);
        timeSig->numerator = juce::jlimit (1, 32, (int) sig->getReference (0));
        timeSig->denominator = juce::jlimit (1, 32, (int) sig->getReference (1));
    }

    if (auto mv = edit.getMasterVolumePlugin())
        mv->setVolumeDb ((float) number (project["master"], "volumeDb", 0.0));

    if (auto* tracks = project["tracks"].getArray())
    {
        for (const auto& t : *tracks)
        {
            if (t["type"].toString() != "audio")
                continue;

            auto track = edit.insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (edit), nullptr);

            if (track == nullptr)
                return juce::Result::fail ("Couldn't create a track.");

            track->setName (t["name"].toString());

            // "#RRGGBB"; always opaque.
            if (const auto hex = t["colour"].toString().trimCharactersAtStart ("#"); hex.length() == 6 && hex.containsOnly ("0123456789abcdefABCDEF"))
                track->setColour (juce::Colour ((juce::uint32) (0xff000000u | (juce::uint32) hex.getHexValue32())));

            track->setMute (flag (t, "mute", false));
            track->setSolo (flag (t, "solo", false));

            if (auto* vp = track->getVolumePlugin())
            {
                vp->setVolumeDb ((float) number (t, "volumeDb", 0.0));
                vp->setPan ((float) number (t, "pan", 0.0));
            }

            if (auto* clips = t["clips"].getArray())
            {
                for (const auto& c : *clips)
                {
                    const auto source = resolveSource (c["source"].toString(), bundleDir);

                    if (! source.existsAsFile())
                        warnings.addIfNotAlreadyThere ("Missing audio file: " + c["source"].toString());

                    const auto start = tracktion::TimePosition::fromSeconds (number (c, "start", 0.0));
                    const auto length = tracktion::TimeDuration::fromSeconds (juce::jmax (0.001, number (c, "length", 1.0)));
                    const auto offset = tracktion::TimeDuration::fromSeconds (juce::jmax (0.0, number (c, "offset", 0.0)));

                    auto clip = track->insertWaveClip (c["name"].toString(), source,
                                                       { { start, start + length }, offset }, false);

                    if (clip != nullptr)
                    {
                        clip->getSourceFileReference().setToFile (source, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                        clip->setGainDB ((float) number (c, "gainDb", 0.0));
                    }
                }
            }
        }
    }

    return juce::Result::ok();
}

} // namespace label::format
