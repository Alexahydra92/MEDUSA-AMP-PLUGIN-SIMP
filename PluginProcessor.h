#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <array>

class MEDUSAAudioProcessor : public juce::AudioProcessor,
                             private juce::AsyncUpdater,
                             private juce::AudioProcessorValueTreeState::Listener
{
public:
    MEDUSAAudioProcessor();
    ~MEDUSAAudioProcessor() override;

    const juce::String getName() const override { return "MEDUSA"; }

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;

    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }

    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;

    // Loads a custom IR file into MIC A (selects the "Custom IR" entry).
    bool loadCabinetIR(const juce::File& file);

    // Text for the cabinet page (message thread only).
    juce::String getCabinetStatus() const { return cabinetStatus; }
    juce::File   getIRRoot() const { return irRoot; }

    // IR LIBRARY: every .wav found (recursively) under Resources/IR.
    // The folder name is the group, the file name is the entry.
    // Message thread only.
    struct IRItem
    {
        juce::String folder;   // e.g. "Mesa Triaxis" or "Fredman-Impulses / Set 2"
        juce::String name;     // file name without extension
        juce::String key;      // path relative to the IR root, '/' separated
        juce::File   file;
    };

    const std::vector<IRItem>& getIRLibrary() const { return irLibrary; }
    void rescanIRLibrary();
    void refreshResources();   // rescan + reload IRs after the folder changed

    // Selection of mic slot 0 (A) / 1 (B): a library key, or an absolute path
    // for a custom file. Stored in the plugin state.
    juce::String getMicSelection(int slot) const;
    void setMicSelection(int slot, const juce::String& key);

    float getInputPeak() const noexcept  { return inputPeak.load(); }
    float getOutputPeak() const noexcept { return outputPeak.load(); }

    // TUNER: the editor switches it on while the TUNER page is open.
    // The audio thread only feeds a lock-free FIFO; pitch detection runs in
    // the editor.
    void setTunerActive(bool active) noexcept { tunerActive.store(active); }
    bool isTunerActive() const noexcept       { return tunerActive.load(); }
    int  readTunerSamples(float* dest, int maxNum);

    // EFFECT ROUTING (RIG page): slot order of the pre-amp pedals (3) or the
    // post-cabinet effects (6). Stored in the plugin state like any parameter.
    void getRouteOrder(bool post, int* out) const;
    void setRouteOrder(bool post, const int* order);

    static juce::AudioProcessorValueTreeState::ParameterLayout
        createParameterLayout();

private:
    // The mic / IR parameters changed (any thread) -> reload IR files on the
    // message thread.
    void parameterChanged(const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { updateCabinetIRs(false); }
    void updateCabinetIRs(bool forceReload);
    void ensureDefaultSelection();

    std::vector<IRItem> irLibrary;   // message thread only
    juce::File irRoot;               // message thread only

    // PEDALS: sustain (before amp), delay + reverb (after cabinet)
    float sustainEnv = 0.0f;
    float sustainMix = 0.0f;

    juce::AudioBuffer<float> delayLine;
    int   delayWritePos = 0;
    float delayTimeSmooth = 0.0f;
    float delayMixOn = 0.0f;
    float delayLP[2] {};
    bool  delayNeedsClear = false;

    juce::Reverb reverb;
    juce::AudioBuffer<float> reverbBuffer;
    float reverbOnMix = 0.0f;
    float lastReverbSize = -1.0f;
    float lastReverbDamp = -1.0f;
    bool  reverbNeedsReset = false;

    // OVERDRIVE / FUZZ (before amp, mono)
    float odMix = 0.0f;
    float odPreLP = 0.0f;
    float odToneLP = 0.0f;
    float fuzzMix = 0.0f;
    float fuzzToneLP = 0.0f;
    float fuzzDCx = 0.0f;
    float fuzzDCy = 0.0f;

    // CHORUS (after cabinet, stereo)
    juce::AudioBuffer<float> chorusLine;
    int    chorusWritePos = 0;
    double chorusPhase = 0.0;
    float  chorusOnMix = 0.0f;
    bool   chorusNeedsClear = false;

    // WARM WIND (ambient air pad, after reverb)
    float  windEnv = 0.0f;
    float  windOnMix = 0.0f;
    float  windLow[2] {};
    float  windBand[2] {};
    float  windLP[2] {};
    float  windWarmLP[2] {};
    double windPhase = 0.0;
    juce::uint32 windSeed = 22222u;

    // GRAPHIC EQ (9 bands, after the cabinet, before the doubler)
    struct EqBand
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1[2] {}, z2[2] {};
        float gainDb = 1.0e9f;      // gain the coefficients were built for
    };

    EqBand eqBand[9];
    float eqOnMix = 0.0f;
    juce::AudioBuffer<float> eqDryBuffer;

    // Tuner feed
    juce::AbstractFifo tunerFifo { 16384 };
    std::array<float, 16384> tunerData {};
    std::atomic<bool> tunerActive { false };
    float tunerMuteMix = 1.0f;

    // Metering
    std::atomic<float> inputPeak  { 0.0f };
    std::atomic<float> outputPeak { 0.0f };

    // CABINET DSP
    // Two microphone slots, each with its own mono convolution.
    juce::dsp::Convolution micConv[2];
    juce::AudioBuffer<float> micBuffer[2];
    juce::AudioBuffer<float> cabinetDryBuffer;
    float micGain[2][2] {};          // [mic][left/right], ramped per block
    float micDryBypass = 0.0f;       // both mics off -> cabinet bypass
    std::atomic<bool> micReady[2] {};
    std::atomic<bool> cabinetIRLoaded { false };
    juce::String loadedIRKey[2];     // message thread only
    juce::String cabinetStatus;      // message thread only

    // DJENT PITCH SHIFTER DSP
    juce::AudioBuffer<float> pitchDelayBuffer;
    int pitchWritePosition = 0;
    double pitchPhase = 0.0;

    // DOUBLER DSP
    juce::AudioBuffer<float> doublerDelayBuffer;
    int doublerWritePosition = 0;
    double doublerPhase = 0.0;

    // AMP DSP STATE (per channel)
    float gateEnvelope[2] {};
    float gateGain[2] {};
    float previousInput[2] {};
    float previousHighPass[2] {};
    float toneState[2] {};

    // MEDUSA tone-shaping filter states
    float bassState[2] {};
    float midLowState[2] {};
    float midSweepState[2] {};
    float highState[2] {};

    // Cascaded gain stages + power amp (per channel)
    float ampHPx[2] {};        // interstage high-pass memory (input)
    float ampHPy[2] {};        // interstage high-pass memory (output)
    float ampLPState[2] {};    // interstage low-pass
    float thumpState[2] {};    // low-end weight filter
    float powerSag[2] {};      // power-amp sag envelope

    // INPUT / PREAMP switch crossfade (1 = section active, 0 = bypassed).
    // Ramped per sample so switching never clicks.
    float inputMix  = 1.0f;
    float preampMix = 1.0f;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MEDUSAAudioProcessor)
};
