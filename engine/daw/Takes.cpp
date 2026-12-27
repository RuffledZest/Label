#include "daw/Takes.h"
#include "daw/ClipLoop.h"
#include "daw/ClipStretch.h"
#include "daw/ClipTempo.h"
#include "daw/PlainAudio.h"
#include "daw/TrackCopy.h"

namespace label::takes
{

namespace
{
    constexpr double epsilon = 1.0e-6;

    /** Takes and recordings this close count as touching, not overlapping. */
    constexpr double overlapSeconds = 0.010;

    const juce::Identifier folderType ("LABELTAKEFOLDER");
    const juce::Identifier takeType ("TAKE");
    const juce::Identifier segmentType ("SEGMENT");
    const juce::Identifier folderProperty ("labelTakeFolder");

    const juce::Identifier idId ("id"), nameId ("name"), startId ("start"), endId ("end"), offsetId ("offset"),
                           sourceId ("source"), gainId ("gainDb"), takeId ("take"), nextId ("nextTake"),
                           speedId ("speed"), pitchId ("pitch"), qualityId ("stretchQuality");

    double fileSeconds (te::Engine& engine, const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (file));
        return reader != nullptr && reader->sampleRate > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    }

    int newTakeId (const Folder& f)
    {
        int id = 0;
        for (const auto& t : f.takes)
            id = std::max (id, t.id);
        return id + 1;
    }

    /** Lays another folder's takes and comp into f (its comp plays where it played). */
    void merge (Folder& f, const Folder& other)
    {
        f.start = std::min (f.start, other.start);
        f.end = std::max (f.end, other.end);
        normalise (f);

        std::map<int, int> ids;

        for (auto take : other.takes)
        {
            const auto id = newTakeId (f);
            ids[take.id] = id;
            take.id = id;
            f.takes.push_back (take);
        }

        for (const auto& segment : other.comp)
            if (segment.take >= 0)
                swipe (f, ids[segment.take], segment.start, segment.end);

        f.nextTakeNumber = std::max (f.nextTakeNumber, (int) f.takes.size() + 1);
    }

    void realise (te::AudioTrack& track, const Folder& f, juce::UndoManager* um)
    {
        for (const auto& p : plan (f))
        {
            const auto* take = f.find (p.take);

            if (take == nullptr)
                continue;

            const auto start = tracktion::TimePosition::fromSeconds (p.start);
            const auto end = tracktion::TimePosition::fromSeconds (p.end);
            auto clip = track.insertWaveClip (f.name, take->file, { { start, end }, tracktion::TimeDuration::fromSeconds (p.offset) }, false);

            if (clip == nullptr)
                continue;

            playAsRecorded (*clip, { start, end }, tracktion::TimeDuration::fromSeconds (p.offset));

            // How the take played when it was a clip; then the range again (a speed scales it).
            if (const auto q = clipstretch::qualityNamed (take->quality))
                clipstretch::setQuality (*clip, *q);
            if (take->speed != 1.0)
                clipstretch::setSpeed (*clip, take->speed);
            if (take->pitch != 0.0)
                clipstretch::setPitch (*clip, take->pitch);
            clip->setPosition ({ { start, end }, tracktion::TimeDuration::fromSeconds (p.offset) });

            // Absolute in memory, as imported clips are (project.json stores folders relative).
            clip->getSourceFileReference().setToFile (take->file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
            clip->setGainDB ((float) take->gainDb);
            clip->setFadeInType (te::AudioFadeCurve::convex);
            clip->setFadeOutType (te::AudioFadeCurve::convex);
            clip->setFadeIn (tracktion::TimeDuration::fromSeconds (p.fadeIn));
            clip->setFadeOut (tracktion::TimeDuration::fromSeconds (p.fadeOut));
            clip->state.setProperty (folderProperty, f.id, um);
        }
    }

    void removeClipsOf (te::Edit& edit, const juce::String& id)
    {
        // Collected first: removing a clip changes the track's clip list.
        juce::ReferenceCountedArray<te::Clip> doomed;

        for (auto* track : te::getAudioTracks (edit))
            for (auto* clip : track->getClips())
                if (folderIdOf (*clip) == id)
                    doomed.add (clip);

        for (auto* clip : doomed)
            clip->removeFromParent();
    }
}

//==============================================================================
const Take* Folder::find (int wanted) const
{
    for (const auto& t : takes)
        if (t.id == wanted)
            return &t;

    return nullptr;
}

juce::Range<double> Folder::extent() const
{
    if (takes.empty())
        return { start, end };

    auto from = takes.front().start, to = takes.front().end;

    for (const auto& t : takes)
    {
        from = std::min (from, t.start);
        to = std::max (to, t.end);
    }

    return { from, to };
}

void normalise (Folder& f)
{
    f.end = std::max (f.end, f.start);

    auto comp = f.comp;
    std::stable_sort (comp.begin(), comp.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });

    std::vector<Segment> pieces;
    auto cursor = f.start;

    const auto add = [&] (double from, double to, int take)
    {
        if (to - from > epsilon)
            pieces.push_back ({ from, to, take });
    };

    for (const auto& segment : comp)
    {
        const auto from = std::max (segment.start, cursor);
        const auto to = std::min (segment.end, f.end);

        if (to - from <= epsilon)
            continue;

        add (cursor, from, -1);

        // A take plays only where it has audio; the rest of the segment is silent.
        if (const auto* take = f.find (segment.take))
        {
            const auto covered = juce::Range<double> (from, to).getIntersectionWith ({ take->start, take->end });
            add (from, covered.getStart(), -1);
            add (covered.getStart(), covered.getEnd(), segment.take);
            add (std::max (from, covered.getEnd()), to, -1);
        }
        else
        {
            add (from, to, -1);
        }

        cursor = to;
    }

    add (cursor, f.end, -1);

    // Neighbours playing the same take are one segment.
    f.comp.clear();

    for (const auto& piece : pieces)
    {
        if (! f.comp.empty() && f.comp.back().take == piece.take && std::abs (f.comp.back().end - piece.start) < epsilon)
            f.comp.back().end = piece.end;
        else
            f.comp.push_back (piece);
    }
}

void swipe (Folder& f, int id, double from, double to)
{
    const auto* take = f.find (id);

    if (take == nullptr)
        return;

    from = std::max ({ from, f.start, take->start });
    to = std::min ({ to, f.end, take->end });

    if (to - from <= epsilon)
        return;

    std::vector<Segment> comp;

    for (const auto& segment : f.comp)
    {
        if (segment.start < from)
            comp.push_back ({ segment.start, std::min (segment.end, from), segment.take });

        if (segment.end > to)
            comp.push_back ({ std::max (segment.start, to), segment.end, segment.take });
    }

    comp.push_back ({ from, to, id });
    f.comp = std::move (comp);
    normalise (f);
}

std::vector<int> addTakes (Folder& f, std::vector<Take> recordings)
{
    std::vector<int> ids;

    if (recordings.empty())
        return ids;

    if (f.takes.empty())
    {
        f.start = recordings.front().start;
        f.end = recordings.front().end;
    }

    for (const auto& r : recordings)
    {
        f.start = std::min (f.start, r.start);
        f.end = std::max (f.end, r.end);
    }

    normalise (f);

    for (auto& r : recordings)
    {
        r.id = newTakeId (f);

        if (r.name.isEmpty())
            r.name = "Take " + juce::String (std::max (f.nextTakeNumber, (int) f.takes.size() + 1));

        f.nextTakeNumber = std::max (f.nextTakeNumber, (int) f.takes.size() + 1) + 1;
        f.takes.push_back (r);
        ids.push_back (r.id);
        swipe (f, r.id, r.start, r.end);
    }

    return ids;
}

void removeTake (Folder& f, int id)
{
    std::vector<juce::Range<double>> holes;

    for (auto& segment : f.comp)
    {
        if (segment.take == id)
        {
            holes.push_back ({ segment.start, segment.end });
            segment.take = -1;
        }
    }

    std::erase_if (f.takes, [id] (const Take& t) { return t.id == id; });
    normalise (f);

    // Oldest first, so the newest take with audio there ends up playing.
    for (const auto& take : f.takes)
        for (const auto& hole : holes)
            swipe (f, take.id, hole.getStart(), hole.getEnd());
}

Folder shifted (Folder f, double dt)
{
    dt = std::max (dt, -f.extent().getStart());
    f.start += dt;
    f.end += dt;

    for (auto& t : f.takes)
    {
        t.start += dt;
        t.end += dt;
    }

    for (auto& s : f.comp)
    {
        s.start += dt;
        s.end += dt;
    }

    return f;
}

Folder trimmed (Folder f, double from, double to)
{
    const auto extent = f.extent();
    from = std::max (from, extent.getStart());
    to = std::min (to, extent.getEnd());

    if (to - from <= epsilon)
        return f;

    const auto oldStart = f.start, oldEnd = f.end;
    const auto leftTake = f.comp.empty() ? -1 : f.comp.front().take;
    const auto rightTake = f.comp.empty() ? -1 : f.comp.back().take;

    f.start = from;
    f.end = to;
    normalise (f);

    if (from < oldStart && leftTake >= 0)
        swipe (f, leftTake, from, oldStart);

    if (to > oldEnd && rightTake >= 0)
        swipe (f, rightTake, oldEnd, to);

    return f;
}

std::vector<ClipPlan> plan (const Folder& f)
{
    std::vector<ClipPlan> clips;

    for (const auto& segment : f.comp)
        if (segment.take >= 0)
            clips.push_back ({ segment.take, segment.start, segment.end, 0, 0, 0 });

    constexpr auto half = crossfadeSeconds / 2;

    for (size_t i = 0; i < clips.size(); ++i)
    {
        auto& c = clips[i];
        const auto* take = f.find (c.take);

        // A join with another take: both run on past it a little and crossfade, centred on the
        // join where both have the audio for it.
        if (i + 1 < clips.size() && std::abs (clips[i + 1].start - c.end) < epsilon)
        {
            auto& next = clips[i + 1];
            const auto* nextTake = f.find (next.take);
            const auto join = c.end;
            auto end = std::min (join + half, take->end);
            auto start = std::max (join - half, nextTake->start);

            // One side short of audio: the other covers the whole crossfade.
            if (end - join < half)
                start = std::max (join - (crossfadeSeconds - (end - join)), nextTake->start);

            if (join - start < half)
                end = std::min (join + (crossfadeSeconds - (join - start)), take->end);

            c.end = end;
            next.start = start;
            c.fadeOut = next.fadeIn = std::max (0.0, end - start);
        }
    }

    // A cut into silence inside the folder gets a short fade, so it doesn't click.
    for (size_t i = 0; i < clips.size(); ++i)
    {
        auto& c = clips[i];

        if (c.fadeIn <= 0 && c.start > f.start + epsilon)
            c.fadeIn = half;

        if (c.fadeOut <= 0 && c.end < f.end - epsilon)
            c.fadeOut = half;

        const auto length = c.end - c.start;
        c.fadeIn = std::min (c.fadeIn, length / 2);
        c.fadeOut = std::min (c.fadeOut, length / 2);

        const auto* take = f.find (c.take);
        c.offset = take->offset + (c.start - take->start);
    }

    return clips;
}

//==============================================================================
juce::ValueTree toState (const Folder& f)
{
    juce::ValueTree tree (folderType);
    tree.setProperty (idId, f.id, nullptr);
    tree.setProperty (nameId, f.name, nullptr);
    tree.setProperty (startId, f.start, nullptr);
    tree.setProperty (endId, f.end, nullptr);
    tree.setProperty (nextId, f.nextTakeNumber, nullptr);

    for (const auto& t : f.takes)
    {
        juce::ValueTree take (takeType);
        take.setProperty (idId, t.id, nullptr);
        take.setProperty (nameId, t.name, nullptr);
        take.setProperty (sourceId, t.file.getFullPathName(), nullptr);
        take.setProperty (startId, t.start, nullptr);
        take.setProperty (endId, t.end, nullptr);
        take.setProperty (offsetId, t.offset, nullptr);
        take.setProperty (gainId, t.gainDb, nullptr);
        if (t.speed != 1.0)     take.setProperty (speedId, t.speed, nullptr);
        if (t.pitch != 0.0)     take.setProperty (pitchId, t.pitch, nullptr);
        if (t.quality.isNotEmpty()) take.setProperty (qualityId, t.quality, nullptr);
        tree.appendChild (take, nullptr);
    }

    for (const auto& s : f.comp)
    {
        juce::ValueTree segment (segmentType);
        segment.setProperty (startId, s.start, nullptr);
        segment.setProperty (endId, s.end, nullptr);
        segment.setProperty (takeId, s.take, nullptr);
        tree.appendChild (segment, nullptr);
    }

    return tree;
}

Folder fromState (const juce::ValueTree& tree)
{
    Folder f;
    f.id = tree[idId].toString();
    f.name = tree[nameId].toString();
    f.start = tree[startId];
    f.end = tree[endId];
    f.nextTakeNumber = tree.getProperty (nextId, 1);

    for (const auto& child : tree)
    {
        if (child.hasType (takeType))
            f.takes.push_back ({ (int) child[idId], child[nameId].toString(), juce::File (child[sourceId].toString()),
                                 child[startId], child[endId], child[offsetId], child[gainId],
                                 (double) child.getProperty (speedId, 1.0), (double) child.getProperty (pitchId, 0.0),
                                 child[qualityId].toString() });
        else if (child.hasType (segmentType))
            f.comp.push_back ({ child[startId], child[endId], (int) child[takeId] });
    }

    return f;
}

std::vector<Folder> foldersOf (const te::AudioTrack& track)
{
    std::vector<Folder> folders;

    for (const auto& child : track.state)
        if (child.hasType (folderType))
            folders.push_back (fromState (child));

    return folders;
}

std::optional<Folder> findFolder (te::Edit& edit, const juce::String& id, te::AudioTrack** trackOut)
{
    if (id.isEmpty())
        return std::nullopt;

    for (auto* track : te::getAudioTracks (edit))
    {
        if (const auto child = track->state.getChildWithProperty (idId, id); child.hasType (folderType))
        {
            if (trackOut != nullptr)
                *trackOut = track;

            return fromState (child);
        }
    }

    return std::nullopt;
}

juce::String folderIdOf (const te::Clip& clip)
{
    return clip.state[folderProperty].toString();
}

void relocate (te::Edit& edit, const juce::File& from, const juce::File& to)
{
    for (auto* track : te::getAudioTracks (edit))
        for (auto folder : track->state)
            if (folder.hasType (folderType))
                for (auto take : folder)
                    if (const juce::File file (take[sourceId].toString()); take.hasType (takeType) && file.isAChildOf (from))
                        take.setProperty (sourceId, to.getChildFile (file.getRelativePathFrom (from)).getFullPathName(), nullptr);
}

juce::String newId (te::Edit& edit)
{
    return edit.createNewItemID().toString();
}

void store (te::AudioTrack& track, const Folder& folder, juce::UndoManager* um)
{
    auto f = folder;
    normalise (f);
    remove (track.edit, f.id, um);
    track.state.appendChild (toState (f), um);
    realise (track, f, um);
}

void remove (te::Edit& edit, const juce::String& id, juce::UndoManager* um)
{
    removeClipsOf (edit, id);

    for (auto* track : te::getAudioTracks (edit))
        for (int i = track->state.getNumChildren(); --i >= 0;)
            if (const auto child = track->state.getChild (i); child.hasType (folderType) && child[idId].toString() == id)
                track->state.removeChild (i, um);
}

void flatten (te::Edit& edit, const juce::String& id, juce::UndoManager* um)
{
    for (auto* track : te::getAudioTracks (edit))
        for (auto* clip : track->getClips())
            if (folderIdOf (*clip) == id)
                clip->state.removeProperty (folderProperty, um);

    remove (edit, id, um);
}

te::AudioTrack* copyToNewTrack (te::AudioTrack& track, const Folder& folder, int takeId, juce::String& error, juce::UndoManager* um)
{
    const auto* take = folder.find (takeId);
    if (take == nullptr)
    {
        error = "That take no longer exists.";
        return nullptr;
    }

    auto* copy = trackcopy::duplicate (track, error);
    if (copy == nullptr)
        return nullptr;

    for (const auto& f : foldersOf (*copy))
        remove (track.edit, f.id, um);
    for (int i = copy->getClips().size(); --i >= 0;)
        copy->getClips()[i]->removeFromParent();

    // A folder of just this take, playing all of it, then made an ordinary clip.
    Folder alone;
    alone.id = newId (track.edit);
    alone.name = folder.name + " " + take->name;
    alone.takes = { *take };
    alone.start = take->start; // also where the folder was trimmed or split since
    alone.end = take->end;
    alone.comp = { { alone.start, alone.end, take->id } };
    store (*copy, alone, um);
    flatten (track.edit, alone.id, um);
    return copy;
}

juce::String addRecording (te::AudioTrack& track, te::WaveAudioClip& recorded, juce::UndoManager* um)
{
    auto& edit = track.edit;
    const auto position = recorded.getPosition();
    const auto start = position.getStart().inSeconds(), end = position.getEnd().inSeconds();
    const auto gain = (double) recorded.getGainDB();

    // The recording's takes: one per loop pass (Tracktion split them into files), else the clip.
    std::vector<Take> fresh;
    auto passes = recorded.state.getChildWithName (te::IDs::TAKES);

    if (passes.getNumChildren() > 1)
    {
        for (auto pass : passes)
        {
            const auto file = te::SourceFileReference (edit, pass, te::IDs::source).getFile();

            // Tracktion lists the first pass's file twice.
            if (std::any_of (fresh.begin(), fresh.end(), [&] (const Take& t) { return t.file == file; }))
                continue;

            if (const auto length = fileSeconds (edit.engine, file); length > overlapSeconds)
                fresh.push_back ({ 0, {}, file, start, std::min (end, start + length), 0, gain });
        }
    }

    if (passes.isValid())
        recorded.state.removeChild (passes, um); // Tracktion's own takes need its project database

    if (fresh.empty())
        fresh.push_back ({ 0, {}, recorded.getSourceFileReference().getFile(), start, end, position.getOffset().inSeconds(), gain });

    auto range = juce::Range<double> (fresh.front().start, fresh.front().end);
    for (const auto& t : fresh)
        range = range.getUnionWith ({ t.start, t.end });

    const auto overlaps = [&] (double from, double to) { return std::min (to, range.getEnd()) - std::max (from, range.getStart()) > overlapSeconds; };

    std::vector<Folder> folders;
    for (auto& f : foldersOf (track))
        if (overlaps (f.start, f.end))
            folders.push_back (f);

    // A take plays once: a clip that repeats becomes its repeats first.
    for (auto* clip : juce::Array<te::Clip*> (track.getClips()))
        if (clip != &recorded && cliploop::loops (*clip) && overlaps (clip->getPosition().getStart().inSeconds(), clip->getPosition().getEnd().inSeconds()))
            cliploop::separate (*clip, um);

    std::vector<te::WaveAudioClip*> clips;
    for (auto* clip : track.getClips())
        if (auto* wave = dynamic_cast<te::WaveAudioClip*> (clip); wave != nullptr && wave != &recorded && folderIdOf (*wave).isEmpty())
            if (const auto p = wave->getPosition(); overlaps (p.getStart().inSeconds(), p.getEnd().inSeconds()))
                clips.push_back (wave);

    // A lone take over empty space is just a clip.
    if (folders.empty() && clips.empty() && fresh.size() == 1)
        return {};

    Folder f;

    if (! folders.empty())
    {
        f = folders.front();

        for (size_t i = 1; i < folders.size(); ++i)
            merge (f, folders[i]);
    }
    else
    {
        f.id = newId (edit);
        f.name = track.getName();
    }

    // Clips the recording overlaps become takes, playing where they did.
    std::stable_sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->getPosition().getStart() < b->getPosition().getStart(); });
    std::vector<Take> existing, muted;

    for (auto* clip : clips)
    {
        const auto p = clip->getPosition();
        const auto quality = clipstretch::qualityOf (*clip);
        (clip->isMuted() ? muted : existing).push_back ({ 0, clip->getName(), clip->getSourceFileReference().getFile(),
                              p.getStart().inSeconds(), p.getEnd().inSeconds(), p.getOffset().inSeconds(), clip->getGainDB(),
                              juce::jlimit (clipstretch::minSpeed, clipstretch::maxSpeed, cliptempo::speedOf (*clip)), clipstretch::pitchOf (*clip),
                              quality == clipstretch::Quality::best ? juce::String() : clipstretch::nameOf (quality) });
    }

    // A muted clip is kept as a take that doesn't play.
    const auto comp = f.comp;
    (void) addTakes (f, std::move (muted));
    f.comp = comp;
    normalise (f);

    (void) addTakes (f, std::move (existing));
    (void) addTakes (f, std::move (fresh));

    for (size_t i = 1; i < folders.size(); ++i)
        remove (edit, folders[i].id, um);

    for (auto* clip : clips)
        clip->removeFromParent();

    recorded.removeFromParent();
    store (track, f, um);
    return f.id;
}

bool isFolderState (const juce::ValueTree& tree)
{
    return tree.hasType (folderType);
}

} // namespace label::takes
