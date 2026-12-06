#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

/** A small YAML reader for DiffSinger voices' files (character.yaml, dsconfig.yaml, dsdict.yaml,
    vocoder.yaml), over rapidyaml (cmake/rapidyaml). Only Yaml.cpp includes rapidyaml's large
    header; everything else sees this plain tree.

    The files come from the internet, so the reader is strict: anchors and aliases ("&a", "*a",
    "<<") are refused rather than expanded (they can blow a small file up into a huge one), nesting
    deeper than 64 levels is refused, and any parse error becomes a yaml::Error with its line. */
namespace label::yaml
{

struct Error : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

struct Node
{
    enum class Kind { null, scalar, sequence, map };

    Kind kind = Kind::null;
    std::string scalar;                               // Kind::scalar
    std::vector<Node> items;                          // Kind::sequence
    std::vector<std::pair<std::string, Node>> fields; // Kind::map, in file order

    bool isNull() const     { return kind == Kind::null; }
    bool isScalar() const   { return kind == Kind::scalar; }
    bool isSequence() const { return kind == Kind::sequence; }
    bool isMap() const      { return kind == Kind::map; }

    /** A map's field, or nullptr (also for a field that is null: "key:" or "key: ~"). */
    const Node* find (const std::string& key) const;

    /** A field read as a scalar of the given type; nothing if the field is missing or null.
        Throws yaml::Error naming `key` if it is there but isn't of that type. */
    std::optional<std::string> text (const std::string& key) const;
    std::optional<bool> boolean (const std::string& key) const;     // true/false, yes/no, on/off
    std::optional<long long> integer (const std::string& key) const;
    std::optional<double> number (const std::string& key) const;
    /** A sequence of scalars ("[a, b]" or a "- a" list). */
    std::optional<std::vector<std::string>> texts (const std::string& key) const;
};

/** Parses a whole document (UTF-8, an optional byte-order mark is skipped). Throws yaml::Error.
    `name` is used in error messages ("dsconfig.yaml"). */
Node parse (const std::string& text, const std::string& name = "YAML");

} // namespace label::yaml
