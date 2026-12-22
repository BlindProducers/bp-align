#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "Timing.h"

struct View
{
    juce::StringArray clips;
    juce::String vocal, guide, error, progress, appliedGuide, completion;
    std::array<float, 700> reference{}, original{}, aligned{};
    double start{}, duration{};
    int strength = 90, range = 150;
    bool canAlign{}, canCopy{}, edited{}, aligning{};
};

class AlignProcessor final : public juce::AudioProcessor, public juce::AudioProcessorARAExtension
{
public:
    AlignProcessor();
    juce::AudioProcessorARAExtension* getARAClientExtensions() override { return this; }
    void prepareToPlay (double, int) override;
    void releaseResources() override { releaseResourcesForARA(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    const juce::String getName() const override { return JucePlugin_Name; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void updateTrackProperties (const TrackProperties&) override;
    View view (int choice) const;
    juce::String copyGuide (int choice);
    juce::String align (int choice, int strength, int range);
    void clear (int choice);
    void audition (bool original);
    std::atomic<double> seconds { -1 };
    std::atomic<int> strength { 90 }, range { 150 };
    bool auditioning = false;
    int revision() const;
private:
    juce::String trackName;
    juce::uint64 lastRequest{};
    std::vector<juce::ARAPlaybackRegion*> regions() const;
};
