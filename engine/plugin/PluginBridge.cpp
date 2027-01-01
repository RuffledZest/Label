#include "plugin/PluginBridge.h"
#include "plugin/LabelVocalProcessor.h"
#include "vocal/diffsinger/Voice.h"
#include "vocal/utau/Voicebank.h"

namespace label::plugin
{

namespace
{
    constexpr int tickRateHz = 30;

    /** The view's id in the editor (a plugin has one part). */
    const char* partId = "part";

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : fields)
            o->setProperty (key, value);
        return juce::var (o);
    }

    juce::var ok (std::initializer_list<std::pair<const char*, juce::var>> fields = {})
    {
        auto result = object (fields);
        result.getDynamicObject()->setProperty ("ok", true);
        return result;
    }

    juce::var fail (const juce::String& message)
    {
        return object ({ { "ok", false }, { "error", message } });
    }

    double number (const juce::var& v, double fallback)
    {
        return v.isDouble() || v.isInt() || v.isInt64() ? (double) v : fallback;
    }

    LabelVocalProcessor::Gesture gestureOf (const juce::var& v)
    {
        const auto g = v.toString();
        return g == "start"  ? LabelVocalProcessor::Gesture::start
             : g == "update" ? LabelVocalProcessor::Gesture::update
             : g == "end"    ? LabelVocalProcessor::Gesture::end
                             : LabelVocalProcessor::Gesture::none;
    }

    juce::File absoluteFolder (const juce::String& path)
    {
        return juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File();
    }

    /** Where a folder chooser opens: near `near` if it's there, else Documents. */
    juce::File startFolder (const juce::File& near)
    {
        if (near != juce::File() && near.isDirectory())
            return near;
        if (near != juce::File() && near.getParentDirectory().isDirectory())
            return near.getParentDirectory();
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    }

    juce::var lanesOf (const vocal::diffsinger::Voice& voice)
    {
        // As Session::lanesOf: pitch and volume always, the rest only if the acoustic model takes them.
        const auto& c = voice.acoustic.config;
        juce::Array<juce::var> lanes { "pitch", "volume" };
        if (c.useKeyShiftEmbed)     lanes.add ("gender");
        if (c.useTensionEmbed)      lanes.add ("tension");
        if (c.useBreathinessEmbed)  lanes.add ("breath");
        return lanes;
    }

    juce::var describeVocoder (const vocal::diffsinger::Voice& voice, const juce::File& vocoders)
    {
        // As Session::describeVocoder: reads only the small vocoder.yaml.
        try
        {
            const auto vocoder = vocal::diffsinger::findVocoder (voice, vocoders);
            const auto why = vocal::diffsinger::mismatch (voice, vocoder);
            return object ({ { "name", juce::String::fromUTF8 (vocoder.name.c_str()) },
                             { "path", vocoder.folder.getFullPathName() },
                             { "error", why.empty() ? juce::var() : juce::var (juce::String::fromUTF8 (why.c_str())) } });
        }
        catch (const std::exception& e)
        {
            return object ({ { "name", juce::String::fromUTF8 (voice.acoustic.config.vocoder.c_str()) },
                             { "error", juce::String::fromUTF8 (e.what()) } });
        }
    }

    /** The files a drop carries (the JUCE patch in patches/juce adds their paths). */
    juce::Array<juce::File> filesFrom (const juce::var& list)
    {
        juce::Array<juce::File> files;
        if (const auto* items = list.getArray())
            for (const auto& item : *items)
                if (const auto path = item.toString(); juce::File::isAbsolutePath (path))
                    files.add (juce::File (path));
        return files;
    }
}

PluginBridge::PluginBridge (LabelVocalProcessor& p)
    : vocal (p)
{
    vocal.onChange = [this] { stateChanged(); };
}

PluginBridge::~PluginBridge()
{
    stopTimer();
    vocal.onChange = nullptr;
}

juce::WebBrowserComponent::Options PluginBridge::addTo (juce::WebBrowserComponent::Options options)
{
    return options
        .withNativeFunction ("label_invoke", [this] (const juce::Array<juce::var>& args, auto complete)
        {
            if (args.isEmpty())
                return complete (fail ("missing command"));

            handle (args.getReference (0), std::move (complete));
        })
        .withEventListener ("label.drop", [this] (const juce::var& payload) { handleDrop (payload); })
        // The UI starts the plugin's editor instead of Label's (ui/src/main.tsx).
        .withInitialisationData ("mode", "plugin");
}

void PluginBridge::attach (juce::WebBrowserComponent& browser)
{
    webView = &browser;
    startTimerHz (tickRateHz);
}

void PluginBridge::emit (const juce::Identifier& event, const juce::var& payload)
{
    if (onEmit != nullptr)
        onEmit (event, payload);

    if (webView != nullptr && uiReady)
        webView->emitEventIfBrowserIsVisible (event, payload);
}

void PluginBridge::stateChanged()
{
    emit ("plugin.state", describe());
}

std::optional<juce::WebBrowserComponent::Resource> PluginBridge::getResource (const juce::String& path)
{
    // /vocal/part/<generation>.bin: the generation only makes the URL change with the view.
    if (! path.startsWith ("/vocal/" + juce::String (partId) + "/"))
        return std::nullopt;

    const auto data = vocal.getRenderer().getView();
    const auto* bytes = static_cast<const std::byte*> (data.getData());
    return juce::WebBrowserComponent::Resource { { bytes, bytes + data.getSize() }, "application/octet-stream" };
}

//==============================================================================
juce::var PluginBridge::describeVoice() const
{
    auto& engine = const_cast<LabelVocalProcessor&> (vocal).getEngine();
    const auto folder = vocal.getVoiceFolder();

    if (folder == juce::File())
        return {};

    juce::String error;

    if (engine.isDiffSinger (folder))
    {
        auto ds = engine.getDiffSingerVoice (folder, vocal.getLanguage(), error);
        const auto problem = vocal.getRenderStatus().problem;
        const auto colours = vocal::describeColours (ds.get(), vocal.getPart().speaker);
        return object ({ { "path", folder.getFullPathName() },
                         { "kind", "diffsinger" },
                         { "name", ds != nullptr ? juce::String::fromUTF8 (ds->name.c_str()) : folder.getFileName() },
                         { "error", error.isNotEmpty() ? juce::var (error) : juce::var() },
                         { "notice", ds != nullptr && problem.isNotEmpty() ? juce::var (problem) : juce::var() },
                         { "vocoder", ds != nullptr ? describeVocoder (*ds, vocal.getVocodersFolder()) : juce::var() },
                         { "lanes", ds != nullptr ? lanesOf (*ds) : juce::var() },
                         { "languages", vocal::describeLanguages (ds.get()) },
                         { "colours", colours.list },
                         { "colour", colours.sung } });
    }

    auto bank = folder.isDirectory() ? engine.getVoicebank (folder, error) : nullptr;
    if (! folder.isDirectory())
        error = vocal.getVoiceProblem();

    return object ({ { "path", folder.getFullPathName() },
                     { "kind", "utau" },
                     { "name", bank != nullptr ? bank->getName() : folder.getFileName() },
                     { "error", error.isNotEmpty() ? juce::var (error) : juce::var() } });
}

juce::var PluginBridge::describe() const
{
    const auto part = vocal.getPart();
    const auto tempo = vocal.getPlacedTempo();
    const auto status = vocal.getRenderStatus();
    const auto host = vocal.getHostPosition();
    const auto& history = vocal.getHistory();

    // notes, curves and expression exactly as a vocal clip in project.json.
    auto state = object ({});
    auto* o = state.getDynamicObject();
    vocal::writeJson (part.score, *o);

    if (! o->hasProperty ("curves"))
        o->setProperty ("curves", object ({}));

    juce::Array<juce::var> missing;
    for (const auto& lyric : status.missing)
        missing.add (lyric);

    // The sound each note starts ({ alias, lead }, lead: seconds before its note), by note index;
    // an English note sings several sounds, listed together with the first one's lead.
    juce::Array<juce::var> phonemes;
    phonemes.resize ((int) part.score.notes.size());

    for (const auto& p : vocal.getRenderer().getPhonemes())
    {
        if (p.source < 0 || p.source >= (int) part.score.notes.size())
            continue;

        const auto alias = p.alias.isNotEmpty() ? p.alias : juce::String ("?");
        const auto noteStart = tempo.secondsAt (part.score.notes[(size_t) p.source].start);
        auto sound = object ({ { "alias", p.alias }, { "lead", noteStart - p.begin }, { "overlap", p.overlap } });

        if (p.wordSource >= 0 && p.wordSource < (int) part.score.notes.size())
            sound.getDynamicObject()->setProperty ("word", p.wordSource); // a DiffSinger phoneme's word

        if (auto* existing = phonemes.getReference (p.source).getDynamicObject())
        {
            existing->setProperty ("alias", existing->getProperty ("alias").toString() + " " + alias);
            existing->getProperty ("sounds").getArray()->add (sound);
            continue;
        }

        phonemes.set (p.source, object ({ { "alias", p.alias }, { "lead", juce::jmax (0.0, noteStart - p.begin) },
                                          { "sounds", juce::Array<juce::var> { sound } } }));
    }

    juce::Array<juce::var> tempoFlat;
    for (const auto& c : tempo.getChanges())
    {
        tempoFlat.add (c.beat);
        tempoFlat.add (c.bpm);
    }

    o->setProperty ("name", LABEL_PRODUCT_NAME " Vocal");
    o->setProperty ("version", LABEL_PRODUCT_VERSION);
    o->setProperty ("voice", describeVoice());
    o->setProperty ("language", part.language);
    o->setProperty ("phrases", status.phrases);
    o->setProperty ("rendered", status.rendered);
    o->setProperty ("silent", vocal::TrackRenderer::toVar (status.silent));
    o->setProperty ("missing", missing);
    o->setProperty ("unplayable", vocal::TrackRenderer::toVar (status.unplayable));
    o->setProperty ("view", juce::String (partId) + "/" + juce::String (status.generation));
    o->setProperty ("phonemes", phonemes);
    o->setProperty ("tempo", tempoFlat);
    o->setProperty ("timeSignature", juce::Array<juce::var> { host.numerator, host.denominator });
    o->setProperty ("canUndo", history.canUndo());
    o->setProperty ("canRedo", history.canRedo());
    o->setProperty ("undoName", history.undoName());
    o->setProperty ("redoName", history.redoName());
    o->setProperty ("newerVersion", vocal.getNewerStateVersion() > 0 ? juce::var (vocal.getNewerStateVersion()) : juce::var());
    o->setProperty ("vocodersFolder", vocal.getVocodersFolder().getFullPathName());
    return state;
}

//==============================================================================
void PluginBridge::handle (const juce::var& c, std::function<void (juce::var)> reply)
{
    const auto type = c["type"].toString();

    if (type == "ui.ready")
    {
        uiReady = true;
        if (onUiReady != nullptr)
            onUiReady();
        return reply (ok());
    }

    if (type == "plugin.state")
        return reply (ok ({ { "state", describe() } }));

    if (type == "clip.setNotes")
    {
        // The notes as the piano roll has them; read leniently as from a saved state.
        auto part = vocal.getPart();
        part.score.notes = vocal::readJson (object ({ { "notes", c["notes"] } })).notes;
        vocal.edit (c["action"].toString().isNotEmpty() ? c["action"].toString() : juce::String ("Edit Notes"), std::move (part));
        return reply (ok());
    }

    if (type == "clip.setCurve")
    {
        const auto param = vocal::paramNamed (c["param"].toString());
        if (! param.has_value())
            return reply (fail ("There's no curve called " + c["param"].toString() + "."));

        auto curves = object ({});
        curves.getDynamicObject()->setProperty (c["param"].toString(), c["points"]);

        auto part = vocal.getPart();
        part.score.curves[(size_t) *param] = vocal::readJson (object ({ { "curves", curves } })).curves[(size_t) *param];
        vocal.edit (c["action"].toString().isNotEmpty() ? c["action"].toString() : juce::String ("Draw Curve"), std::move (part));
        return reply (ok());
    }

    if (type == "clip.setLyrics")
    {
        auto part = vocal.getPart();
        const auto syllables = vocal::splitLyrics (c["text"].toString(), part.language);

        if (syllables.isEmpty())
            return reply (fail ("Type some lyrics first."));

        vocal::LyricTarget target;
        target.from = (int) number (c["from"], 0.0);
        target.create = (bool) c["create"];
        if (const auto* indices = c["indices"].getArray())
            for (const auto& i : *indices)
                target.indices.push_back ((int) i);

        const auto result = vocal::applyLyrics (part.score, syllables, target);
        vocal.edit ("Enter Lyrics", std::move (part));
        return reply (ok ({ { "assigned", result.assigned }, { "unused", result.unused }, { "created", result.created } }));
    }

    if (type == "track.setLyricLine")
    {
        // A line of the Lyrics panel onto one phrase's notes (Session's track.setLyricLine; the
        // part is the one "clip", so only the indices matter).
        auto part = vocal.getPart();
        auto& notes = part.score.notes;
        std::vector<int> targets;

        if (const auto* refs = c["notes"].getArray())
            for (const auto& r : *refs)
                if (const auto i = (int) r["index"]; i >= 0 && i < (int) notes.size()
                                                       && std::find (targets.begin(), targets.end(), i) == targets.end())
                    targets.push_back (i);

        if (targets.empty())
            return reply (fail ("Those notes no longer exist."));

        std::stable_sort (targets.begin(), targets.end(), [&] (int a, int b) { return notes[(size_t) a].start < notes[(size_t) b].start; });

        const auto syllables = vocal::splitLyrics (c["text"].toString(), part.language);

        if (syllables.isEmpty())
            return reply (fail ("Type some lyrics first."));

        const auto plan = vocal::planLyricLine (syllables, (int) targets.size());
        const auto last = notes[(size_t) targets.back()];
        const auto parts = plan.split.size() + 1;
        const auto partLength = last.length / parts;

        if (! plan.split.isEmpty() && partLength < 1.0 / 16.0)
            return reply (fail ("The phrase's last note is too short for " + juce::String (plan.split.size())
                                + " more syllable" + (plan.split.size() > 1 ? "s" : "") + ": make it longer or add notes."));

        for (size_t i = 0; i < targets.size(); ++i)
            if (auto& n = notes[(size_t) targets[i]]; n.lyric != plan.lyrics[(int) i])
                n.lyric = plan.lyrics[(int) i];

        if (! plan.split.isEmpty())
        {
            notes[(size_t) targets.back()].length = partLength;

            for (int k = 0; k < plan.split.size(); ++k)
            {
                vocal::ScoreNote added;
                added.start = last.start + partLength * (k + 1);
                added.length = partLength;
                added.pitch = last.pitch;
                added.velocity = last.velocity;
                added.lyric = plan.split[k];
                notes.push_back (added);
            }

            part.score = vocal::tidied (std::move (part.score));
        }

        vocal.edit ("Edit Lyrics Line", std::move (part));
        return reply (ok ({ { "assigned", juce::jmin ((int) targets.size(), syllables.size()) },
                            { "held", juce::jmax (0, (int) targets.size() - syllables.size()) },
                            { "created", plan.split.size() } }));
    }

    if (type == "track.audition")
    {
        const auto seconds = juce::jlimit (30, 2000, (int) number (c["durationMs"], 250.0)) / 1000.0;
        const auto problem = vocal.audition ((int) number (c["pitch"], 60.0), c["lyric"].toString().trim(), seconds);
        return reply (problem.isEmpty() ? ok() : fail (problem));
    }

    if (type == "vocal.setVoice")
    {
        if (const auto folder = absoluteFolder (c["path"].toString()); folder != juce::File())
            return reply (setVoice (folder));   // scripted (tests)

        return chooseVoice (std::move (reply));
    }

    if (type == "vocal.setSpeaker")
    {
        auto part = vocal.getPart();
        if (const auto why = vocal.getEngine().chooseColour (part.voice, part.language, c["speaker"].toString(), part.speaker); why.isNotEmpty())
            return reply (fail (why));

        vocal.edit ("Choose Voice Colour", std::move (part));
        return reply (ok());
    }

    if (type == "vocal.setLanguage")
    {
        auto part = vocal.getPart();
        part.language = vocal::languageCode (c["language"].toString());
        const auto name = part.language == "en" ? "Sing in English" : part.language == "ja" ? "Sing in Japanese" : "Sing in Another Language";
        vocal.edit (name, std::move (part));
        return reply (ok());
    }

    if (type == "vocal.setExpression")
    {
        auto part = vocal.getPart();
        part.score.strength = (float) juce::jlimit (0.0, 2.0, number (c["strength"], 1.0));
        vocal.edit ("Auto Pitch", std::move (part), gestureOf (c["gesture"]));
        return reply (ok());
    }

    if (type == "vocal.sounds")
    {
        // The voice's sounds, for the Vocal Editor's sound picker.
        const auto sounds = vocal.getEngine().describeSounds (vocal.getVoiceFolder(), vocal.getLanguage());
        return reply (ok ({ { "kind", sounds["kind"] }, { "sounds", sounds["sounds"] } }));
    }

    if (type == "vocal.setVocodersFolder")
    {
        if (c["path"].isString() && c["path"].toString().isEmpty())
        {
            vocal.setVocodersFolder ({});   // not set (tests put back what they found)
            return reply (ok ({ { "folder", juce::String() } }));
        }

        if (const auto folder = absoluteFolder (c["path"].toString()); folder != juce::File())
        {
            vocal.setVocodersFolder (folder);
            return reply (ok ({ { "folder", folder.getFullPathName() } }));
        }

        return chooseVocodersFolder (std::move (reply));
    }

    if (type == "vocal.vocodersFolder")
        return reply (ok ({ { "folder", vocal.getVocodersFolder().getFullPathName() } }));

    if (type == "vocal.importMidi")
    {
        if (const auto path = c["path"].toString(); juce::File::isAbsolutePath (path))
            return reply (importMidi (juce::File (path)));

        return chooseMidi (std::move (reply));
    }

    if (type == "edit.undo")
        return reply (vocal.undo() ? ok() : fail ("Nothing to undo."));

    if (type == "edit.redo")
        return reply (vocal.redo() ? ok() : fail ("Nothing to redo."));

    reply (fail ("Label Vocal can't do \"" + type + "\"."));
}

juce::var PluginBridge::setVoice (const juce::File& folder)
{
    auto& engine = vocal.getEngine();
    juce::String error;
    auto part = vocal.getPart();

    if (engine.isDiffSinger (folder))
    {
        auto voice = engine.getDiffSingerVoice (folder, part.language, error);
        if (voice == nullptr)
            return fail (error);

        part.voice = folder;
        vocal.edit ("Choose Voice", std::move (part));
        return ok ({ { "name", juce::String::fromUTF8 (voice->name.c_str()) }, { "kind", "diffsinger" } });
    }

    auto bank = engine.getVoicebank (folder, error);
    if (bank == nullptr)
        return fail (error);

    // The bank may have been found inside the chosen folder.
    part.voice = bank->getFolder();
    vocal.edit ("Choose Voice", std::move (part));
    return ok ({ { "name", bank->getName() }, { "kind", "utau" } });
}

juce::var PluginBridge::importMidi (const juce::File& file)
{
    const auto problem = vocal.importMidiFile (file);
    return problem.isEmpty() ? ok ({ { "notes", (int) vocal.getScore().notes.size() } }) : fail (problem);
}

void PluginBridge::chooseVoice (std::function<void (juce::var)> reply)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a voice folder: a UTAU voicebank (with oto.ini) or a DiffSinger voice (with dsconfig.yaml)",
                                                   startFolder (vocal.getVoiceFolder()));

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [weak = juce::WeakReference<PluginBridge> (this), reply] (const juce::FileChooser& fc)
    {
        if (weak == nullptr)
            return reply (ok ({ { "cancelled", true } }));

        const auto folder = fc.getResult();
        reply (folder == juce::File() ? ok ({ { "cancelled", true } }) : weak->setVoice (folder));
    });
}

void PluginBridge::chooseVocodersFolder (std::function<void (juce::var)> reply)
{
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder your DiffSinger vocoders are in (each in its own folder, with vocoder.yaml)",
                                                   startFolder (vocal.getVocodersFolder()));

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [weak = juce::WeakReference<PluginBridge> (this), reply] (const juce::FileChooser& fc)
    {
        const auto folder = fc.getResult();
        if (weak == nullptr || folder == juce::File())
            return reply (ok ({ { "cancelled", true } }));

        weak->vocal.setVocodersFolder (folder);
        reply (ok ({ { "folder", folder.getFullPathName() } }));
    });
}

void PluginBridge::chooseMidi (std::function<void (juce::var)> reply)
{
    chooser = std::make_unique<juce::FileChooser> ("Import the notes and lyrics of a MIDI file",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi");

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [weak = juce::WeakReference<PluginBridge> (this), reply] (const juce::FileChooser& fc)
    {
        const auto file = fc.getResult();
        if (weak == nullptr || file == juce::File())
            return reply (ok ({ { "cancelled", true } }));

        reply (weak->importMidi (file));
    });
}

void PluginBridge::handleDrop (const juce::var& payload)
{
    // A MIDI file dropped on the editor: its notes and lyrics replace the part's notes.
    for (const auto& file : filesFrom (payload["__juce__files"]))
    {
        if (file.hasFileExtension ("mid;midi;kar"))
        {
            if (const auto result = importMidi (file); ! (bool) result["ok"])
                emit ("app.notice", object ({ { "message", result["error"] } }));
            return;
        }
    }

    emit ("app.notice", object ({ { "message", "Drop a MIDI file (.mid) to use its notes and lyrics." } }));
}

//==============================================================================
void PluginBridge::timerCallback()
{
    // The host's playhead, while it moves (and once when it stops or jumps).
    const auto host = vocal.getHostPosition();

    if (host.playing || host.playing != lastPlaying || std::abs (host.seconds - lastSeconds) > 1.0e-4)
    {
        lastPlaying = host.playing;
        lastSeconds = host.seconds;
        emit ("transport.tick", object ({ { "playing", host.playing },
                                          { "position", host.seconds },
                                          { "peakDb", juce::Array<juce::var> { -100.0, -100.0 } } }));
    }

    // Rendering progress, the voice's problems and the host's time signature: a new state when they change.
    const auto status = vocal.getRenderStatus();
    const auto summary = juce::StringArray { juce::String (status.phrases), juce::String (status.rendered),
                                             juce::String (status.generation), status.problem,
                                             status.missing.joinIntoString ("|"),
                                             juce::String (host.numerator), juce::String (host.denominator) }.joinIntoString ("/");

    if (summary != lastStatus)
    {
        lastStatus = summary;
        stateChanged();
    }
}

} // namespace label::plugin
