#pragma once

#include <juce_core/juce_core.h>

namespace label::vocal
{

/** A voice's picture, as its character.txt (image=) or character.yaml (image:, else portrait:) names it,
    or an icon file beside them. Only one inside the voice's folder; an empty File if there is none. */
juce::File findVoicePicture (const juce::File& voiceFolder);

/** The picture as a data: URL for the window. Empty if there is none, it isn't a PNG, JPEG, GIF, WebP or
    BMP image, or it's over 4 MB. */
juce::String voicePictureUrl (const juce::File& voiceFolder);

} // namespace label::vocal
