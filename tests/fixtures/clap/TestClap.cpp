// "Label Test CLAP": one .clap file holding three tiny plugins, used only by the tests, so CLAP
// hosting can be tested on any machine without third-party plugins:
//   Label Test CLAP Gain   - an effect with one "Gain" parameter (dB), saved in its state
//   Label Test CLAP Synth  - an instrument that plays a sine for each note (CLAP note events)
//   Label Test CLAP Octave - passes audio through and sends every note it gets out an octave up
// Written straight against the CLAP headers, as a plugin maker would.
#include <clap/clap.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace
{

enum class Kind { gain, synth, octave };

constexpr clap_id gainId = 7;

const char* const gainFeatures[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, nullptr };
const char* const synthFeatures[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr };
const char* const octaveFeatures[] = { CLAP_PLUGIN_FEATURE_NOTE_EFFECT, nullptr };

const clap_plugin_descriptor_t descriptors[] = {
    { CLAP_VERSION_INIT, "com.label.tests.clap-gain", "Label Test CLAP Gain", "Label Tests", "", "", "", "1.0.0", "Test gain", gainFeatures },
    { CLAP_VERSION_INIT, "com.label.tests.clap-synth", "Label Test CLAP Synth", "Label Tests", "", "", "", "1.0.0", "Test synth", synthFeatures },
    { CLAP_VERSION_INIT, "com.label.tests.clap-octave", "Label Test CLAP Octave", "Label Tests", "", "", "", "1.0.0", "Test note effect", octaveFeatures },
};

struct Plugin
{
    clap_plugin_t plugin {};
    const clap_host_t* host = nullptr;
    Kind kind = Kind::gain;
    double gainDb = 0.0, sampleRate = 48000.0, phase = 0.0;
    int activeKey = -1;

    static Plugin& of (const clap_plugin_t* p)  { return *static_cast<Plugin*> (p->plugin_data); }

    bool hasAudioIn() const     { return kind != Kind::synth; }
    bool hasNotesIn() const     { return kind != Kind::gain; }
    bool hasNotesOut() const    { return kind == Kind::octave; }
    bool hasGain() const        { return kind != Kind::octave; }

    float gain() const          { return (float) std::pow (10.0, gainDb / 20.0); }

    void handle (const clap_event_header_t* e, const clap_output_events_t* out)
    {
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID)
            return;

        if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto* p = reinterpret_cast<const clap_event_param_value_t*> (e);
            if (p->param_id == gainId)
                gainDb = p->value;
        }
        else if (e->type == CLAP_EVENT_NOTE_ON || e->type == CLAP_EVENT_NOTE_OFF)
        {
            const auto* n = reinterpret_cast<const clap_event_note_t*> (e);

            if (kind == Kind::synth)
            {
                if (e->type == CLAP_EVENT_NOTE_ON)
                    activeKey = n->key;
                else if (n->key == activeKey)
                    activeKey = -1;
            }
            else if (kind == Kind::octave && out != nullptr)
            {
                clap_event_note_t up = *n;
                up.key = (int16_t) (n->key + 12 > 127 ? 127 : n->key + 12);
                out->try_push (out, &up.header);
            }
        }
        else if (e->type == CLAP_EVENT_MIDI && kind == Kind::octave && out != nullptr)
        {
            clap_event_midi_t m = *reinterpret_cast<const clap_event_midi_t*> (e);
            const auto status = m.data[0] & 0xf0;
            if ((status == 0x80 || status == 0x90) && m.data[1] + 12 <= 127)
                m.data[1] = (uint8_t) (m.data[1] + 12);
            out->try_push (out, &m.header);
        }
    }

    void render (const clap_process_t* p, uint32_t from, uint32_t to)
    {
        const auto g = gain();
        auto& o = p->audio_outputs[0];

        for (uint32_t ch = 0; ch < o.channel_count; ++ch)
        {
            if (kind == Kind::synth)
            {
                auto ph = phase;
                const auto delta = activeKey < 0 ? 0.0 : 2.0 * 3.141592653589793 * 440.0 * std::pow (2.0, (activeKey - 69) / 12.0) / sampleRate;

                for (uint32_t i = from; i < to; ++i)
                {
                    o.data32[ch][i] = activeKey < 0 ? 0.0f : (float) std::sin (ph) * 0.25f * g;
                    ph += delta;
                }

                if (ch + 1 == o.channel_count)
                    phase = ph;
            }
            else
            {
                const auto& in = p->audio_inputs[0];
                const auto* src = ch < in.channel_count ? in.data32[ch] : nullptr;

                for (uint32_t i = from; i < to; ++i)
                    o.data32[ch][i] = src != nullptr ? src[i] * (kind == Kind::gain ? g : 1.0f) : 0.0f;
            }
        }
    }
};

//==============================================================================
const clap_plugin_audio_ports_t audioPorts {
    [] (const clap_plugin_t* p, bool isInput) -> uint32_t { return isInput ? (Plugin::of (p).hasAudioIn() ? 1u : 0u) : 1u; },
    [] (const clap_plugin_t* p, uint32_t index, bool isInput, clap_audio_port_info_t* info)
    {
        if (index != 0 || (isInput && ! Plugin::of (p).hasAudioIn()))
            return false;

        info->id = isInput ? 0 : 1;
        std::snprintf (info->name, sizeof (info->name), "%s", isInput ? "In" : "Out");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    } };

const clap_plugin_note_ports_t notePorts {
    [] (const clap_plugin_t* p, bool isInput) -> uint32_t
    {
        const auto& self = Plugin::of (p);
        return (isInput ? self.hasNotesIn() : self.hasNotesOut()) ? 1u : 0u;
    },
    [] (const clap_plugin_t* p, uint32_t index, bool isInput, clap_note_port_info_t* info)
    {
        const auto& self = Plugin::of (p);
        if (index != 0 || ! (isInput ? self.hasNotesIn() : self.hasNotesOut()))
            return false;

        info->id = isInput ? 0 : 1;
        info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
        info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
        std::snprintf (info->name, sizeof (info->name), "%s", isInput ? "Notes in" : "Notes out");
        return true;
    } };

const clap_plugin_params_t params {
    [] (const clap_plugin_t* p) -> uint32_t { return Plugin::of (p).hasGain() ? 1u : 0u; },
    [] (const clap_plugin_t* p, uint32_t index, clap_param_info_t* info)
    {
        if (index != 0 || ! Plugin::of (p).hasGain())
            return false;

        *info = {};
        info->id = gainId;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        std::snprintf (info->name, sizeof (info->name), "Gain");
        info->min_value = -24.0;
        info->max_value = 12.0;
        info->default_value = 0.0;
        return true;
    },
    [] (const clap_plugin_t* p, clap_id id, double* value)
    {
        if (id != gainId)
            return false;
        *value = Plugin::of (p).gainDb;
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, double value, char* text, uint32_t size)
    {
        if (id != gainId)
            return false;
        std::snprintf (text, size, "%.1f dB", value);
        return true;
    },
    [] (const clap_plugin_t*, clap_id id, const char* text, double* value)
    {
        if (id != gainId)
            return false;
        return std::sscanf (text, "%lf", value) == 1;
    },
    [] (const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
    {
        for (uint32_t i = 0; i < in->size (in); ++i)
            Plugin::of (p).handle (in->get (in, i), out);
    } };

const clap_plugin_state_t state {
    [] (const clap_plugin_t* p, const clap_ostream_t* stream)
    {
        const auto value = Plugin::of (p).gainDb;
        return stream->write (stream, &value, sizeof (value)) == (int64_t) sizeof (value);
    },
    [] (const clap_plugin_t* p, const clap_istream_t* stream)
    {
        double value = 0;
        if (stream->read (stream, &value, sizeof (value)) != (int64_t) sizeof (value))
            return false;
        Plugin::of (p).gainDb = value;
        return true;
    } };

const clap_plugin_t* create (const clap_host_t* host, Kind kind)
{
    auto* self = new (std::nothrow) Plugin();
    if (self == nullptr)
        return nullptr;

    self->host = host;
    self->kind = kind;
    auto& p = self->plugin;
    p.desc = &descriptors[(int) kind];
    p.plugin_data = self;
    p.init = [] (const clap_plugin_t*) { return true; };
    p.destroy = [] (const clap_plugin_t* plugin) { delete &Plugin::of (plugin); };
    p.activate = [] (const clap_plugin_t* plugin, double rate, uint32_t, uint32_t)
    {
        Plugin::of (plugin).sampleRate = rate;
        return true;
    };
    p.deactivate = [] (const clap_plugin_t*) {};
    p.start_processing = [] (const clap_plugin_t*) { return true; };
    p.stop_processing = [] (const clap_plugin_t*) {};
    p.reset = [] (const clap_plugin_t* plugin) { Plugin::of (plugin).activeKey = -1; };
    p.process = [] (const clap_plugin_t* plugin, const clap_process_t* process) -> clap_process_status
    {
        auto& self = Plugin::of (plugin);
        const auto count = process->in_events->size (process->in_events);
        uint32_t at = 0;

        // Sample-accurate: render up to each event, then apply it.
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto* e = process->in_events->get (process->in_events, i);
            const auto time = e->time < process->frames_count ? e->time : process->frames_count;
            self.render (process, at, time);
            at = time;
            self.handle (e, process->out_events);
        }

        self.render (process, at, process->frames_count);
        return CLAP_PROCESS_CONTINUE;
    };
    p.get_extension = [] (const clap_plugin_t*, const char* id) -> const void*
    {
        if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0)   return &audioPorts;
        if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0)    return &notePorts;
        if (std::strcmp (id, CLAP_EXT_PARAMS) == 0)        return &params;
        if (std::strcmp (id, CLAP_EXT_STATE) == 0)         return &state;
        return nullptr;
    };
    p.on_main_thread = [] (const clap_plugin_t*) {};
    return &p;
}

const clap_plugin_factory_t factory {
    [] (const clap_plugin_factory_t*) -> uint32_t { return 3; },
    [] (const clap_plugin_factory_t*, uint32_t index) -> const clap_plugin_descriptor_t*
    {
        return index < 3 ? &descriptors[index] : nullptr;
    },
    [] (const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t*
    {
        for (int i = 0; i < 3; ++i)
            if (std::strcmp (id, descriptors[i].id) == 0)
                return create (host, (Kind) i);
        return nullptr;
    } };

} // namespace

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry {
    CLAP_VERSION_INIT,
    [] (const char*) { return true; },
    [] () {},
    [] (const char* id) -> const void* { return std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr; }
};
