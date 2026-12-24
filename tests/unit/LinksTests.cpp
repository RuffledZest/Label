// About's links: Label opens only its own project pages in the browser (engine/bridge/Links.h).
#include "TestHelpers.h"
#include "bridge/Links.h"

using label::links::isProjectPage;

TEST_CASE ("About opens the project's own pages and nothing else")
{
    const juce::String repo = "https://github.com/RuffledZest/Label";

    CHECK (isProjectPage (repo, repo));
    CHECK (isProjectPage (repo + "/blob/main/PRIVACY.md", repo));
    CHECK (isProjectPage (repo + "#readme", repo));

    // A new issue with a report in it, handed to the browser as it is (words, quotes, line breaks).
    const auto issue = repo + "/issues/new?body=It%27s%20%22gone%22%20%26%20100%25%0A%0A%E6%AD%8C";
    CHECK (isProjectPage (issue, repo));
    CHECK (juce::URL::removeEscapeChars (juce::URL (issue).toString (true)) == juce::URL::removeEscapeChars (issue));
    CHECK (juce::URL (issue).toString (true).contains ("%0A%0A"));

    // Another project whose name starts the same, other sites, other schemes.
    CHECK_FALSE (isProjectPage ("https://github.com/RuffledZest/LabelEvil", repo));
    CHECK_FALSE (isProjectPage ("https://example.com", repo));
    CHECK_FALSE (isProjectPage ("file:///C:/Windows/System32/calc.exe", repo));
    CHECK_FALSE (isProjectPage ("", repo));

    // Nothing that could break out of the address (quotes, spaces, backslashes).
    CHECK_FALSE (isProjectPage (repo + "/\" calc", repo));
    CHECK_FALSE (isProjectPage (repo + "/a b", repo));
    CHECK_FALSE (isProjectPage (repo + "\\..\\x", repo));

    // No address configured (a build without one): nothing opens.
    CHECK_FALSE (isProjectPage (repo, ""));
    CHECK_FALSE (isProjectPage ("http://github.com/RuffledZest/Label", "http://github.com/RuffledZest/Label"));
}
