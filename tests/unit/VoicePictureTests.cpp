// A voice's own picture (vocal/core/VoicePicture).
#include "TestHelpers.h"
#include "vocal/core/VoicePicture.h"

using namespace label;
using namespace label::test;

TEST_CASE ("voice picture: the one the voice names, only from its own folder")
{
    TempFolder temp;
    const auto voice = temp.dir.getChildFile ("Voice");
    REQUIRE (voice.getChildFile ("art").createDirectory());
    CHECK (vocal::findVoicePicture (voice) == juce::File());
    CHECK (vocal::voicePictureUrl (voice).isEmpty());

    REQUIRE (voice.getChildFile ("icon.bmp").replaceWithText ("BM..."));
    CHECK (vocal::findVoicePicture (voice).getFileName() == "icon.bmp");

    REQUIRE (voice.getChildFile ("art/face.png").replaceWithData ("\x89PNG....", 8));
    REQUIRE (voice.getChildFile ("character.txt").replaceWithText ("name=A\r\nImage = art\\face.png\r\n"));
    CHECK (vocal::findVoicePicture (voice).getFileName() == "face.png");
    CHECK (vocal::voicePictureUrl (voice).startsWith ("data:image/png;base64,"));

    // OpenUtau's file wins; its larger portrait is only used without an icon.
    REQUIRE (voice.getChildFile ("face.jpg").replaceWithData ("\xff\xd8\xff\xe0", 4));
    REQUIRE (voice.getChildFile ("character.yaml").replaceWithText ("name: A\nportrait: \"face.jpg\"\n"));
    CHECK (vocal::findVoicePicture (voice).getFileName() == "face.png");
    REQUIRE (voice.getChildFile ("character.yaml").replaceWithText ("name: A\nimage: \"face.jpg\"\n"));
    CHECK (vocal::voicePictureUrl (voice).startsWith ("data:image/jpeg;base64,"));
}

TEST_CASE ("voice picture: files elsewhere and files that aren't pictures are left alone")
{
    TempFolder temp;
    const auto voice = temp.dir.getChildFile ("Voice");
    REQUIRE (voice.createDirectory());
    REQUIRE (temp.dir.getChildFile ("secret.png").replaceWithData ("\x89PNG....", 8));

    for (const auto& name : { juce::String ("../secret.png"), temp.dir.getChildFile ("secret.png").getFullPathName() })
    {
        REQUIRE (voice.getChildFile ("character.txt").replaceWithText ("image=" + name));
        CHECK (vocal::findVoicePicture (voice) == juce::File());
    }

    REQUIRE (voice.getChildFile ("notes.png").replaceWithText ("just text"));
    REQUIRE (voice.getChildFile ("character.txt").replaceWithText ("image=notes.png"));
    CHECK (vocal::voicePictureUrl (voice).isEmpty());
}
