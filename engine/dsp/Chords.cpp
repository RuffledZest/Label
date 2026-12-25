#include "dsp/Chords.h"
#include "daw/SongKey.h"

#include <algorithm>
#include <limits>

namespace label
{

namespace
{
    bool inScale (const ChordMaker::Settings& s, int note)
    {
        return ((s.scale >> (((note - s.root) % 12 + 12) % 12)) & 1) != 0;
    }

    /** A song key's scale as bits, by its place in songkey::scales(). No key: C major, so that chords
        "in key" sound like chords. */
    int bitsOf (const juce::String& scale)
    {
        static const std::array<std::vector<int>, 5> steps { { { 0, 2, 4, 5, 7, 9, 11 },
                                                               { 0, 2, 3, 5, 7, 8, 10 },
                                                               { 0, 2, 3, 5, 7, 8, 11 },
                                                               { 0, 2, 4, 7, 9 },
                                                               { 0, 3, 5, 7, 10 } } };
        int bits = 0;
        for (const auto step : steps[(size_t) juce::jlimit (0, (int) steps.size() - 1, songkey::scales().indexOf (scale))])
            bits |= 1 << step;
        return bits;
    }
}

const std::array<ChordMaker::Chord, 13>& ChordMaker::chords()
{
    static const std::array<Chord, 13> list { { { "Triad in key", true, 2, { 2, 4 } },
                                                { "Seventh in key", true, 3, { 2, 4, 6 } },
                                                { "Major", false, 2, { 4, 7 } },
                                                { "Minor", false, 2, { 3, 7 } },
                                                { "Major 7th", false, 3, { 4, 7, 11 } },
                                                { "Minor 7th", false, 3, { 3, 7, 10 } },
                                                { "Dominant 7th", false, 3, { 4, 7, 10 } },
                                                { "Suspended 2nd", false, 2, { 2, 7 } },
                                                { "Suspended 4th", false, 2, { 5, 7 } },
                                                { "Diminished", false, 2, { 3, 6 } },
                                                { "Augmented", false, 2, { 4, 8 } },
                                                { "Fifth", false, 1, { 7 } },
                                                { "Octave", false, 1, { 12 } } } };
    return list;
}

ChordMaker::Notes ChordMaker::notesFor (const Settings& s, int key)
{
    const auto& c = chords()[(size_t) juce::jlimit (0, (int) chords().size() - 1, s.chord)];
    auto root = key;
    if (c.inKey)
        for (int down = 0; down < 12 && root > 0 && ! inScale (s, root); ++down)
            --root;

    Notes made;
    const auto put = [&made] (int note)
    {
        const auto end = made.note.begin() + made.size;
        if (note >= 0 && note <= 127 && made.size < mostNotes && std::find (made.note.begin(), end, note) == end)
            made.note[(size_t) made.size++] = note;
    };

    put (root);
    for (int i = 0, nth = 0, note = root; i < c.count; ++i)
    {
        if (! c.inKey)
        {
            put (root + c.above[(size_t) i]);
            continue;
        }
        while (nth < c.above[(size_t) i] && note < 127)
            if (inScale (s, ++note))
                ++nth;
        if (nth == c.above[(size_t) i])
            put (note);
    }

    // An octave has one shape only.
    if (c.above[0] < 12)
    {
        const auto chord = std::exchange (made, {});
        const auto top = root - ((root - s.root) % 12 + 12) % 12 + 12; // the key's root above this note
        for (int i = 0; i < chord.size; ++i)
        {
            auto note = chord.note[(size_t) i];
            if (s.shape == smooth)
                while (note >= top)
                    note -= 12;
            else if (i < s.shape && i < chord.size - 1 && note + 12 <= 127)
                note += 12;
            put (note);
        }
    }

    if (s.bass)
        put (root - 12);

    std::sort (made.note.begin(), made.note.begin() + made.size);
    return made;
}

void ChordMaker::reset()
{
    numHeld = 0;
    for (auto& channel : sounding)
        channel.fill (0);
}

int ChordMaker::find (int key, int channel) const
{
    for (int i = 0; i < numHeld; ++i)
        if (held[(size_t) i].key == key && held[(size_t) i].channel == channel)
            return i;
    return -1;
}

void ChordMaker::start (Held& h, Voice& v, double time, te::MidiMessageArray& out)
{
    auto& count = sounding[(size_t) (h.channel - 1)][(size_t) v.note];
    if (count > 0) // another key's chord has this note: it is struck again
        out.addMidiMessage (juce::MidiMessage::noteOff (h.channel, v.note), time, h.source);
    out.addMidiMessage (juce::MidiMessage::noteOn (h.channel, v.note, h.velocity), time, h.source);
    ++count;
    v.waiting = false;
}

void ChordMaker::letGo (int index, double time, te::MidiMessageArray& out)
{
    const auto& h = held[(size_t) index];
    for (int i = 0; i < h.size; ++i)
    {
        const auto& v = h.voices[(size_t) i];
        if (v.waiting)
            continue; // a strum let go of half-way: its last notes aren't played
        auto& count = sounding[(size_t) (h.channel - 1)][(size_t) v.note];
        if (count > 0 && --count == 0)
            out.addMidiMessage (juce::MidiMessage::noteOff (h.channel, v.note), time, h.source);
    }
    std::copy (held.begin() + index + 1, held.begin() + numHeld, held.begin() + index);
    --numHeld;
}

void ChordMaker::press (const Settings& s, const te::MidiMessageWithSource& m, te::MidiMessageArray& out)
{
    const auto time = m.getTimeStamp();
    if (const auto again = find (m.getNoteNumber(), m.getChannel()); again >= 0)
        letGo (again, time, out);
    if (numHeld == mostKeys)
        letGo (0, time, out);

    auto& h = held[(size_t) numHeld++];
    const auto notes = notesFor (s, m.getNoteNumber());
    h.key = m.getNoteNumber();
    h.channel = m.getChannel();
    h.velocity = m.getFloatVelocity();
    h.source = m.mpeSourceID;
    h.size = notes.size;
    for (int i = 0; i < notes.size; ++i)
    {
        auto& v = h.voices[(size_t) i];
        v = { notes.note[(size_t) i], time + (notes.size > 1 ? s.strum * i / (notes.size - 1) : 0.0), true };
        if (v.due <= time)
            start (h, v, time, out);
    }
}

void ChordMaker::playDue (double until, te::MidiMessageArray& out)
{
    for (;;)
    {
        Held* first = nullptr;
        Voice* next = nullptr;
        for (int k = 0; k < numHeld; ++k)
            for (int i = 0; i < held[(size_t) k].size; ++i)
                if (auto& v = held[(size_t) k].voices[(size_t) i]; v.waiting && v.due < until && (next == nullptr || v.due < next->due))
                {
                    first = &held[(size_t) k];
                    next = &v;
                }
        if (next == nullptr)
            return;
        start (*first, *next, juce::jmax (0.0, next->due), out);
    }
}

void ChordMaker::process (const Settings& s, double seconds, const te::MidiMessageArray& in, te::MidiMessageArray& out)
{
    out.isAllNotesOff = in.isAllNotesOff;
    if (in.isAllNotesOff) // started, stopped or jumped
        reset();

    for (const auto& m : in)
    {
        playDue (m.getTimeStamp(), out);

        if (m.isNoteOn())
            press (s, m, out);
        else if (const auto index = m.isNoteOff() ? find (m.getNoteNumber(), m.getChannel()) : -1; index >= 0)
            letGo (index, m.getTimeStamp(), out);
        else
        {
            if (m.isAllNotesOff() || m.isAllSoundOff())
                reset();
            out.add (m);
        }
    }

    playDue (seconds, out);

    for (int k = 0; k < numHeld; ++k)
        for (auto& v : held[(size_t) k].voices)
            v.due -= seconds;
}

//==============================================================================
const char* ChordsPlugin::xmlTypeName = "labelChords";

ChordsPlugin::SongKeyWatch::SongKeyWatch (te::Edit& e) : edit (e), song (e.state)
{
    read();
    song.addListener (this);
}

ChordsPlugin::SongKeyWatch::~SongKeyWatch()
{
    song.removeListener (this);
}

void ChordsPlugin::SongKeyWatch::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier&)
{
    if (tree == song) // the song's own settings, not its tracks'
        read();
}

void ChordsPlugin::SongKeyWatch::read()
{
    const auto key = songkey::keyOf (edit).value_or (songkey::Key { 0, "Major" });
    rootAndScale = (key.root << 12) | bitsOf (key.scale);
}

ChordsPlugin::ChordsPlugin (te::PluginCreationInfo info)
    : te::Plugin (info), songKey (edit)
{
    constexpr auto last = (float) (std::tuple_size_v<std::remove_cvref_t<decltype (ChordMaker::chords())>> - 1);
    chordParam = add (chord, "chord", "Chord", { 0.0f, last, 1.0f }, 0.0f,
                      [] (float v) { return juce::String (ChordMaker::chords()[(size_t) juce::jlimit (0, (int) ChordMaker::chords().size() - 1, juce::roundToInt (v))].name); });
    shapeParam = add (shape, "shape", "Shape", { 0.0f, 3.0f, 1.0f }, (float) ChordMaker::smooth, [] (float v)
                      { return juce::StringArray { "Root at the bottom", "First inversion", "Second inversion", "Close together" }[juce::roundToInt (v)]; });
    bassParam = add (bass, "bass", "Bass note", { 0.0f, 1.0f, 1.0f }, 0.0f, [] (float v) { return juce::String (v >= 0.5f ? "On" : "Off"); });
    strumParam = add (strum, "strum", "Strum", { 0.0f, 0.3f }, 0.0f, [] (float v) { return juce::String (juce::roundToInt (v * 1000.0f)) + " ms"; });
}

te::AutomatableParameter::Ptr ChordsPlugin::add (juce::CachedValue<float>& value, const char* id, const char* name, juce::NormalisableRange<float> range,
                                                 float byDefault, std::function<juce::String (float)> text)
{
    value.referTo (state, id, getUndoManager(), byDefault);
    auto param = addParam (id, name, range, std::move (text), [] (const juce::String& s) { return s.getFloatValue(); });
    param->attachToCurrentValue (value);
    return param;
}

ChordsPlugin::~ChordsPlugin()
{
    notifyListenersOfDeletion();
    for (auto* p : { &chordParam, &shapeParam, &bassParam, &strumParam })
        (*p)->detachFromCurrentValue();
}

void ChordsPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    made.reserve (512);
    forget = true;
}

void ChordsPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, chord, shape, bass, strum);

    for (auto* p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

void ChordsPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.bufferForMidiMessages == nullptr || fc.bufferNumSamples <= 0)
        return;

    if (forget.exchange (false))
        maker.reset();

    const auto key = songKey.rootAndScale.load();
    ChordMaker::Settings s;
    s.chord = juce::roundToInt (chordParam->getCurrentValue());
    s.shape = juce::roundToInt (shapeParam->getCurrentValue());
    s.bass = bassParam->getCurrentValue() >= 0.5f;
    s.strum = strumParam->getCurrentValue();
    s.root = key >> 12;
    s.scale = key & 0xfff;

    made.clear();
    maker.process (s, fc.bufferNumSamples / sampleRate, *fc.bufferForMidiMessages, made);
    fc.bufferForMidiMessages->swapWith (made);
}

} // namespace label
