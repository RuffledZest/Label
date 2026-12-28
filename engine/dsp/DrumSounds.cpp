#include "dsp/DrumSounds.h"

#include <juce_events/juce_events.h>

#include <cmath>
#include <functional>
#include <map>
#include <string>

namespace label::drums
{

namespace
{
    constexpr double pi = juce::MathConstants<double>::pi;

    /** Falls from 1 with time constant tau (to 37% after tau, 5% after three). */
    double fall (double t, double tau) { return t < 0 ? 0.0 : std::exp (-t / tau); }

    /** White noise, the same every time (so songs and exports always match). */
    struct Noise
    {
        juce::uint32 state;
        explicit Noise (juce::uint32 seed) : state (seed * 2654435761u + 12345u) {}
        double next()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return (double) state / 2147483648.0 - 1.0;
        }
    };

    /** A second-order filter (the RBJ cookbook's shapes). */
    struct Filter
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        static Filter make (double hz, double q, int shape) // 0 low-pass, 1 high-pass, 2 band-pass
        {
            const auto w = 2.0 * pi * hz / soundRate, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
            Filter f;
            f.a1 = -2.0 * c / a0;
            f.a2 = (1.0 - alpha) / a0;
            if (shape == 2)
            {
                f.b0 = alpha / a0;
                f.b1 = 0;
                f.b2 = -f.b0;
            }
            else
            {
                f.b1 = (shape == 0 ? 1.0 - c : -(1.0 + c)) / a0;
                f.b0 = f.b2 = std::abs (f.b1) / 2.0;
            }
            return f;
        }

        double operator() (double x)
        {
            const auto y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    Filter lowPass (double hz, double q = 0.707)  { return Filter::make (hz, q, 0); }
    Filter highPass (double hz, double q = 0.707) { return Filter::make (hz, q, 1); }
    Filter bandPass (double hz, double q)         { return Filter::make (hz, q, 2); }

    /** A sine whose pitch may change as it goes. */
    struct Tone
    {
        double phase = 0;
        double next (double hz)
        {
            phase += hz / soundRate;
            phase -= std::floor (phase);
            return std::sin (2.0 * pi * phase);
        }
    };

    /** The clang of a cymbal: six square waves at pitches with no simple ratio between them. */
    struct Metal
    {
        std::array<double, 6> phase {}, hz;
        explicit Metal (double scale)
        {
            const std::array<double, 6> ratios { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
            for (size_t i = 0; i < 6; ++i)
                hz[i] = ratios[i] * scale;
        }
        double next()
        {
            double sum = 0;
            for (size_t i = 0; i < 6; ++i)
            {
                phase[i] += hz[i] / soundRate;
                phase[i] -= std::floor (phase[i]);
                sum += phase[i] < 0.5 ? 1.0 : -1.0;
            }
            return sum / 6.0;
        }
    };

    /** Fills `seconds` with `left` and `right` (the same function for both: mono) from the time in
        seconds, sets the loudest moment to `peak` and lets the last 5 ms run out to silence. */
    std::shared_ptr<const Sample> make (double seconds, float peak, const std::function<double (double)>& left,
                                        const std::function<double (double)>& right = {})
    {
        auto sample = std::make_shared<Sample>();
        const auto length = (int) (seconds * soundRate), fade = (int) (0.005 * soundRate);
        sample->left.resize ((size_t) length);
        sample->right.resize ((size_t) length);
        double loudest = 1.0e-9;

        for (int i = 0; i < length; ++i)
        {
            const auto t = i / soundRate, out = juce::jmin (1.0, (length - 1 - i) / (double) fade);
            const auto l = left (t) * out, r = right ? right (t) * out : l;
            sample->left[(size_t) i] = (float) l;
            sample->right[(size_t) i] = (float) r;
            loudest = juce::jmax (loudest, std::abs (l), std::abs (r));
        }

        for (auto* side : { &sample->left, &sample->right })
            for (auto& x : *side)
                x *= (float) (peak / loudest);

        return sample;
    }

    std::shared_ptr<const Sample> kick()
    {
        return make (0.6, 0.9f, [body = Tone(), noise = Noise (1), click = lowPass (3500.0)] (double t) mutable
        {
            // A sine that drops fast from a knock to a low thud, pushed a little into distortion.
            const auto thud = body.next (47.0 + 95.0 * fall (t, 0.028) + 260.0 * fall (t, 0.006)) * fall (t, 0.17);
            const auto beater = click (noise.next()) * fall (t, 0.003);
            return std::tanh (1.7 * thud + 0.6 * beater);
        });
    }

    std::shared_ptr<const Sample> snare (double pitch, double ring, double wires, juce::uint32 seed)
    {
        return make (0.45, 0.75f, [=, low = Tone(), high = Tone(), noise = Noise (seed), hp = highPass (1400.0), top = bandPass (5200.0, 0.6)] (double t) mutable
        {
            const auto bend = 1.0 + 0.35 * fall (t, 0.008);
            const auto shell = low.next (pitch * bend) * fall (t, ring) + 0.55 * high.next (pitch * 1.78 * bend) * fall (t, ring * 0.6);
            const auto n = noise.next();
            const auto rattle = (0.55 * hp (n) + 0.9 * top (n)) * (0.65 * fall (t, wires) + 0.35 * fall (t, wires * 0.25));
            return std::tanh (0.95 * shell + 1.35 * rattle);
        });
    }

    std::shared_ptr<const Sample> clap()
    {
        return make (0.4, 0.7f, [noise = Noise (5), band = bandPass (1250.0, 1.1), hp = highPass (700.0)] (double t) mutable
        {
            // Several hands, not quite together, then the room.
            double hands = 0;
            for (const auto at : { 0.0, 0.0105, 0.021 })
                hands = juce::jmax (hands, fall (t - at, 0.0035));
            return hp (band (noise.next())) * (hands + 0.8 * fall (t - 0.0305, 0.06));
        });
    }

    std::shared_ptr<const Sample> rim()
    {
        return make (0.12, 0.65f, [a = Tone(), b = Tone(), noise = Noise (6), hp = highPass (2500.0)] (double t) mutable
        {
            return a.next (1720.0) * fall (t, 0.009) + 0.7 * b.next (815.0) * fall (t, 0.016) + 0.5 * hp (noise.next()) * fall (t, 0.0025);
        });
    }

    std::shared_ptr<const Sample> tom (double hz, juce::uint32 seed)
    {
        return make (0.75, 0.8f, [=, body = Tone(), over = Tone(), noise = Noise (seed), skin = bandPass (hz * 9.0, 0.8)] (double t) mutable
        {
            const auto bend = 1.0 + 0.45 * fall (t, 0.03);
            return std::tanh (1.25 * body.next (hz * bend) * fall (t, 0.19) + 0.3 * over.next (hz * 1.59 * bend) * fall (t, 0.07)
                              + 0.7 * skin (noise.next()) * fall (t, 0.012));
        });
    }

    std::shared_ptr<const Sample> hat (double seconds, double tau, float peak, juce::uint32 seed)
    {
        return make (seconds, peak, [=, metal = Metal (1.0), noise = Noise (seed), band = bandPass (9500.0, 0.8), hp = highPass (7000.0)] (double t) mutable
        {
            return hp (band (metal.next()) + 0.35 * noise.next()) * (0.7 * fall (t, tau) + 0.3 * fall (t, tau * 0.2));
        });
    }

    std::shared_ptr<const Sample> crash()
    {
        // Different noise left and right makes it wide.
        const auto side = [] (juce::uint32 seed, double scale)
        {
            return [metal = Metal (scale), noise = Noise (seed), hp = highPass (3800.0), body = bandPass (6200.0, 0.5)] (double t) mutable
            {
                const auto n = noise.next();
                return hp (0.45 * metal.next() + 0.55 * n) * 0.7 * fall (t, 0.5) + body (n) * 0.6 * fall (t, 0.12);
            };
        };
        return make (2.2, 0.6f, side (7, 1.31), side (8, 1.37));
    }

    std::shared_ptr<const Sample> ride()
    {
        const auto side = [] (juce::uint32 seed, double scale)
        {
            return [metal = Metal (scale), noise = Noise (seed), hp = highPass (5200.0), ping = Tone(), ping2 = Tone()] (double t) mutable
            {
                const auto wash = hp (0.7 * metal.next() + 0.22 * noise.next());
                return wash * (0.45 * fall (t, 0.55) + 0.55 * fall (t, 0.03))
                       + 0.09 * (ping.next (3110.0) + 0.7 * ping2.next (4680.0)) * fall (t, 0.28);
            };
        };
        return make (2.0, 0.45f, side (9, 1.52), side (10, 1.55));
    }

    // ---- The Boom kit: an electronic one, with a long low kick ----------------------------------

    std::shared_ptr<const Sample> boomKick()
    {
        return make (1.7, 0.9f, [body = Tone(), noise = Noise (31), click = lowPass (2500.0)] (double t) mutable
        {
            const auto boom = body.next (46.0 + 70.0 * fall (t, 0.018) + 160.0 * fall (t, 0.004)) * fall (t, 0.45);
            return std::tanh (1.35 * boom + 0.35 * click (noise.next()) * fall (t, 0.002));
        });
    }

    std::shared_ptr<const Sample> boomSnare (double pitch, double wires, juce::uint32 seed)
    {
        return make (0.4, 0.75f, [=, low = Tone(), high = Tone(), noise = Noise (seed), hp = highPass (2200.0)] (double t) mutable
        {
            const auto shell = low.next (pitch) * fall (t, 0.045) + 0.7 * high.next (pitch * 1.83) * fall (t, 0.028);
            return 0.9 * shell + 0.75 * hp (noise.next()) * fall (t, wires);
        });
    }

    std::shared_ptr<const Sample> boomTom (double hz)
    {
        return make (1.0, 0.8f, [=, body = Tone()] (double t) mutable
        {
            return std::tanh (1.2 * body.next (hz * (1.0 + 0.6 * fall (t, 0.025))) * fall (t, 0.26));
        });
    }

    /** A cymbal of the ringing squares alone: `scale` moves its pitch, `air` adds noise. */
    std::shared_ptr<const Sample> metalHat (double seconds, double tau, double scale, double air, float peak, juce::uint32 seed)
    {
        return make (seconds, peak, [=, metal = Metal (scale), noise = Noise (seed), band = bandPass (8200.0, 1.4), hp = highPass (6500.0)] (double t) mutable
        {
            return hp (band (metal.next()) + air * noise.next()) * fall (t, tau);
        });
    }

    std::shared_ptr<const Sample> metalCymbal (double seconds, double tau, double scale, double air, float peak, juce::uint32 seed)
    {
        const auto side = [=] (juce::uint32 s, double k)
        {
            return [=, metal = Metal (k), noise = Noise (s), hp = highPass (4200.0)] (double t) mutable
            {
                return hp (metal.next() + air * noise.next()) * (0.6 * fall (t, tau) + 0.4 * fall (t, tau * 0.12));
            };
        };
        return make (seconds, peak, side (seed, scale), side (seed + 1, scale * 1.03));
    }

    std::shared_ptr<const Sample> longClap (double tail, double hz, juce::uint32 seed)
    {
        return make (0.7, 0.7f, [=, noise = Noise (seed), band = bandPass (hz, 1.6), hp = highPass (600.0)] (double t) mutable
        {
            double hands = 0;
            for (const auto at : { 0.0, 0.009, 0.018, 0.027 })
                hands = juce::jmax (hands, fall (t - at, 0.004));
            return std::tanh (2.0 * hp (band (noise.next())) * (hands + 0.7 * fall (t - 0.03, tail)));
        });
    }

    std::shared_ptr<const Sample> woodClick (double hz)
    {
        return make (0.15, 0.6f, [=, a = Tone(), b = Tone()] (double t) mutable
        {
            return a.next (hz) * fall (t, 0.02) + 0.4 * b.next (hz * 1.47) * fall (t, 0.008);
        });
    }

    std::shared_ptr<const Sample> boom (const juce::String& id)
    {
        if (id == "kick")        return boomKick();
        if (id == "rim")         return woodClick (2450.0);
        if (id == "snare")       return boomSnare (182.0, 0.1, 32);
        if (id == "clap")        return longClap (0.11, 1100.0, 33);
        if (id == "snare-tight") return boomSnare (236.0, 0.05, 34);
        if (id == "tom-1")       return boomTom (58.0);
        if (id == "tom-2")       return boomTom (72.0);
        if (id == "tom-3")       return boomTom (90.0);
        if (id == "tom-4")       return boomTom (112.0);
        if (id == "tom-5")       return boomTom (138.0);
        if (id == "tom-6")       return boomTom (170.0);
        if (id == "hat-closed")  return metalHat (0.12, 0.02, 1.0, 0.05, 0.42f, 35);
        if (id == "hat-pedal")   return metalHat (0.08, 0.012, 1.0, 0.05, 0.3f, 36);
        if (id == "hat-open")    return metalHat (1.2, 0.3, 1.0, 0.05, 0.42f, 37);
        if (id == "crash")       return metalCymbal (2.4, 0.65, 1.0, 0.25, 0.55f, 38);
        if (id == "ride")        return metalCymbal (1.6, 0.4, 1.45, 0.04, 0.42f, 40);
        return nullptr;
    }

    // ---- The Dance kit: a hard kick, bright hats, a wide clap ------------------------------------

    std::shared_ptr<const Sample> danceKick()
    {
        return make (0.55, 0.9f, [body = Tone(), noise = Noise (51), click = highPass (1800.0)] (double t) mutable
        {
            const auto punch = body.next (51.0 + 150.0 * fall (t, 0.024) + 420.0 * fall (t, 0.005)) * (t < 0.06 ? 1.0 : fall (t - 0.06, 0.1));
            return std::tanh (2.6 * punch) + 0.25 * click (noise.next()) * fall (t, 0.004);
        });
    }

    std::shared_ptr<const Sample> danceSnare (double pitch, double wires, juce::uint32 seed)
    {
        return make (0.4, 0.75f, [=, low = Tone(), high = Tone(), noise = Noise (seed), hp = highPass (900.0), top = highPass (5000.0)] (double t) mutable
        {
            const auto bend = 1.0 + 0.8 * fall (t, 0.012);
            const auto shell = low.next (pitch * bend) * fall (t, 0.06) + 0.5 * high.next (pitch * 1.6 * bend) * fall (t, 0.03);
            const auto n = noise.next();
            return std::tanh (1.4 * shell + 0.6 * hp (n) * fall (t, wires) + 0.5 * top (n) * fall (t, wires * 1.5));
        });
    }

    std::shared_ptr<const Sample> dance (const juce::String& id)
    {
        if (id == "kick")        return danceKick();
        if (id == "rim")         return woodClick (1700.0);
        if (id == "snare")       return danceSnare (196.0, 0.09, 52);
        if (id == "clap")        return longClap (0.08, 1500.0, 53);
        if (id == "snare-tight") return danceSnare (248.0, 0.05, 54);
        if (id == "tom-1")       return tom (82.0, 61);
        if (id == "tom-2")       return tom (104.0, 62);
        if (id == "tom-3")       return tom (128.0, 63);
        if (id == "tom-4")       return tom (156.0, 64);
        if (id == "tom-5")       return tom (190.0, 65);
        if (id == "tom-6")       return tom (232.0, 66);
        if (id == "hat-closed")  return metalHat (0.14, 0.026, 1.35, 0.5, 0.42f, 55);
        if (id == "hat-pedal")   return metalHat (0.1, 0.016, 1.35, 0.5, 0.3f, 56);
        if (id == "hat-open")    return metalHat (0.7, 0.17, 1.35, 0.5, 0.42f, 57);
        if (id == "crash")       return metalCymbal (2.2, 0.5, 1.6, 1.1, 0.6f, 58);
        if (id == "ride")        return metalCymbal (1.8, 0.45, 1.8, 0.3, 0.45f, 60);
        return nullptr;
    }

    // ---- The Taiko kit: Japanese drums, on the standard kit's notes -------------------------------

    /** A drum with a skin on both ends: a round skin's own tones, dropping as the hit fades, and the stick. */
    std::shared_ptr<const Sample> taikoDrum (double hz, double seconds, float peak, juce::uint32 seed, double stick = 0.7)
    {
        return make (seconds, peak, [=, tones = std::array<Tone, 6>(), noise = Noise (seed), skin = lowPass (1800.0)] (double t) mutable
        {
            constexpr std::array<double, 6> ratio { 1, 1.594, 2.136, 2.296, 2.65, 3.16 }, level { 1, 0.55, 0.35, 0.25, 0.2, 0.12 }, lasts { 1, 0.55, 0.4, 0.35, 0.3, 0.2 };
            double sum = 0;
            for (size_t i = 0; i < 6; ++i)
                sum += level[i] * tones[i].next (hz * ratio[i] * (1.0 + 0.16 * fall (t, 0.035))) * fall (t, seconds * 0.22 * lasts[i]);
            return std::tanh (1.5 * sum) + stick * 1.7 * skin (noise.next()) * fall (t, 0.012);
        });
    }

    /** The shime-daiko: small, its skins roped tight, so it is high and dry. */
    std::shared_ptr<const Sample> shime (double hz, double seconds, juce::uint32 seed)
    {
        return make (seconds, 0.7f, [=, low = Tone(), high = Tone(), noise = Noise (seed), hp = highPass (1500.0), top = bandPass (4200.0, 0.6)] (double t) mutable
        {
            const auto bend = 1.0 + 0.10 * fall (t, 0.012);
            const auto n = noise.next();
            return std::tanh (0.8 * low.next (hz * bend) * fall (t, seconds * 0.16) + 0.45 * high.next (hz * 1.594 * bend) * fall (t, seconds * 0.10)
                              + 1.2 * (0.55 * hp (n) + 0.9 * top (n)) * (0.5 * fall (t, seconds * 0.12) + 0.5 * fall (t, 0.008)));
        });
    }

    /** Wood on wood: the rim of a drum (ka), and the hyoshigi, two blocks clapped together. */
    std::shared_ptr<const Sample> wood (std::array<double, 4> hz, double ring, float peak, juce::uint32 seed)
    {
        return make (ring * 9.0, peak, [=, tones = std::array<Tone, 4>(), noise = Noise (seed), hp = highPass (1200.0)] (double t) mutable
        {
            constexpr std::array<double, 4> level { 1, 0.8, 0.6, 0.3 };
            double sum = 0;
            for (size_t i = 0; i < 4; ++i)
                sum += level[i] * tones[i].next (hz[i]) * fall (t, ring / (1.0 + 0.3 * (double) i));
            return sum + 1.3 * hp (noise.next()) * fall (t, 0.006);
        });
    }

    std::shared_ptr<const Sample> taiko (const juce::String& id)
    {
        if (id == "kick")        return taikoDrum (62.0, 2.2, 0.9f, 71);                              // o-daiko
        if (id == "rim")         return wood ({ 880, 1430, 2350, 3700 }, 0.022, 0.6f, 72);            // its rim: "ka"
        if (id == "snare")       return shime (345.0, 0.55, 73);
        if (id == "clap")        return wood ({ 1950, 2780, 3900, 5600 }, 0.030, 0.6f, 74);           // hyoshigi
        if (id == "snare-tight") return shime (430.0, 0.4, 75);
        if (id == "tom-1")       return taikoDrum (78.0, 1.7, 0.85f, 76);                             // nagado-daiko, low to high
        if (id == "tom-2")       return taikoDrum (98.0, 1.4, 0.8f, 77);
        if (id == "tom-3")       return taikoDrum (118.0, 1.2, 0.8f, 78);
        if (id == "tom-4")       return taikoDrum (140.0, 1.0, 0.8f, 79);
        if (id == "tom-5")       return taikoDrum (165.0, 0.8, 0.8f, 80);
        if (id == "tom-6")       return taikoDrum (200.0, 0.7, 0.8f, 81);
        if (id == "hat-closed")  return hat (0.25, 0.045, 0.4f, 82);                                  // chappa, small cymbals: choked,
        if (id == "hat-pedal")   return hat (0.18, 0.026, 0.3f, 83);                                  // pressed together,
        if (id == "hat-open")    return hat (1.4, 0.36, 0.4f, 84);                                    // and ringing
        if (id == "crash")       return metalCymbal (3.0, 0.8, 0.45, 0.8, 0.6f, 85);                  // dora, a gong
        if (id == "ride")        return metalCymbal (0.9, 0.16, 0.9, 1.6, 0.45f, 87);                 // atarigane, a hand gong
        return nullptr;
    }

    // ---- The Lo-Fi kit: the standard one through an old sampler ----------------------------------

    std::shared_ptr<const Sample> calculate (const juce::String& id);

    /** Lower and slower, dulled, held at 12 kHz in 7-bit steps, as an early sampler played it. */
    std::shared_ptr<const Sample> lofi (const juce::String& id)
    {
        const auto from = calculate (id);
        if (from == nullptr)
            return nullptr;

        constexpr double speed = 0.89; // two semitones down
        float peak = 0;
        for (const auto* channel : { &from->left, &from->right })
            for (const auto x : *channel)
                peak = juce::jmax (peak, std::abs (x));

        const auto side = [peak] (std::vector<float> source)
        {
            return [=, source = std::move (source), dull = lowPass (5200.0), after = lowPass (8000.0), held = 0.0, count = 0] (double t) mutable
            {
                const auto at = t * soundRate * speed;
                const auto n = (size_t) at;
                const auto x = n + 1 < source.size() ? source[n] + (source[n + 1] - source[n]) * (at - (double) n) : 0.0;
                const auto y = dull (std::tanh (1.8 * x / peak));
                if (count++ % 4 == 0)
                    held = std::round (y * 64.0) / 64.0;
                return after (held);
            };
        };

        return make (from->length() / soundRate / speed, peak, side (from->left), side (from->right));
    }

    std::shared_ptr<const Sample> calculate (const juce::String& id)
    {
        if (id.startsWith ("boom/"))  return boom (id.fromFirstOccurrenceOf ("/", false, false));
        if (id.startsWith ("dance/")) return dance (id.fromFirstOccurrenceOf ("/", false, false));
        if (id.startsWith ("taiko/")) return taiko (id.fromFirstOccurrenceOf ("/", false, false));
        if (id.startsWith ("lofi/"))  return lofi (id.fromFirstOccurrenceOf ("/", false, false));

        if (id == "kick")       return kick();
        if (id == "rim")        return rim();
        if (id == "snare")      return snare (188.0, 0.075, 0.12, 2);
        if (id == "clap")       return clap();
        if (id == "snare-tight") return snare (238.0, 0.045, 0.065, 3);
        if (id == "tom-1")      return tom (74.0, 11);
        if (id == "tom-2")      return tom (92.0, 12);
        if (id == "tom-3")      return tom (112.0, 13);
        if (id == "tom-4")      return tom (134.0, 14);
        if (id == "tom-5")      return tom (162.0, 15);
        if (id == "tom-6")      return tom (196.0, 16);
        if (id == "hat-closed") return hat (0.2, 0.032, 0.42f, 4);
        if (id == "hat-pedal")  return hat (0.16, 0.022, 0.3f, 17);
        if (id == "hat-open")   return hat (0.95, 0.24, 0.42f, 18);
        if (id == "crash")      return crash();
        if (id == "ride")       return ride();
        return nullptr;
    }
}

const std::vector<Sound>& sounds()
{
    static const std::vector<Sound> list {
        { "kick", "Kick", 36, 0 },
        { "rim", "Rim", 37, 0 },
        { "snare", "Snare", 38, 0 },
        { "clap", "Clap", 39, 0 },
        { "snare-tight", "Tight Snare", 40, 0 },
        { "tom-1", "Low Floor Tom", 41, 0 },
        { "hat-closed", "Closed Hat", 42, 1 },
        { "tom-2", "High Floor Tom", 43, 0 },
        { "hat-pedal", "Pedal Hat", 44, 1 },
        { "tom-3", "Low Tom", 45, 0 },
        { "hat-open", "Open Hat", 46, 1 },
        { "tom-4", "Low Mid Tom", 47, 0 },
        { "tom-5", "High Mid Tom", 48, 0 },
        { "crash", "Crash", 49, 0 },
        { "tom-6", "High Tom", 50, 0 },
        { "ride", "Ride", 51, 0 },
    };
    return list;
}

const std::vector<KitInfo>& kits()
{
    static const std::vector<KitInfo> list { { "", "Standard Kit" }, { "boom", "Boom Kit" }, { "dance", "Dance Kit" }, { "lofi", "Lo-Fi Kit" },
                                             { "taiko", "Taiko" } };
    return list;
}

juce::String soundOn (const juce::String& kit, int note)
{
    for (const auto& s : sounds())
        if (s.note == note)
        {
            for (const auto& k : kits())
                if (kit.isNotEmpty() && kit == k.id)
                    return kit + "/" + s.id;
            return s.id;
        }

    return {};
}

std::shared_ptr<const Sample> makeSound (const juce::String& id)
{
    JUCE_ASSERT_MESSAGE_THREAD
    static std::map<std::string, std::shared_ptr<const Sample>> made;

    if (const auto found = made.find (id.toStdString()); found != made.end())
        return found->second;

    auto sound = calculate (id);
    if (sound != nullptr)
        made[id.toStdString()] = sound;
    return sound;
}

} // namespace label::drums
