#include "plugin/LabelVocalEditor.h"
#include "plugin/LabelVocalProcessor.h"

namespace label::plugin
{

namespace
{
    const juce::Colour background (0xff141417);
    const juce::Colour text (0xffe8e8ec);
    const juce::Colour dim (0xff8c8c96);
    const juce::Colour field (0xff1e1e23);

    bool isMidiFile (const juce::String& path)
    {
        return path.endsWithIgnoreCase (".mid") || path.endsWithIgnoreCase (".midi");
    }
}

LabelVocalEditor::LabelVocalEditor (LabelVocalProcessor& p)
    : AudioProcessorEditor (p), vocal (p)
{
    for (auto* l : { &voiceLabel, &notesLabel, &statusLabel, &lyricsCaption })
    {
        l->setColour (juce::Label::textColourId, dim);
        l->setJustificationType (juce::Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (*l);
    }

    voiceLabel.setColour (juce::Label::textColourId, text);
    notesLabel.setColour (juce::Label::textColourId, text);
    lyricsCaption.setText ("Lyrics, one syllable per note in order (kana, romaji or English words):", juce::dontSendNotification);

    voiceButton.onClick = [this] { chooseVoice(); };
    midiButton.onClick = [this] { chooseMidi(); };
    lyricsButton.onClick = [this] { vocal.setLyrics (lyricsEditor.getText()); };

    languageBox.addItem ("Japanese lyrics", 1);
    languageBox.addItem ("English lyrics", 2);
    languageBox.onChange = [this] { vocal.setLanguage (languageBox.getSelectedId() == 2 ? "en" : "ja"); };

    lyricsEditor.setMultiLine (false);
    lyricsEditor.setColour (juce::TextEditor::backgroundColourId, field);
    lyricsEditor.setColour (juce::TextEditor::textColourId, text);
    lyricsEditor.onReturnKey = [this] { vocal.setLyrics (lyricsEditor.getText()); };

    for (juce::Component* c : { (juce::Component*) &voiceButton, (juce::Component*) &midiButton, (juce::Component*) &lyricsButton,
                                (juce::Component*) &languageBox, (juce::Component*) &lyricsEditor })
        addAndMakeVisible (c);

    vocal.onChange = [this] { refresh(); };

    setSize (620, 300);
    refresh();
    startTimer (250);
}

LabelVocalEditor::~LabelVocalEditor()
{
    vocal.onChange = nullptr;
}

void LabelVocalEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (text);
    g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
    g.drawText (JucePlugin_Name, getLocalBounds().reduced (20, 16).removeFromTop (24), juce::Justification::topLeft);
}

void LabelVocalEditor::resized()
{
    auto area = getLocalBounds().reduced (20, 16);
    area.removeFromTop (34);

    auto row = area.removeFromTop (28);
    voiceButton.setBounds (row.removeFromRight (130));
    row.removeFromRight (8);
    languageBox.setBounds (row.removeFromRight (150));
    row.removeFromRight (10);
    voiceLabel.setBounds (row);

    area.removeFromTop (10);
    row = area.removeFromTop (28);
    midiButton.setBounds (row.removeFromRight (130));
    row.removeFromRight (10);
    notesLabel.setBounds (row);

    area.removeFromTop (10);
    lyricsCaption.setBounds (area.removeFromTop (20));
    row = area.removeFromTop (28);
    lyricsButton.setBounds (row.removeFromRight (130));
    row.removeFromRight (8);
    lyricsEditor.setBounds (row);

    area.removeFromTop (12);
    statusLabel.setBounds (area);
}

bool LabelVocalEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && isMidiFile (files[0]);
}

void LabelVocalEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (! files.isEmpty())
        importMidi (juce::File (files[0]));
}

void LabelVocalEditor::timerCallback()
{
    // Rendering progresses on its own; the rest changes through onChange.
    const auto s = vocal.getRenderStatus();
    juce::String status;

    if (const auto problem = vocal.getVoiceProblem(); problem.isNotEmpty())
        status = problem;
    else if (vocal.getVoiceFolder() == juce::File())
        status = "Choose a UTAU voicebank or DiffSinger voice folder. Label never downloads voices.";
    else if (s.phrases == 0)
        status = "Import a MIDI file (or drop one here) for the notes, then press play in your DAW.";
    else
        status = s.isReady() ? juce::String ("Ready. Press play in your DAW.")
                             : "Rendering " + juce::String (s.rendered) + " of " + juce::String (s.phrases) + " phrases...";

    if (s.problem.isNotEmpty())
        status << "\n" << s.problem;
    if (! s.missing.isEmpty())
        status << "\nNo sound in this voice for: " << s.missing.joinIntoString (" ");
    if (importProblem.isNotEmpty())
        status << "\n" << importProblem;
    if (const auto newer = vocal.getNewerStateVersion(); newer > 0)
        status << "\nSaved by a newer Label Vocal (state version " << newer << "): what this one doesn't know is kept as it is.";

    statusLabel.setText (status, juce::dontSendNotification);
}

void LabelVocalEditor::refresh()
{
    const auto folder = vocal.getVoiceFolder();
    voiceLabel.setText (folder == juce::File() ? juce::String ("No voice chosen") : folder.getFileName(), juce::dontSendNotification);
    voiceLabel.setTooltip (folder.getFullPathName());
    languageBox.setSelectedId (vocal.getLanguage() == "en" ? 2 : 1, juce::dontSendNotification);

    const auto score = vocal.getScore();
    if (score.notes.empty())
    {
        notesLabel.setText ("No notes yet", juce::dontSendNotification);
    }
    else
    {
        const auto bars = (int) std::ceil (score.notes.back().end() / 4.0);
        juce::StringArray lyrics;
        for (const auto& n : score.notes)
        {
            lyrics.add (n.lyric.isEmpty() ? juce::String ("-") : n.lyric);
            if (lyrics.size() == 24)
                break;
        }

        notesLabel.setText (juce::String ((int) score.notes.size()) + " notes over " + juce::String (bars) + " bars (4/4): "
                                + lyrics.joinIntoString (" ") + (score.notes.size() > 24 ? " ..." : ""),
                            juce::dontSendNotification);
    }

    timerCallback();
}

void LabelVocalEditor::chooseVoice()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a voice folder", vocal.getVoiceFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto folder = fc.getResult(); folder != juce::File())
                                  vocal.setVoiceFolder (folder);
                          });
}

void LabelVocalEditor::chooseMidi()
{
    chooser = std::make_unique<juce::FileChooser> ("Import the notes of a MIDI file", juce::File(), "*.mid;*.midi");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto file = fc.getResult(); file.existsAsFile())
                                  importMidi (file);
                          });
}

void LabelVocalEditor::importMidi (const juce::File& file)
{
    importProblem = vocal.importMidiFile (file);
    refresh();
}

} // namespace label::plugin
