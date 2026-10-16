#include "daw/Recovery.h"

namespace label::recovery
{

namespace
{
    juce::File snapshotFile()   { return folder().getChildFile ("recovery.json"); }
}

juce::File folder()
{
    return juce::File::getSpecialLocation (juce::File::windowsLocalAppData)
               .getChildFile (LABEL_PRODUCT_NAME)
               .getChildFile ("Recovery");
}

juce::Result write (const Snapshot& snapshot)
{
    if (! folder().createDirectory())
        return juce::Result::fail ("Couldn't create " + folder().getFullPathName());

    auto* object = new juce::DynamicObject();
    object->setProperty ("bundle", snapshot.bundle.getFullPathName());
    object->setProperty ("untitled", snapshot.untitled);
    object->setProperty ("savedAt", snapshot.savedAt.toISO8601 (true));
    object->setProperty ("project", snapshot.project);

    // Temp file + swap: a crash during this write must not destroy the previous snapshot.
    juce::TemporaryFile temp (snapshotFile());

    if (! temp.getFile().replaceWithText (juce::JSON::toString (juce::var (object), true)))
        return juce::Result::fail ("Couldn't write the recovery file.");

    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Couldn't replace the recovery file.");

    return juce::Result::ok();
}

std::optional<Snapshot> find()
{
    const auto file = snapshotFile();

    if (! file.existsAsFile())
        return std::nullopt;

    juce::var json;

    if (juce::JSON::parse (file.loadFileAsString(), json).failed() || ! json["project"].isObject())
        return std::nullopt;

    Snapshot snapshot;
    snapshot.bundle = juce::File (json["bundle"].toString());
    snapshot.untitled = (bool) json["untitled"];
    snapshot.savedAt = juce::Time::fromISO8601 (json["savedAt"].toString());
    snapshot.project = json["project"];
    return snapshot;
}

void clear()
{
    snapshotFile().deleteFile();
}

} // namespace label::recovery
