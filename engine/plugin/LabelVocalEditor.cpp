#include "plugin/LabelVocalEditor.h"
#include "plugin/LabelVocalProcessor.h"

namespace label::plugin
{

namespace
{
    const juce::Colour background (0xff141417);
    const juce::Colour text (0xffe8e8ec);
    const juce::Colour dim (0xff8c8c96);
}

LabelVocalEditor::LabelVocalEditor (LabelVocalProcessor& p)
    : AudioProcessorEditor (p), vocal (p)
{
    for (auto* l : { &voiceLabel, &statusLabel })
    {
        l->setColour (juce::Label::textColourId, dim);
        l->setJustificationType (juce::Justification::topLeft);
        l->setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (*l);
    }

    voiceLabel.setColour (juce::Label::textColourId, text);
    chooseButton.onClick = [this] { chooseVoice(); };
    addAndMakeVisible (chooseButton);

    setSize (520, 200);
    timerCallback();
    startTimer (250);
}

LabelVocalEditor::~LabelVocalEditor() = default;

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
    chooseButton.setBounds (row.removeFromRight (130));
    row.removeFromRight (10);
    voiceLabel.setBounds (row);
    area.removeFromTop (10);
    statusLabel.setBounds (area);
}

void LabelVocalEditor::timerCallback()
{
    const auto folder = vocal.getVoiceFolder();
    voiceLabel.setText (folder == juce::File() ? juce::String ("No voice chosen") : folder.getFileName(), juce::dontSendNotification);
    voiceLabel.setTooltip (folder.getFullPathName());

    juce::String status;
    if (const auto problem = vocal.getVoiceProblem(); problem.isNotEmpty())
    {
        status = problem;
    }
    else if (folder == juce::File())
    {
        status = "Choose a UTAU voicebank or DiffSinger voice folder. Label never downloads voices.";
    }
    else
    {
        const auto s = vocal.getRenderStatus();
        status = juce::String::fromUTF8 ("Test phrase: \xe3\x81\x95 \xe3\x81\x8f \xe3\x82\x89 on the first three beats. Press play in your DAW.\n");
        status << (s.isReady() ? juce::String ("Ready.") : "Rendering " + juce::String (s.rendered) + " of " + juce::String (s.phrases) + "...");
        if (s.problem.isNotEmpty())
            status << "\n" << s.problem;
        if (! s.missing.isEmpty())
            status << "\nNo sound in this voice for: " << s.missing.joinIntoString (" ");
    }

    statusLabel.setText (status, juce::dontSendNotification);
}

void LabelVocalEditor::chooseVoice()
{
    chooser = std::make_unique<juce::FileChooser> ("Choose a voice folder", vocal.getVoiceFolder());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto folder = fc.getResult(); folder != juce::File())
                                  vocal.setVoiceFolder (folder);
                              timerCallback();
                          });
}

} // namespace label::plugin
