#include "daw/SoundDelay.h"

#include <cmath>

#if JUCE_WINDOWS
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <propidl.h>
#endif

namespace label::sounddelay
{

namespace
{
    constexpr auto settingName = "soundDelays";

    juce::String keyOf (const juce::String& driver, const juce::String& device) { return driver + "|" + device; }

    /** The kept delays, as an object of its own (changing it doesn't change the settings). */
    juce::DynamicObject::Ptr read (juce::PropertiesFile& settings)
    {
        const auto saved = juce::JSON::parse (settings.getValue (settingName));
        if (auto* object = saved.getDynamicObject())
            return object;
        return new juce::DynamicObject();
    }
}

std::optional<double> get (juce::PropertiesFile& settings, const juce::String& driver, const juce::String& device)
{
    const auto all = read (settings);
    const auto value = all->getProperty (juce::Identifier (keyOf (driver, device)));

    if (! (value.isDouble() || value.isInt() || value.isInt64()) || ! std::isfinite ((double) value))
        return {};

    return juce::jlimit (0.0, longestMs, (double) value);
}

void set (juce::PropertiesFile& settings, const juce::String& driver, const juce::String& device, std::optional<double> ms)
{
    if (device.isEmpty())
        return;

    const auto all = read (settings);
    const juce::Identifier key (keyOf (driver, device));

    if (ms.has_value() && std::isfinite (*ms))
        all->setProperty (key, juce::jlimit (0.0, longestMs, *ms));
    else
        all->removeProperty (key);

    settings.setValue (settingName, juce::JSON::toString (juce::var (all.get()), true));
    settings.saveIfNeeded();
}

#if JUCE_WINDOWS
bool isBluetooth (const juce::String& device)
{
    // PKEY_Device_FriendlyName (what JUCE names an output by) and PKEY_Device_EnumeratorName (what the
    // device is connected through), written out: the headers only declare them.
    constexpr GUID keys { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } };
    constexpr PROPERTYKEY friendlyName { keys, 14 }, enumeratorName { keys, 24 };

    struct Release { void operator() (IUnknown* p) const { if (p != nullptr) p->Release(); } };

    IMMDeviceEnumerator* enumerator = nullptr;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &enumerator)))
        return false;
    const std::unique_ptr<IUnknown, Release> keepEnumerator (enumerator);

    IMMDeviceCollection* devices = nullptr;
    if (FAILED (enumerator->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &devices)))
        return false;
    const std::unique_ptr<IUnknown, Release> keepDevices (devices);

    UINT number = 0;
    devices->GetCount (&number);

    for (UINT i = 0; i < number; ++i)
    {
        IMMDevice* endpoint = nullptr;
        if (FAILED (devices->Item (i, &endpoint)))
            continue;
        const std::unique_ptr<IUnknown, Release> keepEndpoint (endpoint);

        IPropertyStore* store = nullptr;
        if (FAILED (endpoint->OpenPropertyStore (STGM_READ, &store)))
            continue;
        const std::unique_ptr<IUnknown, Release> keepStore (store);

        const auto text = [store] (const PROPERTYKEY& key)
        {
            PROPVARIANT value;
            PropVariantInit (&value);
            juce::String result;
            if (SUCCEEDED (store->GetValue (key, &value)) && value.vt == VT_LPWSTR && value.pwszVal != nullptr)
                result = juce::String (value.pwszVal);
            PropVariantClear (&value);
            return result;
        };

        // BTHENUM, BTHHFENUM (hands-free), BTHLEDEVICE and the like.
        if (text (friendlyName) == device)
            return text (enumeratorName).startsWithIgnoreCase ("BTH");
    }

    return false;
}
#else
bool isBluetooth (const juce::String&) { return false; }
#endif

void Click::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    sampleRate = device != nullptr && device->getCurrentSampleRate() > 0 ? device->getCurrentSampleRate() : 48000.0;
    position = (std::int64_t) (sampleRate * periodMs / 1000.0) - (std::int64_t) (sampleRate / 4); // the first in a quarter second
}

Click::Played Click::newest() const noexcept
{
    // The time is written before the count, so a new count never comes with an old time.
    const auto number = count.load (std::memory_order_acquire);
    return { number, playedAt.load (std::memory_order_relaxed) };
}

void Click::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                              int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto period = (std::int64_t) (sampleRate * periodMs / 1000.0);
    const auto length = (std::int64_t) (sampleRate * 0.03);

    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        if (++position >= period)
        {
            position = 0;
            playedAt.store (now + 1000.0 * i / sampleRate, std::memory_order_relaxed);
            count.fetch_add (1, std::memory_order_release);
        }

        if (position >= length)
            continue;

        // A dry tick: 1.8 kHz with a sharp start, gone in 30 ms.
        const auto t = (double) position / sampleRate;
        const auto sample = (float) (0.35 * std::exp (-t * 160.0) * std::sin (juce::MathConstants<double>::twoPi * 1800.0 * t));

        for (int ch = 0; ch < juce::jmin (2, numOutputs); ++ch)
            if (outputs[ch] != nullptr)
                outputs[ch][i] = sample;
    }
}

} // namespace label::sounddelay
