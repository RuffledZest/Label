#include "daw/Automation.h"

#include "daw/Channel.h"
#include "daw/Folders.h"
#include "daw/Instruments.h"
#include "daw/Sends.h"
#include "isolation/IsolatedPlugin.h"

namespace label::automation
{

namespace
{
    const juce::Identifier lanesProperty ("labelLanes");

    /** Shown lanes as a list on a tree's property (one key per line). */
    juce::StringArray lanesOn (const juce::ValueTree& state)
    {
        return juce::StringArray::fromLines (state.getProperty (lanesProperty).toString());
    }

    void setLanesOn (juce::ValueTree state, const juce::String& key, bool shown, const juce::String& instead)
    {
        auto lanes = lanesOn (state);
        lanes.removeEmptyStrings();

        if (shown && instead.isNotEmpty() && lanes.contains (instead) && ! lanes.contains (key))
            lanes.set (lanes.indexOf (instead), key);
        else if (shown)
            lanes.addIfNotAlreadyThere (key);
        else
            lanes.removeString (key);

        if (lanes.isEmpty())
            state.removeProperty (lanesProperty, nullptr);
        else
            state.setProperty (lanesProperty, lanes.joinIntoString ("\n"), nullptr);
    }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [key, value] : fields)
            o->setProperty (key, value);
        return juce::var (o);
    }

    bool sameValue (float a, float b)
    {
        return std::abs (a - b) <= 1.0e-6f * std::max (1.0f, std::abs (b));
    }

    /** Calls the parameter's own (protected) property-change handler, the one Tracktion uses to
        notice its value's property changing. */
    struct ParameterAccess : te::AutomatableParameter
    {
        static void propertyChanged (te::AutomatableParameter& p, juce::ValueTree& tree, const juce::Identifier& property)
        {
            auto handler = &ParameterAccess::valueTreePropertyChanged;
            (p.*handler) (tree, property);
        }
    };

    struct Probe final : te::AutomatableParameter::Listener
    {
        bool answered = false;
        void curveHasChanged (te::AutomatableParameter&) override {}
        void currentValueChanged (te::AutomatableParameter&) override { answered = true; }
    };

    /** Which state property holds each parameter's value, by plugin type and parameter id
        (it is the same for every plugin of a type). Message thread only. */
    std::map<juce::String, juce::Identifier>& knownProperties()
    {
        static std::map<juce::String, juce::Identifier> known;
        return known;
    }

    /** How a lane's values read: volume and send levels are fader positions shown in dB. */
    juce::String kindOf (te::AutomatableParameter& param)
    {
        auto* plugin = param.getPlugin();

        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (plugin))
            return &param == vp->panParam.get() ? "pan" : "volume";

        if (dynamic_cast<te::AuxSendPlugin*> (plugin) != nullptr || dynamic_cast<te::VCAPlugin*> (plugin) != nullptr)
            return "volume";

        return "param";
    }

    juce::String nameOf (te::AutomatableParameter& param)
    {
        auto* plugin = param.getPlugin();

        if (auto* vp = dynamic_cast<te::VolumeAndPanPlugin*> (plugin))
            return &param == vp->panParam.get() ? "Pan" : "Volume";

        if (dynamic_cast<ChannelInputPlugin*> (plugin) != nullptr)
            return "Trim";

        if (dynamic_cast<te::VCAPlugin*> (plugin) != nullptr)
            return "Volume";

        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (plugin))
        {
            auto* bus = sends::findBus (plugin->edit, send->getBusNumber());
            return "Send to " + (bus != nullptr ? bus->getName() : juce::String ("Bus " + juce::String (send->getBusNumber() + 1)));
        }

        const auto labelName = plugin->state.getProperty ("labelName").toString();
        return (labelName.isNotEmpty() ? labelName : plugin->getName()) + " " + juce::String::fromUTF8 ("\xc2\xb7") + " " + param.getParameterName();
    }
}

juce::String keyOf (te::AutomatableParameter& param)
{
    return param.getOwnerID().toString() + "/" + param.paramID;
}

isolation::IsolatedPlugin* isolatedOf (te::Plugin& plugin)
{
    auto* external = dynamic_cast<te::ExternalPlugin*> (&plugin);
    return external != nullptr ? dynamic_cast<isolation::IsolatedPlugin*> (external->getAudioPluginInstance()) : nullptr;
}

bool hasLanes (te::Plugin& plugin)
{
    // Third-party plugins run inside Label get none of their own yet: their saved settings would
    // follow playback (only a helper keeps settings that don't: IsolatedPlugin::settledState).
    // One that has curves already (made in a helper, then run inside Label) keeps them.
    if (dynamic_cast<te::ExternalPlugin*> (&plugin) == nullptr || isolatedOf (plugin) != nullptr)
        return true;

    for (auto* param : plugin.getAutomatableParameters())
        if (isAutomated (*param))
            return true;

    return false;
}

juce::String savedIdOf (te::AutomatableParameter& param)
{
    // A third-party plugin: Tracktion numbers its parameters by position, which an update of the
    // plugin can change; the plugin's own id doesn't.
    if (auto* external = dynamic_cast<te::ExternalPlugin*> (param.getPlugin()))
        if (auto* instance = external->getAudioPluginInstance(); instance != nullptr && param.paramID.containsOnly ("0123456789"))
            if (auto* hosted = dynamic_cast<juce::HostedAudioProcessorParameter*> (instance->getParameters()[param.paramID.getIntValue()]))
                if (const auto id = hosted->getParameterID(); id.isNotEmpty())
                    return "native:" + id;

    return param.paramID;
}

te::AutomatableParameter* findBySavedId (te::Plugin& plugin, const juce::String& id)
{
    if (id.startsWith ("native:"))
    {
        for (auto* p : plugin.getAutomatableParameters())
            if (savedIdOf (*p) == id)
                return p;

        return nullptr;
    }

    return plugin.getAutomatableParameterByID (id).get();
}

juce::Array<te::AutomatableParameter*> parametersOf (te::AudioTrack& track)
{
    juce::Array<te::AutomatableParameter*> params;

    if (auto* vp = track.getVolumePlugin())
    {
        params.add (vp->volParam.get());
        params.add (vp->panParam.get());
    }

    // Input trim, once the track has its input stage (daw/Channel).
    if (auto* input = channel::inputOf (track))
        params.add (input->trimParam.get());

    for (auto* send : sends::sendsOf (track))
        params.add (send->gain.get());

    for (auto* plugin : instruments::userPlugins (track))
        if (hasLanes (*plugin))
            for (auto* p : plugin->getAutomatableParameters())
                params.add (p);

    return params;
}

juce::Array<te::AutomatableParameter*> masterParameters (te::Edit& edit)
{
    juce::Array<te::AutomatableParameter*> params;

    if (auto mv = edit.getMasterVolumePlugin())
    {
        params.add (mv->volParam.get());
        params.add (mv->panParam.get());
    }

    for (auto* plugin : edit.getMasterPluginList())
        if (hasLanes (*plugin))
            for (auto* p : plugin->getAutomatableParameters())
                params.add (p);

    return params;
}

juce::Array<te::AutomatableParameter*> folderParameters (te::FolderTrack& folder)
{
    juce::Array<te::AutomatableParameter*> params;

    if (auto* vp = folders::volumeOf (folder))
    {
        params.add (vp->volParam.get());
        params.add (vp->panParam.get());
    }
    else if (auto* vca = folders::vcaOf (folder)) // a VCA folder: its fader only, no pan
    {
        params.add (vca->volParam.get());
    }

    return params;
}

bool isMasterParameter (te::Edit& edit, te::AutomatableParameter& param)
{
    return masterParameters (edit).contains (&param);
}

te::AutomatableParameter* find (te::Edit& edit, const juce::String& key)
{
    const auto pluginId = key.upToFirstOccurrenceOf ("/", false, false);
    const auto paramId = key.fromFirstOccurrenceOf ("/", false, false);

    if (pluginId.isEmpty() || paramId.isEmpty())
        return nullptr;

    // The master's volume isn't in the plugin cache.
    for (auto* p : masterParameters (edit))
        if (keyOf (*p) == key)
            return p;

    // The cache keeps removed plugins alive for undo; only plugins still in the song count.
    auto plugin = edit.getPluginCache().getPluginFor (te::EditItemID::fromVar (pluginId));

    if (plugin == nullptr || ! plugin->state.getParent().isValid())
        return nullptr;

    auto param = plugin->getAutomatableParameterByID (paramId);

    if (param == nullptr)
        return nullptr;

    if (auto* folder = dynamic_cast<te::FolderTrack*> (plugin->getOwnerTrack()))
        return folderParameters (*folder).contains (param.get()) ? param.get() : nullptr;

    auto* track = dynamic_cast<te::AudioTrack*> (plugin->getOwnerTrack());

    if (track == nullptr || ! parametersOf (*track).contains (param.get()))
        return nullptr;

    return param.get();
}

juce::var pointsOf (te::AutomatableParameter& param)
{
    juce::Array<juce::var> flat;
    auto& curve = param.getCurve();

    for (int i = 0; i < curve.getNumPoints(); ++i)
    {
        flat.add (curve.getPointTime (i).inSeconds());
        flat.add (curve.getPointValue (i));
        flat.add (curve.getPointCurve (i));
    }

    return flat;
}

bool setPoints (te::AutomatableParameter& param, const juce::var& flatPoints, juce::UndoManager* um)
{
    auto* array = flatPoints.getArray();

    if (array == nullptr || array->size() % 3 != 0)
        return false;

    struct Point { double time; float value, curve; };
    std::vector<Point> points;
    const auto range = param.getValueRange();

    for (int i = 0; i < array->size(); i += 3)
    {
        const auto& t = array->getReference (i);
        const auto& v = array->getReference (i + 1);
        const auto& c = array->getReference (i + 2);

        if (! (t.isDouble() || t.isInt()) || ! (v.isDouble() || v.isInt()) || ! (c.isDouble() || c.isInt()))
            return false;

        const auto time = (double) t;

        if (! std::isfinite (time) || ! std::isfinite ((double) v) || ! std::isfinite ((double) c))
            return false;

        points.push_back ({ std::max (0.0, time),
                            juce::jlimit (range.getStart(), range.getEnd(), (float) (double) v),
                            juce::jlimit (-1.0f, 1.0f, (float) (double) c) });
    }

    std::stable_sort (points.begin(), points.end(), [] (const auto& a, const auto& b) { return a.time < b.time; });

    auto& curve = param.getCurve();
    curve.clear (um);

    for (const auto& p : points)
        curve.addPoint (tracktion::TimePosition::fromSeconds (p.time), p.value, p.curve, um);

    // Without points the parameter goes back to the value the user set.
    if (points.empty())
        param.updateToFollowCurve (param.getEdit().getTransport().getPosition());

    return true;
}

juce::StringArray shownLanes (te::Track& track)
{
    return lanesOn (track.state);
}

void setShown (te::Track& track, const juce::String& key, bool shown, const juce::String& instead)
{
    setLanesOn (track.state, key, shown, instead);
}

juce::StringArray shownMasterLanes (te::Edit& edit)
{
    auto mv = edit.getMasterVolumePlugin();
    return mv != nullptr ? lanesOn (mv->state) : juce::StringArray();
}

void setMasterShown (te::Edit& edit, const juce::String& key, bool shown, const juce::String& instead)
{
    if (auto mv = edit.getMasterVolumePlugin())
        setLanesOn (mv->state, key, shown, instead);
}

te::AutomationMode modeOf (te::AudioTrack& track)
{
    return track.automationMode.get();
}

std::optional<te::AutomationMode> modeFromString (const juce::String& s)
{
    return te::automationModeFromString (s);
}

juce::String modeName (te::AutomationMode mode)
{
    return te::toString (mode);
}

void setMode (te::AudioTrack& track, te::AutomationMode mode)
{
    // Straight on the state: the track's cached value would record an undo step.
    track.state.setProperty (te::IDs::automationMode, te::toString (mode), nullptr);
}

namespace
{
    juce::var describeLanes (const juce::Array<te::AutomatableParameter*>& params, const juce::StringArray& shown, const juce::String& mode,
                             te::VolumeAndPanPlugin* vp);
}

juce::var describe (te::AudioTrack& track)
{
    auto described = describeLanes (parametersOf (track), shownLanes (track), modeName (modeOf (track)), track.getVolumePlugin());
    auto* input = channel::inputOf (track);
    described.getDynamicObject()->setProperty ("trim", input != nullptr ? keyOf (*input->trimParam) : juce::String());
    return described;
}

juce::var describeMaster (te::Edit& edit)
{
    return describeLanes (masterParameters (edit), shownMasterLanes (edit), "read", edit.getMasterVolumePlugin().get());
}

juce::var describeFolder (te::FolderTrack& folder)
{
    auto described = describeLanes (folderParameters (folder), shownLanes (folder), "read", folders::volumeOf (folder));

    // A VCA folder's fader is its volume lane (it has no pan).
    if (auto* vca = folders::vcaOf (folder))
        if (auto* o = described.getDynamicObject())
            o->setProperty ("volume", keyOf (*vca->volParam));

    return described;
}

namespace
{
juce::var describeLanes (const juce::Array<te::AutomatableParameter*>& params, const juce::StringArray& shown, const juce::String& mode,
                         te::VolumeAndPanPlugin* vp)
{
    juce::Array<te::AutomatableParameter*> lanes;

    for (const auto& key : shown)
        for (auto* p : params)
            if (keyOf (*p) == key)
                lanes.addIfNotAlreadyThere (p);

    const auto shownCount = lanes.size();

    for (auto* p : params)
        if (p->getCurve().getNumPoints() > 0)
            lanes.addIfNotAlreadyThere (p);

    juce::Array<juce::var> described;

    for (int i = 0; i < lanes.size(); ++i)
    {
        auto* p = lanes.getUnchecked (i);
        const auto range = p->getValueRange();
        described.add (object ({ { "key", keyOf (*p) },
                                 { "name", nameOf (*p) },
                                 { "kind", kindOf (*p) },
                                 { "min", range.getStart() },
                                 { "max", range.getEnd() },
                                 { "value", p->getCurrentValue() },
                                 { "shown", i < shownCount },
                                 { "points", pointsOf (*p) } }));
    }

    return object ({ { "mode", mode },
                     { "volume", vp != nullptr ? keyOf (*vp->volParam) : juce::String() },
                     { "pan", vp != nullptr ? keyOf (*vp->panParam) : juce::String() },
                     { "lanes", described } });
}
}

bool isAutomated (te::AutomatableParameter& param)
{
    return param.getCurve().getNumPoints() > 0;
}

float userValueOf (te::AutomatableParameter& param)
{
    return isAutomated (param) ? param.getCurrentExplicitValue() : param.getCurrentValue();
}

std::optional<juce::Identifier> propertyOf (te::AutomatableParameter& param)
{
    auto* plugin = param.getPlugin();

    if (plugin == nullptr)
        return std::nullopt;

    const auto cacheKey = plugin->getPluginType() + "/" + param.paramID;
    auto& known = knownProperties();

    if (const auto found = known.find (cacheKey); found != known.end())
        return found->second;

    // Ask the parameter: it answers (currentValueChanged) only for the property it is attached
    // to. Re-announcing a property's current value changes nothing.
    Probe probe;
    param.addListener (&probe);
    auto state = plugin->state;

    for (int i = 0; i < state.getNumProperties() && ! probe.answered; ++i)
    {
        const auto property = state.getPropertyName (i);
        ParameterAccess::propertyChanged (param, state, property);

        if (probe.answered)
            known[cacheKey] = property;
    }

    param.removeListener (&probe);

    if (const auto found = known.find (cacheKey); found != known.end())
        return found->second;

    return std::nullopt; // not written yet (still at its default); asked again next time
}

void forgetLanes (juce::ValueTree trackState)
{
    trackState.removeProperty (lanesProperty, nullptr);
}

bool savesSettledState (te::Plugin& plugin)
{
    if (isolatedOf (plugin) == nullptr)
        return false;

    for (auto* param : plugin.getAutomatableParameters())
        if (isAutomated (*param))
            return true;

    return false;
}

juce::ValueTree stableStateOf (te::Plugin& plugin)
{
    auto state = plugin.state.createCopy();
    te::AutomationCurve::removeAllAutomationCurvesRecursively (state);

    // A third-party plugin's settings are one block of its own: an automated one in a helper
    // saves them as of its last real change, and without Tracktion's list of the parameters
    // playback has moved (both would follow the playhead).
    if (savesSettledState (plugin))
    {
        if (const auto settled = isolatedOf (plugin)->settledState(); settled.getSize() > 0)
            state.setProperty (te::IDs::state, settled.toBase64Encoding(), nullptr);

        state.removeProperty (te::IDs::parameters, nullptr);
        return state;
    }

    for (auto* param : plugin.getAutomatableParameters())
    {
        if (! isAutomated (*param))
            continue;

        const auto property = propertyOf (*param);

        if (! property.has_value() || ! state.hasProperty (*property))
            continue;

        // The user's value, or no property at all if that is the default: Tracktion only writes
        // a property once its value is set, and playback writes one where the user never did.
        const auto user = userValueOf (*param);
        const auto fallback = param->getDefaultValue();

        if (fallback.has_value() && sameValue (user, *fallback))
            state.removeProperty (*property, nullptr);
        else if (state.getProperty (*property).isDouble())
            state.setProperty (*property, user, nullptr);
        else
            state.setProperty (*property, juce::roundToInt (user), nullptr);
    }

    return state;
}

bool isPlaybackChange (te::Edit& edit, const juce::ValueTree& tree, const juce::Identifier& property)
{
    if (! tree.hasType (te::IDs::PLUGIN))
        return false;

    // The master's volume isn't in the plugin cache.
    te::Plugin::Ptr plugin = edit.getMasterVolumePlugin();

    if (plugin == nullptr || plugin->state != tree)
        plugin = edit.getPluginCache().getPluginFor (tree);

    if (plugin == nullptr)
        return false;

    for (auto* param : plugin->getAutomatableParameters())
        if (isAutomated (*param) && ! param->isCurrentlyRecording() && propertyOf (*param) == property)
            return true;

    return false;
}

juce::var liveValues (te::Edit& edit)
{
    auto* values = new juce::DynamicObject();

    for (auto* track : te::getAudioTracks (edit))
        for (auto* p : parametersOf (*track))
            if (isAutomated (*p))
                values->setProperty (keyOf (*p), p->getCurrentValue());

    for (auto* folder : te::getTracksOfType<te::FolderTrack> (edit, true))
        for (auto* p : folderParameters (*folder))
            if (isAutomated (*p))
                values->setProperty (keyOf (*p), p->getCurrentValue());

    for (auto* p : masterParameters (edit))
        if (isAutomated (*p))
            values->setProperty (keyOf (*p), p->getCurrentValue());

    return juce::var (values);
}

//==============================================================================
PassKeeper::PassKeeper (te::Edit& e) : edit (e) {}

PassKeeper::~PassKeeper()
{
    stopTimer();

    for (auto& w : watched)
        w.param->removeListener (this);
}

void PassKeeper::watch()
{
    for (auto* param : edit.getAllAutomatableParams (true))
    {
        if (std::any_of (watched.begin(), watched.end(), [param] (const Watched& w) { return w.param.get() == param; }))
            continue;

        param->addListener (this);
        watched.push_back ({ param, {} });
    }
}

void PassKeeper::recordingStatusChanged (te::AutomatableParameter& param)
{
    for (auto& w : watched)
    {
        if (w.param.get() != &param)
            continue;

        // Tracktion calls this as recording starts (before anything is written) and when it
        // stops, which can be before the pass is in the curve: when playback stops, the
        // parameter stops first and the record manager writes the pass after. So the earlier
        // curve goes back once the record manager has let go (timerCallback).
        if (param.isCurrentlyRecording())
        {
            if (w.ended)
                finish (w); // a new pass right after the last one

            if (! w.before.isValid())
                w.before = param.getCurve().state.createCopy();
        }
        else if (w.before.isValid())
        {
            w.ended = true;
            startTimer (20);
        }

        return;
    }
}

void PassKeeper::timerCallback()
{
    auto& manager = edit.getAutomationRecordManager();
    bool waiting = false;

    for (auto& w : watched)
    {
        if (! w.ended)
            continue;

        if (manager.isParameterRecording (w.param.get()))
            waiting = true;
        else
            finish (w);
    }

    if (! waiting)
        stopTimer();
}

void PassKeeper::finish (Watched& w)
{
    w.ended = false;
    restoreAfterPass (*w.param, std::exchange (w.before, {}));
}

void PassKeeper::restoreAfterPass (te::AutomatableParameter& param, const juce::ValueTree& before)
{
    const te::AutomationCurve earlier (edit, te::AutomationCurve::TimeBase::time, {}, before);

    if (earlier.getNumPoints() == 0)
        return; // nothing earlier to go back to: the pass is the whole curve

    auto& curve = param.getCurve();

    const auto wasEarlier = [&] (int i)
    {
        for (int j = 0; j < earlier.getNumPoints(); ++j)
            if (std::abs ((earlier.getPointTime (j) - curve.getPointTime (i)).inSeconds()) < 1.0e-6
                && std::abs (earlier.getPointValue (j) - curve.getPointValue (i)) < 1.0e-6f)
                return true;

        return false;
    };

    // The pass ends at its last written point: the latest one the earlier curve didn't have
    // (Tracktion removes the earlier points inside the pass, and leaves those after it alone).
    std::optional<tracktion::TimePosition> end;

    for (int i = curve.getNumPoints(); --i >= 0;)
    {
        if (! wasEarlier (i))
        {
            end = curve.getPointTime (i);
            break;
        }
    }

    if (! end)
        return;

    auto glide = glideSeconds;

    for (int j = 0; j < earlier.getNumPoints(); ++j)
    {
        if (const auto gap = (earlier.getPointTime (j) - *end).inSeconds(); gap > 1.0e-6)
        {
            glide = std::min (glide, gap * 0.5);
            break;
        }
    }

    const auto at = *end + tracktion::TimeDuration::fromSeconds (glide);
    const auto value = earlier.getValueAt (at, param.getCurrentBaseValue());

    if (std::abs (curve.getValueAt (at, value) - value) < 1.0e-5f)
        return; // already back on the earlier curve

    curve.addPoint (at, value, param.isDiscrete() ? 1.0f : 0.0f, &edit.getUndoManager());
}

} // namespace label::automation
