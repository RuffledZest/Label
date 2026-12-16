#pragma once

#include <juce_core/juce_core.h>

#include <cmath>
#include <string>
#include <unordered_map>

namespace label::json
{

/** A var as JSON text on one line, as juce::JSON::toString (v, true) gives it, only faster.

    JUCE's writer makes a new juce::String for every character of every string it writes
    (JSONFormatter::writeString: out << String::charToString (c)), which took ~0.2 s of each
    refresh in a 200-track song (~2 MB of state). This writes into one std::string.

    The text can differ from JUCE's in spacing and in how whole numbers look ("40" for its "40.0"),
    never in the values the page reads: other doubles are written as JUCE writes them (rounded, so
    0.1 * 3 arrives as 0.3, not 0.30000000000000004). JUCE keeps that formatting to itself, so each
    such value is formatted by juce::JSON once and remembered: songs repeat the same few thousand
    (note lengths, positions). Non-ASCII text is written as UTF-8, as JUCE's default does; control
    characters are escaped. Values JSON can't hold (NaN, infinity, functions, binary data) are
    written as null. */
namespace detail
{
    inline void writeString (std::string& out, const juce::String& s)
    {
        static constexpr char hex[] = "0123456789abcdef";
        out += '"';

        const auto* p = s.toRawUTF8();
        for (; *p != 0; ++p)
        {
            const auto c = (unsigned char) *p;
            switch (c)
            {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b";  break;
                case '\f': out += "\\f";  break;
                case '\t': out += "\\t";  break;
                case '\r': out += "\\r";  break;
                case '\n': out += "\\n";  break;
                default:
                    if (c < 0x20 || c == 0x7f)
                    {
                        out += "\\u00";
                        out += hex[c >> 4];
                        out += hex[c & 15];
                    }
                    else
                    {
                        out += (char) c;
                    }
            }
        }

        out += '"';
    }

    inline void writeDouble (std::string& out, double d)
    {
        if (! std::isfinite (d))
        {
            out += "null";
            return;
        }

        // Whole numbers: exactly, whatever the spelling.
        if (std::abs (d) < 1.0e15 && d == std::floor (d))
        {
            out += std::to_string ((long long) d);
            return;
        }

        // Others as JUCE writes them, worked out once per value (per thread).
        thread_local std::unordered_map<double, std::string> written;
        if (written.size() > 100000)
            written.clear();

        auto [it, added] = written.try_emplace (d);
        if (added)
            it->second = juce::JSON::toString (juce::var (d), true).toStdString();
        out += it->second;
    }

    inline void write (std::string& out, const juce::var& v)
    {
        if (v.isVoid() || v.isUndefined() || v.isMethod() || v.isBinaryData())
        {
            out += "null";
        }
        else if (v.isBool())
        {
            out += (bool) v ? "true" : "false";
        }
        else if (v.isInt() || v.isInt64())
        {
            out += std::to_string ((juce::int64) v);
        }
        else if (v.isDouble())
        {
            writeDouble (out, (double) v);
        }
        else if (v.isString())
        {
            writeString (out, v.toString());
        }
        else if (const auto* array = v.getArray())
        {
            out += '[';
            for (int i = 0; i < array->size(); ++i)
            {
                if (i > 0)
                    out += ',';
                write (out, array->getReference (i));
            }
            out += ']';
        }
        else if (auto* object = v.getDynamicObject())
        {
            out += '{';
            bool first = true;
            for (const auto& property : object->getProperties())
            {
                if (! first)
                    out += ',';
                first = false;
                writeString (out, property.name.toString());
                out += ':';
                write (out, property.value);
            }
            out += '}';
        }
        else
        {
            out += "null"; // another kind of object: JUCE asks it to write itself; Label sends none
        }
    }
}

inline juce::String toText (const juce::var& v)
{
    std::string out;
    out.reserve (256);
    detail::write (out, v);
    return juce::String::fromUTF8 (out.data(), (int) out.size());
}

} // namespace label::json
