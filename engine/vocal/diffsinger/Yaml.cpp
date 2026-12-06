#include "vocal/diffsinger/Yaml.h"

#include <ryml_all.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>

namespace label::yaml
{

namespace
{
    constexpr int maxDepth = 64;

    std::string str (c4::csubstr s)    { return std::string (s.str != nullptr ? s.str : "", s.len); }

    std::string lower (std::string s)
    {
        std::transform (s.begin(), s.end(), s.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
        return s;
    }

    struct Converter
    {
        const ryml::Tree& tree;
        const std::string& name;

        [[noreturn]] void fail (const std::string& what) const
        {
            throw Error (name + ": " + what);
        }

        Node convert (ryml::id_type id, int depth) const
        {
            if (depth > maxDepth)
                fail ("nested more than " + std::to_string (maxDepth) + " levels deep");

            if (tree.is_ref (id) || tree.has_anchor (id))
                fail ("uses anchors or aliases (&, *), which Label doesn't read");

            Node node;

            if (tree.is_map (id))
            {
                node.kind = Node::Kind::map;

                for (auto child = tree.first_child (id); child != ryml::NONE; child = tree.next_sibling (child))
                {
                    const auto key = str (tree.key (child));

                    if (key == "<<")
                        fail ("uses a merge key (<<), which Label doesn't read");

                    node.fields.emplace_back (key, convert (child, depth + 1));
                }
            }
            else if (tree.is_seq (id))
            {
                node.kind = Node::Kind::sequence;

                for (auto child = tree.first_child (id); child != ryml::NONE; child = tree.next_sibling (child))
                    node.items.push_back (convert (child, depth + 1));
            }
            else if (tree.has_val (id) && ! tree.val_is_null (id))
            {
                node.kind = Node::Kind::scalar;
                node.scalar = str (tree.val (id));
            }

            return node;
        }
    };

    std::string where (const std::string& key)    { return "\"" + key + "\""; }

    std::string lineOf (const c4::yml::Location& at)
    {
        return at.line != c4::yml::npos ? " (line " + std::to_string (at.line) + ")" : std::string();
    }

    /** rapidyaml's own handlers print to the console before throwing; Label's throw quietly and
        let the caller decide what the user sees. Installed once, before the first parse. */
    void installErrorHandlers()
    {
        static const bool installed = []
        {
            ryml::Callbacks callbacks;
            callbacks.set_error_basic ([] (c4::csubstr msg, const c4::yml::ErrorDataBasic& e, void*)
                                       { throw Error (str (msg) + lineOf (e.location)); });
            callbacks.set_error_parse ([] (c4::csubstr msg, const c4::yml::ErrorDataParse& e, void*)
                                       { throw Error (str (msg) + lineOf (e.ymlloc)); });
            callbacks.set_error_visit ([] (c4::csubstr msg, const c4::yml::ErrorDataVisit&, void*)
                                       { throw Error (str (msg)); });
            ryml::set_callbacks (callbacks);
            return true;
        }();
        (void) installed;
    }
}

Node parse (const std::string& text, const std::string& name)
{
    std::string_view source (text);

    if (source.substr (0, 3) == "\xEF\xBB\xBF")
        source.remove_prefix (3);

    installErrorHandlers();

    try
    {
        const auto tree = ryml::parse_in_arena (ryml::to_csubstr (name), ryml::csubstr (source.data(), source.size()));

        if (tree.empty())
            return {};

        auto root = tree.root_id();

        if (tree.is_stream (root))
        {
            root = tree.first_child (root);

            if (root == ryml::NONE)
                return {};
        }

        return Converter { tree, name }.convert (root, 0);
    }
    catch (const Error& e)
    {
        // From the converter (already names the file) or from the parser (doesn't yet).
        const std::string what = e.what();
        throw what.rfind (name + ":", 0) == 0 ? e : Error (name + " isn't valid YAML: " + what);
    }
    catch (const std::exception& e)
    {
        throw Error (name + " isn't valid YAML: " + e.what());
    }
}

const Node* Node::find (const std::string& key) const
{
    if (kind != Kind::map)
        return nullptr;

    for (const auto& [k, v] : fields)
        if (k == key)
            return v.isNull() ? nullptr : &v;

    return nullptr;
}

std::optional<std::string> Node::text (const std::string& key) const
{
    const auto* n = find (key);

    if (n == nullptr)
        return std::nullopt;

    if (! n->isScalar())
        throw Error (where (key) + " should be a single value");

    return n->scalar;
}

std::optional<bool> Node::boolean (const std::string& key) const
{
    const auto t = text (key);

    if (! t)
        return std::nullopt;

    const auto v = lower (*t);

    if (v == "true" || v == "yes" || v == "on")
        return true;

    if (v == "false" || v == "no" || v == "off")
        return false;

    throw Error (where (key) + " should be true or false, not \"" + *t + "\"");
}

std::optional<long long> Node::integer (const std::string& key) const
{
    const auto t = text (key);

    if (! t)
        return std::nullopt;

    long long value = 0;
    const auto* end = t->data() + t->size();
    const auto [ptr, ec] = std::from_chars (t->data(), end, value);

    if (ec != std::errc() || ptr != end)
        throw Error (where (key) + " should be a whole number, not \"" + *t + "\"");

    return value;
}

std::optional<double> Node::number (const std::string& key) const
{
    const auto t = text (key);

    if (! t)
        return std::nullopt;

    // strtod reads the C locale's decimal point, which is the only one Label sets.
    char* end = nullptr;
    const auto value = std::strtod (t->c_str(), &end);

    if (t->empty() || end != t->c_str() + t->size() || ! std::isfinite (value))
        throw Error (where (key) + " should be a number, not \"" + *t + "\"");

    return value;
}

std::optional<std::vector<std::string>> Node::texts (const std::string& key) const
{
    const auto* n = find (key);

    if (n == nullptr)
        return std::nullopt;

    if (! n->isSequence())
        throw Error (where (key) + " should be a list");

    std::vector<std::string> out;

    for (const auto& item : n->items)
    {
        if (! item.isScalar())
            throw Error (where (key) + " should be a list of single values");

        out.push_back (item.scalar);
    }

    return out;
}

} // namespace label::yaml
