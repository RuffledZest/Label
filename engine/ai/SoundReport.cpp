#include "ai/SoundReport.h"

#include <cmath>
#include <vector>

namespace label::ai
{

namespace
{
    bool isNumber (const juce::var& v)    { return v.isDouble() || v.isInt() || v.isInt64(); }

    double round1 (double v)              { return std::round (v * 10.0) / 10.0; }

    /** How loud each part of the hearing range is against all of them together, in dB over the whole
        length. The analyser's own averages are of decibels, where a pause counts as much as a chorus. */
    juce::var toneOf (const juce::var& bands)
    {
        const auto* list = bands.getArray();
        if (list == nullptr)
            return {};

        std::vector<std::pair<juce::String, double>> powers;
        double total = 0;

        for (const auto& band : *list)
        {
            double sum = 0;
            const auto* levels = band["levelsDb"].getArray();
            if (levels != nullptr)
                for (const auto& db : *levels)
                    sum += std::pow (10.0, (double) db / 10.0);

            powers.emplace_back (band["name"].toString() + "_" + band["lowHz"].toString() + "_" + band["highHz"].toString() + "hz", sum);
            total += sum;
        }

        if (total <= 0)
            return {};

        auto* tone = new juce::DynamicObject();
        for (const auto& [name, power] : powers)
            tone->setProperty (name, round1 (std::max (-60.0, 10.0 * std::log10 (std::max (1.0e-12, power / total)))));
        return juce::var (tone);
    }
}

juce::var soundReport (const juce::var& analysis, bool mix)
{
    const auto& levels = analysis["levels"].isObject() ? analysis["levels"] : analysis;
    auto* out = new juce::DynamicObject();
    const juce::var result (out);
    juce::Array<juce::var> check;

    out->setProperty ("seconds", analysis["seconds"]);

    // Under -70 dB there is nothing to hear, and nothing the other figures could mean.
    if (! isNumber (levels["peakDb"]) || (double) levels["peakDb"] < -70.0)
    {
        out->setProperty ("silent", true);
        return result;
    }

    const auto copy = [out, &levels] (const char* name, const char* from)
    {
        if (isNumber (levels[from]))
            out->setProperty (name, levels[from]);
    };
    copy ("lufs", "integratedLufs");
    copy ("loudest_3s_lufs", "maxShortTermLufs");
    copy ("loudness_range_lu", "loudnessRangeLu");
    copy ("true_peak_db", "truePeakDb");

    const auto& dynamics = analysis["dynamics"].isObject() ? analysis["dynamics"] : levels["dynamics"];
    if (isNumber (dynamics["crestFactorDb"]))
        out->setProperty ("peak_over_average_db", dynamics["crestFactorDb"]);

    if (const auto tone = toneOf (analysis["spectrogram"]["bands"]); tone.isObject())
        out->setProperty ("tone_db", tone);

    if (const auto peak = (double) levels["truePeakDb"]; mix && peak > 0.0)
        check.add ("Peaks go over 0 dB: it distorts in most files and players. Turn the master down or limit it.");
    else if (mix && peak > -1.0)
        check.add ("Peaks are above -1 dB: streaming services' files may distort. A limiter on the master, or a lower master, gives room.");

    if (const auto& stereo = analysis["stereo"]; stereo.isObject())
    {
        auto* s = new juce::DynamicObject();
        const auto keep = [s] (const char* name, const juce::var& value)
        {
            if (isNumber (value))
                s->setProperty (name, value);
        };
        keep ("width", stereo["width"]);
        keep ("correlation", stereo["correlation"]);
        keep ("balance", stereo["balance"]);
        keep ("mono_loss_db", stereo["monoLossDb"]);
        keep ("low_correlation", stereo["lowBand"]["correlation"]);
        out->setProperty ("stereo", juce::var (s));

        if (isNumber (stereo["correlation"]) && (double) stereo["correlation"] < -0.2)
            check.add ("Left and right cancel each other: much of it disappears on a mono speaker.");
        // Low notes that differ between the sides are only a fault where there are low notes.
        else if (isNumber (stereo["lowBand"]["correlation"]) && (double) stereo["lowBand"]["correlation"] < 0.0
                 && (double) analysis["spectrum"]["balance"]["lowPct"] >= 10.0)
            check.add ("The lows below 200 Hz cancel between left and right: they go weak on a mono speaker.");

        if (mix && isNumber (stereo["balance"]) && std::abs ((double) stereo["balance"]) > 0.2)
            check.add (juce::String ("The mix leans to the ") + ((double) stereo["balance"] < 0 ? "left." : "right."));
    }

    if (! check.isEmpty())
        out->setProperty ("check", check);
    return result;
}

} // namespace label::ai
