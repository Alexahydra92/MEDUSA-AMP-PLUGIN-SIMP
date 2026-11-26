#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "MedusaPaths.h"

//==============================================================================
// IR library: every .wav under  Resources/IR  (any depth) is listed.
//   folder name = group in the list, file name = entry.
//==============================================================================
namespace
{
    const char* const micListenerIds[] = { "micAOn", "micBOn" };
    const char* const micSelectionProps[2] = { "micAIR", "micBIR" };

    // Looks for the IR folder (first one that holds at least one .wav).
    juce::File findIRFolder()
    {
        juce::Array<juce::File> candidates;

        // 1) folder chosen by the user (SET RESOURCES FOLDER button)
        for (const auto& base : MedusaPaths::savedBases())
        {
            candidates.add(base.getChildFile("IR"));
            candidates.add(base.getChildFile("Resources/IR"));
        }

        if (MedusaPaths::getSavedRoot() != juce::File())
            candidates.add(MedusaPaths::getSavedRoot());   // the IR folder itself

        candidates.add(juce::File("D:/MEDUSA/Resources/IR"));   // development path

        auto dir = juce::File::getSpecialLocation(
                       juce::File::currentExecutableFile).getParentDirectory();

        for (int i = 0; i < 7; ++i)               // app folder and its parents
        {
            candidates.add(dir.getChildFile("Resources/IR"));
            candidates.add(dir.getChildFile("IR"));
            candidates.add(dir.getChildFile("MEDUSA/Resources/IR"));
            dir = dir.getParentDirectory();
        }

        for (auto loc : { juce::File::userDocumentsDirectory,
                          juce::File::commonApplicationDataDirectory })
        {
            const auto base = juce::File::getSpecialLocation(loc);
            candidates.add(base.getChildFile("MEDUSA/Resources/IR"));
            candidates.add(base.getChildFile("MEDUSA/IR"));
        }

        for (const auto& f : candidates)
        {
            if (! f.isDirectory())
                continue;

            if (f.getNumberOfChildFiles(juce::File::findFiles, "*.wav") > 0
                || f.getNumberOfChildFiles(juce::File::findDirectories) > 0)
                return f;
        }

        return {};
    }
}

// Reads a cabinet IR and cleans it before it goes into the convolution:
//  - first channel only, max 0.5 s (long noisy tails turn into hiss)
//  - DC offset removed (DC x a high-gain amp = thump / rumble)
//  - smooth fade-out at the end (no abrupt cut)
namespace
{
    bool readCleanIR(const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));

        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
            return false;

        sampleRate = reader->sampleRate;

        const int len = (int) juce::jmin<juce::int64>(reader->lengthInSamples,
                                                      (juce::int64) (sampleRate * 0.5));

        if (len < 16)
            return false;

        juce::AudioBuffer<float> tmp((int) reader->numChannels, len);

        if (! reader->read(&tmp, 0, len, 0, true, true))
            return false;

        out.setSize(1, len);
        out.copyFrom(0, 0, tmp, 0, 0, len);

        auto* d = out.getWritePointer(0);

        double mean = 0.0;
        for (int i = 0; i < len; ++i)
            mean += d[i];
        mean /= (double) len;

        for (int i = 0; i < len; ++i)
            d[i] -= (float) mean;

        const int fade = juce::jmin(len / 4, (int) (sampleRate * 0.1));

        for (int i = 0; i < fade; ++i)
        {
            const float t = (float) i / (float) fade;           // 0 -> 1
            d[len - 1 - i] *= t * t * (3.0f - 2.0f * t);        // smooth step
        }

        return true;
    }
}

void MEDUSAAudioProcessor::rescanIRLibrary()
{
    irLibrary.clear();
    irRoot = findIRFolder();

    if (! irRoot.isDirectory())
        return;

    juce::Array<juce::File> files;
    irRoot.findChildFiles(files, juce::File::findFiles, true, "*.wav");

    for (const auto& f : files)
    {
        IRItem item;
        item.file = f;
        item.name = f.getFileNameWithoutExtension();
        item.key  = f.getRelativePathFrom(irRoot).replaceCharacter('\\', '/');

        const auto parent = f.getParentDirectory();

        if (parent == irRoot)
            item.folder = "(IR ROOT)";
        else
            item.folder = parent.getRelativePathFrom(irRoot).replace("\\", " / ")
                                                           .replace("/", " / ");

        irLibrary.push_back(std::move(item));
    }

    std::sort(irLibrary.begin(), irLibrary.end(),
              [](const IRItem& a, const IRItem& b)
              {
                  const int c = a.folder.compareNatural(b.folder, false);
                  if (c != 0) return c < 0;
                  return a.name.compareNatural(b.name, false) < 0;
              });
}

juce::String MEDUSAAudioProcessor::getMicSelection(int slot) const
{
    return parameters.state.getProperty(micSelectionProps[juce::jlimit(0, 1, slot)]).toString();
}

void MEDUSAAudioProcessor::setMicSelection(int slot, const juce::String& key)
{
    parameters.state.setProperty(micSelectionProps[juce::jlimit(0, 1, slot)], key, nullptr);
    updateCabinetIRs(false);
}

// First start: slot A gets the first IR of the library so it works right away.
void MEDUSAAudioProcessor::ensureDefaultSelection()
{
    if (irLibrary.empty() || getMicSelection(0).isNotEmpty())
        return;

    parameters.state.setProperty(micSelectionProps[0], irLibrary.front().key, nullptr);
}

//==============================================================================
// Construction / parameters
//==============================================================================
MEDUSAAudioProcessor::MEDUSAAudioProcessor()
    : AudioProcessor(
        BusesProperties()
            .withInput("Input", juce::AudioChannelSet::stereo(), true)
            .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "MEDUSA_PARAMETERS",
                 createParameterLayout())
{
    for (auto* id : micListenerIds)
        parameters.addParameterListener(id, this);

    rescanIRLibrary();
    triggerAsyncUpdate();   // loads the default IRs on the message thread
}

MEDUSAAudioProcessor::~MEDUSAAudioProcessor()
{
    cancelPendingUpdate();

    for (auto* id : micListenerIds)
        parameters.removeParameterListener(id, this);
}

namespace
{
    // User routing of the effect chain: which module sits in which slot.
    //   pre-amp   : 0 SUSTAIN, 1 OVERDRIVE, 2 FUZZ
    //   post-cab  : 0 GRAPHIC EQ, 1 DOUBLER, 2 CHORUS, 3 DELAY, 4 REVERB, 5 WARM WIND
    const char* const kRoutePreIds[3]  = { "routePre1", "routePre2", "routePre3" };
    const char* const kRoutePostIds[6] = { "routePost1", "routePost2", "routePost3",
                                           "routePost4", "routePost5", "routePost6" };

    // Reads a slot order; anything that is not a valid permutation falls back to 0,1,2...
    void readRoute(const juce::AudioProcessorValueTreeState& apvts,
                   const char* const* ids, int n, int* out)
    {
        bool seen[8] {};
        bool ok = true;

        for (int i = 0; i < n; ++i)
        {
            const int v = juce::roundToInt(apvts.getRawParameterValue(ids[i])->load());
            out[i] = v;

            if (v < 0 || v >= n)  ok = false;
            else if (seen[v])     ok = false;
            else                  seen[v] = true;
        }

        if (! ok)
            for (int i = 0; i < n; ++i)
                out[i] = i;
    }

    // AMP MODELS: each one is a different voicing of the same preamp / power amp.
    struct AmpVoicing
    {
        float preHP;                    // tight high-pass before the gain stages (Hz)
        float stage1, stage2Base, stage2Mul;
        float bias;                     // first-stage asymmetry (even harmonics)
        float interHP, interLP;         // filters between the stages (Hz)
        float satBase, satFuzz;         // saturated / dry blend
        float boostMul;
        float bassHz, midLowHz, highHz; // tone-stack corner frequencies
        float toneMin, toneRange;       // TONE knob cutoff range (Hz)
        float thumpHz, thumpBase, thumpDepth;
        float sagRelease, sagK;         // power-amp sag
        float powerDrive, outTrim;
        float levelTrim;                // keeps the models at a similar loudness
    };

    const AmpVoicing kAmpVoicings[8] = {
        // preHP st1   st2B  st2M  bias  iHP  iLP     sat   sF    boost bass mid  high  tMin  tRng  thHz thB  thD  sagR  sagK pDrv  trim  lvl
        {  80, .22f, 1.0f, .05f, .02f,  70, 12000, .30f, .10f, 1.2f, 120, 250, 5200, 4500, 9000,  85, .30f, .30f, .08f, .25f, 1.0f, .90f, 1.10f }, // LAB CLEAN
        { 100, .50f, 1.4f, .10f, .14f,  90,  6000, .80f, .20f, 2.5f, 180, 320, 3800, 2200, 5000, 100, .25f, .45f, .12f, .60f, 1.3f, .85f, 1.00f }, // BRIT CRUNCH
        {  90, .38f, 1.1f, .08f, .16f,  80,  4800, .65f, .25f, 1.8f, 150, 280, 3500, 1800, 4000, 100, .35f, .40f, .18f, .90f, 1.2f, .85f, 1.05f }, // BLUES COMBO
        { 105, .78f, 2.2f, .12f, .10f, 100,  6800, .90f, .10f, 3.2f, 170, 350, 4000, 2600, 5800,  95, .25f, .50f, .14f, .50f, 1.4f, .85f, 1.00f }, // CALI LEAD
        { 110, .70f, 2.0f, .12f, .10f,  95,  6500, .85f, .15f, 3.5f, 160, 250, 4200, 2500, 6000,  95, .25f, .50f, .12f, .50f, 1.4f, .85f, 1.00f }, // MODERN HG
        { 150, .90f, 2.8f, .12f, .04f, 130,  7500, .90f, .10f, 3.8f, 150, 250, 4800, 2800, 6200,  85, .25f, .55f, .09f, .35f, 1.4f, .85f, 1.00f }, // DJENT TIGHT
        {  60, .80f, 2.2f, .10f, .22f,  65,  3800, .92f, .08f, 3.0f, 110, 220, 3200, 1800, 3800,  70, .50f, .70f, .20f, 1.30f, 1.5f, .80f, 1.05f }, // DOOM STACK
        { 125, .75f, 2.2f, .12f, .08f, 110,  8000, .88f, .12f, 3.5f, 190, 300, 4800, 3200, 6500, 100, .20f, .40f, .10f, .40f, 1.4f, .85f, 1.00f }, // METAL BITE
    };
}

void MEDUSAAudioProcessor::getRouteOrder(bool post, int* out) const
{
    readRoute(parameters, post ? kRoutePostIds : kRoutePreIds, post ? 6 : 3, out);
}

void MEDUSAAudioProcessor::setRouteOrder(bool post, const int* order)
{
    const char* const* ids = post ? kRoutePostIds : kRoutePreIds;
    const int n = post ? 6 : 3;

    for (int i = 0; i < n; ++i)
        if (auto* p = parameters.getParameter(ids[i]))
            p->setValueNotifyingHost(p->convertTo0to1((float) order[i]));
}

juce::AudioProcessorValueTreeState::ParameterLayout
MEDUSAAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout](const char* id, const char* name,
                              float minValue, float maxValue,
                              float step, float defaultValue)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float>(minValue, maxValue, step),
            defaultValue));
    };

    auto addBool = [&layout](const char* id, const char* name,
                             bool defaultValue)
    {
        layout.add(std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { id, 1 }, name, defaultValue));
    };

    auto addInt = [&layout](const char* id, const char* name, int minValue, int maxValue, int defaultValue)
    {
        layout.add(std::make_unique<juce::AudioParameterInt>(
            juce::ParameterID { id, 1 }, name, minValue, maxValue, defaultValue));
    };

    auto addChoice = [&layout](const char* id, const char* name,
                               const juce::StringArray& choices, int defaultIndex)
    {
        layout.add(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { id, 1 }, name, choices, defaultIndex));
    };

    // Input / output
    addFloat("inputLevel",  "Input Level",  -24.0f, 12.0f, 0.1f, 0.0f);
    addFloat("outputLevel", "Output Level", -24.0f,  6.0f, 0.1f, 0.0f);
    addBool ("inputOn",     "Input On",     true);
    addBool ("preampOn",    "Preamp On",    true);

    // Which hardware input feeds the amp (stereo sound cards / stereo tracks)
    addChoice("inputSource", "Input Source",
              juce::StringArray { "MONO L", "MONO R", "L + R" }, 0);

    // Amp model (character) and effect routing
    addChoice("ampModel", "Amp Model",
              juce::StringArray { "LAB CLEAN", "BRIT CRUNCH", "BLUES COMBO", "CALI LEAD",
                                  "MODERN HG", "DJENT TIGHT", "DOOM STACK", "METAL BITE" }, 4);

    for (int i = 0; i < 3; ++i)
        addInt(kRoutePreIds[i], ("Route Pre " + juce::String(i + 1)).toRawUTF8(), 0, 2, i);

    for (int i = 0; i < 6; ++i)
        addInt(kRoutePostIds[i], ("Route Post " + juce::String(i + 1)).toRawUTF8(), 0, 5, i);

    // Tuner
    addFloat("tunerRef",  "Tuner Reference", 420.0f, 460.0f, 0.1f, 440.0f);
    addBool ("tunerMute", "Tuner Mute",      true);

    // Pedals (all off by default)
    addBool ("sustainOn",     "Sustain On",       false);
    addFloat("sustainAmount", "Sustain Amount",   0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("sustainLevel",  "Sustain Level",  -12.0f,   12.0f, 0.1f,  0.0f);

    addBool ("delayOn",       "Delay On",         false);
    addFloat("delayTime",     "Delay Time",      20.0f, 1000.0f, 1.0f, 380.0f);
    addFloat("delayFeedback", "Delay Feedback",   0.0f,    0.9f, 0.01f, 0.35f);
    addFloat("delayMix",      "Delay Mix",        0.0f,    1.0f, 0.01f, 0.3f);
    addFloat("delayTone",     "Delay Tone",       0.0f,    1.0f, 0.01f, 0.6f);

    addBool ("reverbOn",      "Reverb On",        false);
    addFloat("reverbSize",    "Reverb Size",      0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("reverbDamp",    "Reverb Damping",   0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("reverbMix",     "Reverb Mix",       0.0f,    1.0f, 0.01f, 0.25f);

    addBool ("overdriveOn",   "Overdrive On",     false);
    addFloat("odDrive",       "Overdrive Drive",  0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("odTone",        "Overdrive Tone",   0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("odLevel",       "Overdrive Level", -12.0f,  12.0f, 0.1f,  0.0f);

    addBool ("fuzzOn",        "Fuzz On",          false);
    addFloat("fuzzAmount",    "Fuzz Amount",      0.0f,    1.0f, 0.01f, 0.6f);
    addFloat("fuzzTone",      "Fuzz Tone",        0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("fuzzLevel",     "Fuzz Level",     -18.0f,    6.0f, 0.1f, -6.0f);

    addBool ("chorusOn",      "Chorus On",        false);
    addFloat("chorusRate",    "Chorus Rate",      0.1f,    5.0f, 0.01f, 0.8f);
    addFloat("chorusDepth",   "Chorus Depth",     0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("chorusMix",     "Chorus Mix",       0.0f,    1.0f, 0.01f, 0.5f);

    addBool ("windOn",        "Warm Wind On",     false);
    addFloat("windAmount",    "Warm Wind Amount", 0.0f,    1.0f, 0.01f, 0.4f);
    addFloat("windWarmth",    "Warm Wind Warmth", 0.0f,    1.0f, 0.01f, 0.5f);
    addFloat("windMotion",    "Warm Wind Motion", 0.0f,    1.0f, 0.01f, 0.3f);

    // Amp
    addFloat("gain",   "Gain",        0.0f, 10.0f, 0.01f, 1.0f);
    addFloat("master", "Master",      0.0f,  1.5f, 0.01f, 1.0f);

    // MEDUSA main tone controls
    addFloat("fuzziness", "Fuzziness",   0.0f,   1.0f, 0.01f, 0.45f);
    addFloat("bass",      "Bass",      -12.0f,  12.0f, 0.1f,  0.0f);
    addFloat("mid",       "Mid",       -12.0f,  12.0f, 0.1f,  0.0f);
    addFloat("treble",    "Treble",    -12.0f,  12.0f, 0.1f,  0.0f);
    addFloat("sweep",     "Sweep",     250.0f, 2500.0f, 1.0f, 900.0f);
    addFloat("depth",     "Depth",       0.0f,   1.0f, 0.01f, 0.5f);
    addFloat("presence",  "Presence",  -12.0f,  12.0f, 0.1f,  0.0f);

    addFloat("gate",  "Noise Gate",  -80.0f, -20.0f, 0.1f, -55.0f);
    addFloat("boost", "Tight Boost",   0.0f,   1.0f, 0.01f, 0.65f);
    addFloat("drive", "Amp Drive",     1.0f,  12.0f, 0.01f, 5.0f);
    addFloat("tone",  "Amp Tone",      0.0f,   1.0f, 0.01f, 0.55f);

    // Cabinet
    addFloat("cabinetMix", "Cabinet Mix", 0.0f, 1.0f, 0.01f, 1.0f);

    // Graphic EQ (after the cabinet): 65 Hz ... 16 kHz, +/- 12 dB
    addBool ("eqOn", "EQ On", false);
    addFloat("eqBand1", "EQ 65 Hz",   -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand2", "EQ 125 Hz",  -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand3", "EQ 250 Hz",  -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand4", "EQ 500 Hz",  -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand5", "EQ 1 kHz",   -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand6", "EQ 2 kHz",   -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand7", "EQ 4 kHz",   -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand8", "EQ 8 kHz",   -12.0f, 12.0f, 0.1f, 0.0f);
    addFloat("eqBand9", "EQ 16 kHz",  -12.0f, 12.0f, 0.1f, 0.0f);

    // Cabinet microphones (two slots, each with its own IR from the library)
    addFloat ("micALevel", "Mic A Level",  -24.0f, 12.0f, 0.1f, 0.0f);
    addFloat ("micAPan",   "Mic A Pan",     -1.0f,  1.0f, 0.01f, 0.0f);
    addBool  ("micAOn",    "Mic A On",      true);
    addBool  ("micAPhase", "Mic A Phase",   false);

    addFloat ("micBLevel", "Mic B Level",  -24.0f, 12.0f, 0.1f, 0.0f);
    addFloat ("micBPan",   "Mic B Pan",     -1.0f,  1.0f, 0.01f, 0.0f);
    addBool  ("micBOn",    "Mic B On",      false);
    addBool  ("micBPhase", "Mic B Phase",   false);


    // MEDUSA djent pitch shift
    addFloat("tuning", "Pitch Shift", -12.0f, 12.0f, 0.01f, 0.0f);

    // MEDUSA doubler
    addBool ("doublerOn",       "Doubler On",              false);
    addFloat("doublerMix",      "Doubler Mix",       0.0f,  1.0f, 0.01f, 0.25f);
    addFloat("doublerWidth",    "Doubler Width",     0.0f,  2.0f, 0.01f, 1.0f);
    addFloat("doublerDelay",    "Doubler Delay",     8.0f, 35.0f, 0.1f, 18.0f);
    addFloat("doublerOffset",   "Doubler L/R Offset", 0.0f, 15.0f, 0.1f, 5.0f);
    addFloat("doublerDetune",   "Doubler Modulation", 0.0f, 20.0f, 0.1f, 7.0f);
    addFloat("doublerBalance",  "Doubler Balance",  -1.0f,  1.0f, 0.01f, 0.0f);
    addBool ("doublerMonoSafe", "Doubler Mono Compatible", true);

    return layout;
}

//==============================================================================
// Playback lifecycle
//==============================================================================
void MEDUSAAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;

    juce::dsp::ProcessSpec spec {
        currentSampleRate,
        static_cast<juce::uint32>(samplesPerBlock),
        static_cast<juce::uint32>(getTotalNumOutputChannels())
    };

    // Cabinet: two mono convolutions (mic A / mic B), stereo is made later
    auto monoSpec = spec;
    monoSpec.numChannels = 1;

    for (auto& c : micConv)
        c.prepare(monoSpec);

    cabinetDryBuffer.setSize(1, samplesPerBlock);

    for (auto& b : micBuffer)
        b.setSize(1, samplesPerBlock);

    for (auto& g : micGain)
        g[0] = g[1] = 0.0f;

    micDryBypass = 0.0f;

    // Graphic EQ
    for (auto& band : eqBand)
    {
        band = EqBand();
    }

    eqDryBuffer.setSize(2, samplesPerBlock);
    eqDryBuffer.clear();
    eqOnMix = parameters.getRawParameterValue("eqOn")->load() > 0.5f ? 1.0f : 0.0f;

    // Djent pitch shifter buffer
    const int pitchBufferSize = static_cast<int>(currentSampleRate * 0.12) + 8;
    pitchDelayBuffer.setSize(2, pitchBufferSize);
    pitchDelayBuffer.clear();
    pitchWritePosition = 0;
    pitchPhase = 0.0;

    // Doubler delay buffer
    const int doublerBufferSize = static_cast<int>(currentSampleRate * 0.10) + 8;
    doublerDelayBuffer.setSize(2, doublerBufferSize);
    doublerDelayBuffer.clear();
    doublerWritePosition = 0;
    doublerPhase = 0.0;

    tunerFifo.reset();
    tunerMuteMix = 1.0f;

    // Pedals
    sustainEnv = 0.0f;
    sustainMix = parameters.getRawParameterValue("sustainOn")->load() > 0.5f ? 1.0f : 0.0f;

    delayLine.setSize(2, static_cast<int>(currentSampleRate * 1.2) + 8);
    delayLine.clear();
    delayWritePos = 0;
    delayTimeSmooth = parameters.getRawParameterValue("delayTime")->load()
                    * 0.001f * static_cast<float>(currentSampleRate);
    delayMixOn = parameters.getRawParameterValue("delayOn")->load() > 0.5f ? 1.0f : 0.0f;
    delayLP[0] = delayLP[1] = 0.0f;
    delayNeedsClear = false;

    reverb.setSampleRate(currentSampleRate);
    reverb.reset();
    reverbBuffer.setSize(2, samplesPerBlock);
    reverbBuffer.clear();
    reverbOnMix = parameters.getRawParameterValue("reverbOn")->load() > 0.5f ? 1.0f : 0.0f;
    lastReverbSize = lastReverbDamp = -1.0f;
    reverbNeedsReset = false;

    // Overdrive / fuzz
    odMix = parameters.getRawParameterValue("overdriveOn")->load() > 0.5f ? 1.0f : 0.0f;
    fuzzMix = parameters.getRawParameterValue("fuzzOn")->load() > 0.5f ? 1.0f : 0.0f;
    odPreLP = odToneLP = fuzzToneLP = fuzzDCx = fuzzDCy = 0.0f;

    // Chorus
    chorusLine.setSize(2, static_cast<int>(currentSampleRate * 0.06) + 8);
    chorusLine.clear();
    chorusWritePos = 0;
    chorusPhase = 0.0;
    chorusOnMix = parameters.getRawParameterValue("chorusOn")->load() > 0.5f ? 1.0f : 0.0f;
    chorusNeedsClear = false;

    // Warm wind
    windEnv = 0.0f;
    windOnMix = parameters.getRawParameterValue("windOn")->load() > 0.5f ? 1.0f : 0.0f;
    windPhase = 0.0;

    for (int c = 0; c < 2; ++c)
        windLow[c] = windBand[c] = windLP[c] = windWarmLP[c] = 0.0f;

    // Amp state
    juce::FloatVectorOperations::clear(gateEnvelope, 2);
    juce::FloatVectorOperations::clear(gateGain, 2);
    juce::FloatVectorOperations::clear(previousInput, 2);
    juce::FloatVectorOperations::clear(previousHighPass, 2);
    juce::FloatVectorOperations::clear(toneState, 2);
    juce::FloatVectorOperations::clear(ampHPx, 2);
    juce::FloatVectorOperations::clear(ampHPy, 2);
    juce::FloatVectorOperations::clear(ampLPState, 2);
    juce::FloatVectorOperations::clear(thumpState, 2);
    juce::FloatVectorOperations::clear(powerSag, 2);
    juce::FloatVectorOperations::clear(bassState, 2);
    juce::FloatVectorOperations::clear(midLowState, 2);
    juce::FloatVectorOperations::clear(midSweepState, 2);
    juce::FloatVectorOperations::clear(highState, 2);

    // Start the switch crossfades exactly at the current switch positions.
    inputMix  = parameters.getRawParameterValue("inputOn")->load()  > 0.5f ? 1.0f : 0.0f;
    preampMix = parameters.getRawParameterValue("preampOn")->load() > 0.5f ? 1.0f : 0.0f;
}

void MEDUSAAudioProcessor::releaseResources()
{
}

bool MEDUSAAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto input  = layouts.getMainInputChannelSet();
    const auto output = layouts.getMainOutputChannelSet();

    const bool inputOk  = input  == juce::AudioChannelSet::mono()
                       || input  == juce::AudioChannelSet::stereo();
    const bool outputOk = output == juce::AudioChannelSet::mono()
                       || output == juce::AudioChannelSet::stereo();

    if (! inputOk || ! outputOk)
        return false;

    // mono in -> mono or stereo out, stereo in -> stereo out
    return ! (input == juce::AudioChannelSet::stereo()
              && output == juce::AudioChannelSet::mono());
}

//==============================================================================
// Audio processing
//==============================================================================
void MEDUSAAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                        juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused(midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int hardwareInputs = getTotalNumInputChannels();
    const int outputChannels = getTotalNumOutputChannels();
    const int numSamples     = buffer.getNumSamples();

    // ---------------------------------------------------------------- MONO CORE
    // Everything from the input to the end of the amp runs on ONE channel
    // (channel 0), whatever the sound card or host delivers: a mono mic, a
    // guitar on input 1 only, on input 2 only, or a stereo pair. Stereo is
    // created only in the CABINET stage (mic A / mic B with pan).
    if (hardwareInputs <= 0)
    {
        buffer.clear(0, 0, numSamples);
    }
    else if (hardwareInputs >= 2)
    {
        float* l = buffer.getWritePointer(0);
        const float* r = buffer.getReadPointer(1);

        // INPUT SOURCE: 0 = MONO L, 1 = MONO R, 2 = L + R
        const int source = juce::roundToInt(
            parameters.getRawParameterValue("inputSource")->load());

        if (source == 1)
        {
            juce::FloatVectorOperations::copy(l, r, numSamples);
        }
        else if (source == 2)
        {
            for (int i = 0; i < numSamples; ++i)
                l[i] = 0.5f * (l[i] + r[i]);
        }
        // source 0: channel 0 (left) is already the amp input
    }

    const int inputChannels = 1;   // amp channels (mono core)

    const float sampleRate = static_cast<float>(currentSampleRate);

    //--------------------------------------------------------------------------
    // 0b. TUNER FEED (clean input signal, before pitch shifter and amp)
    //--------------------------------------------------------------------------
    if (tunerActive.load() && inputChannels > 0)
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        tunerFifo.prepareToWrite(numSamples, start1, size1, start2, size2);

        auto monoAt = [&](int i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < inputChannels; ++ch)
                v += buffer.getSample(ch, i);
            return v / (float) inputChannels;
        };

        for (int i = 0; i < size1; ++i)
            tunerData[(size_t) (start1 + i)] = monoAt(i);

        for (int i = 0; i < size2; ++i)
            tunerData[(size_t) (start2 + i)] = monoAt(size1 + i);

        tunerFifo.finishedWrite(size1 + size2);
    }

    //--------------------------------------------------------------------------
    // 1. DJENT PITCH SHIFTER
    //    Stereo-synchronised dual-head granular shifter
    //--------------------------------------------------------------------------
    const float tuningSemitones =
        parameters.getRawParameterValue("tuning")->load();

    if (std::abs(tuningSemitones) > 0.001f && pitchDelayBuffer.getNumSamples() > 0)
    {
        const float pitchRatio = std::pow(2.0f, tuningSemitones / 12.0f);
        const int delaySize = pitchDelayBuffer.getNumSamples();
        const float windowSize = sampleRate * 0.045f;
        const float phaseIncrement = (1.0f - pitchRatio) / windowSize;

        for (int i = 0; i < numSamples; ++i)
        {
            // Write every channel at the same sample position.
            for (int ch = 0; ch < inputChannels; ++ch)
            {
                const int dc = juce::jmin(ch, 1);
                pitchDelayBuffer.setSample(dc, pitchWritePosition,
                                           buffer.getSample(ch, i));
            }

            const float phaseA = static_cast<float>(pitchPhase);
            const float phaseB = phaseA < 0.5f ? phaseA + 0.5f : phaseA - 0.5f;

            const float fadeA = std::sin(juce::MathConstants<float>::pi * phaseA);
            const float fadeB = std::sin(juce::MathConstants<float>::pi * phaseB);

            const float weightA = fadeA * fadeA;
            const float weightB = fadeB * fadeB;
            const float weightSum = juce::jmax(0.0001f, weightA + weightB);

            for (int ch = 0; ch < inputChannels; ++ch)
            {
                const int dc = juce::jmin(ch, 1);

                auto readHead = [&](float phase) -> float
                {
                    const float delay = 4.0f + phase * windowSize;

                    float readPosition =
                        static_cast<float>(pitchWritePosition) - delay;

                    readPosition = std::fmod(readPosition,
                                             static_cast<float>(delaySize));

                    if (readPosition < 0.0f)
                        readPosition += static_cast<float>(delaySize);

                    const int indexA = static_cast<int>(readPosition);
                    const int indexB = (indexA + 1) % delaySize;
                    const float fraction = readPosition - static_cast<float>(indexA);

                    const float a = pitchDelayBuffer.getSample(dc, indexA);
                    const float b = pitchDelayBuffer.getSample(dc, indexB);

                    return a + (b - a) * fraction;
                };

                const float shifted =
                    (readHead(phaseA) * weightA + readHead(phaseB) * weightB)
                    / weightSum;

                buffer.setSample(ch, i, shifted);
            }

            pitchPhase += phaseIncrement;

            while (pitchPhase >= 1.0)
                pitchPhase -= 1.0;

            while (pitchPhase < 0.0)
                pitchPhase += 1.0;

            if (++pitchWritePosition >= delaySize)
                pitchWritePosition = 0;
        }
    }

    //--------------------------------------------------------------------------
    // 2. AMP PARAMETERS (read once per block)
    //--------------------------------------------------------------------------
    auto param = [this](const char* id)
    {
        return parameters.getRawParameterValue(id)->load();
    };

    const float inputLevel  = juce::Decibels::decibelsToGain(param("inputLevel"));
    const float outputLevel = juce::Decibels::decibelsToGain(param("outputLevel"));

    const bool inputEnabled  = param("inputOn")  > 0.5f;
    const bool preampEnabled = param("preampOn") > 0.5f;

    const float gain      = param("gain");
    const float master    = param("master");
    const float boost     = param("boost");
    const float drive     = param("drive");
    const float tone      = param("tone");
    const float fuzziness = param("fuzziness");
    const float sweepHz   = param("sweep");
    const float depth     = param("depth");

    const float bassGain     = juce::Decibels::decibelsToGain(param("bass"));
    const float midGain      = juce::Decibels::decibelsToGain(param("mid"));
    const float trebleGain   = juce::Decibels::decibelsToGain(param("treble"));
    const float presenceGain = juce::Decibels::decibelsToGain(param("presence"));

    const float gateThreshold = juce::Decibels::decibelsToGain(param("gate"));

    // Noise gate envelope follower + gain smoothing
    const float gateAttack       = std::exp(-1.0f / (sampleRate * 0.002f));
    const float gateRelease      = std::exp(-1.0f / (sampleRate * 0.080f));
    const float gateOpenAttack   = std::exp(-1.0f / (sampleRate * 0.005f));
    const float gateCloseRelease = std::exp(-1.0f / (sampleRate * 0.100f));

    // AMP MODEL (character): every constant below comes from the chosen voicing
    const int ampModelIndex = juce::jlimit(0, 7, juce::roundToInt(param("ampModel")));
    const AmpVoicing& V = kAmpVoicings[ampModelIndex];

    // Tight boost high-pass
    const float highPassCoeff = std::exp(
        -juce::MathConstants<float>::twoPi * V.preHP / sampleRate);

    // Amp voicing
    const float boostAmount   = 1.0f + boost * V.boostMul;
    const float ampDrive      = drive * (0.8f + gain * 0.35f) * (1.0f + fuzziness * 0.65f);
    const float saturationMix = juce::jlimit(0.0f, 1.0f, V.satBase + fuzziness * V.satFuzz);

    // Cascaded gain stages: tight interstage filtering keeps the low end clear
    // and the top end free of fizz; the power stage adds weight, sag and punch.
    const float stage1Gain   = ampDrive * V.stage1;
    const float stage2Gain   = V.stage2Base + ampDrive * V.stage2Mul;
    const float biasOffset   = std::tanh(V.bias);          // asymmetric first stage
    const float stageHPCoeff = std::exp(-juce::MathConstants<float>::twoPi * V.interHP / sampleRate);
    const float stageLPCoeff = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * V.interLP / sampleRate);
    const float thumpCoeff   = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * V.thumpHz / sampleRate);
    const float thumpAmount  = V.thumpBase + depth * V.thumpDepth;   // DEPTH knob = low-end weight
    const float sagAttack    = 1.0f - std::exp(-1.0f / (sampleRate * 0.005f));
    const float sagRelease   = 1.0f - std::exp(-1.0f / (sampleRate * V.sagRelease));

    // Tone filter
    const float toneCutoff = V.toneMin + tone * V.toneRange;
    const float toneCoeff  = 1.0f - std::exp(
        -juce::MathConstants<float>::twoPi * toneCutoff / sampleRate);

    // 3-band EQ filters
    auto onePole = [sampleRate](float cutoffHz)
    {
        return 1.0f - std::exp(
            -juce::MathConstants<float>::twoPi * cutoffHz / sampleRate);
    };

    const float bassCoeff     = onePole(V.bassHz);
    const float midLowCoeff   = onePole(V.midLowHz);
    const float midSweepCoeff = onePole(sweepHz);
    const float highCoeff     = onePole(V.highHz);

    // INPUT / PREAMP switch crossfade (about 20 ms, click-free)
    const float rampStep      = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
    const float inputTarget   = inputEnabled  ? 1.0f : 0.0f;
    const float preampTarget  = preampEnabled ? 1.0f : 0.0f;

    const float startInputMix  = inputMix;
    const float startPreampMix = preampMix;
    float endInputMix  = startInputMix;
    float endPreampMix = startPreampMix;

    float blockInputPeak = 0.0f;

    //--------------------------------------------------------------------------
    // 1b. SUSTAIN PEDAL (compressor / sustainer, in front of the amp)
    //     Squashes the loud attack and lifts the decaying note, so notes ring
    //     longer. AMOUNT sets threshold + ratio + make-up gain together.
    //--------------------------------------------------------------------------
    auto fxSustain = [&]()
    {
        const bool  sustainEnabled = parameters.getRawParameterValue("sustainOn")->load() > 0.5f;
        const float sustainAmount  = parameters.getRawParameterValue("sustainAmount")->load();
        const float sustainLevel   = juce::Decibels::decibelsToGain(
            parameters.getRawParameterValue("sustainLevel")->load());

        if (sustainEnabled || sustainMix > 0.0001f)
        {
            const float thresholdDb = -8.0f - sustainAmount * 32.0f;     // -8 .. -40 dB
            const float ratio       = 3.0f + sustainAmount * 9.0f;       // 3:1 .. 12:1
            const float makeupDb    = (-thresholdDb) * (1.0f - 1.0f / ratio) * 0.55f;

            const float attack  = std::exp(-1.0f / (sampleRate * 0.004f));
            const float release = std::exp(-1.0f / (sampleRate * 0.250f));
            const float ramp    = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
            const float target  = sustainEnabled ? 1.0f : 0.0f;

            for (int i = 0; i < numSamples; ++i)
            {
                float detect = 0.0f;

                for (int ch = 0; ch < inputChannels; ++ch)
                    detect = juce::jmax(detect, std::abs(buffer.getSample(ch, i)));

                sustainEnv = detect > sustainEnv
                               ? attack  * sustainEnv + (1.0f - attack)  * detect
                               : release * sustainEnv + (1.0f - release) * detect;

                const float envDb = juce::Decibels::gainToDecibels(sustainEnv, -100.0f);
                const float reduction = envDb > thresholdDb
                                          ? (envDb - thresholdDb) * (1.0f - 1.0f / ratio)
                                          : 0.0f;

                const float gain = juce::Decibels::decibelsToGain(makeupDb - reduction)
                                 * sustainLevel;

                sustainMix += juce::jlimit(-ramp, ramp, target - sustainMix);

                const float total = 1.0f + (gain - 1.0f) * sustainMix;

                for (int ch = 0; ch < inputChannels; ++ch)
                    buffer.setSample(ch, i, buffer.getSample(ch, i) * total);
            }
        }
    };

    //--------------------------------------------------------------------------
    // 2b. OVERDRIVE + FUZZ PEDALS (in front of the amp, mono)
    //--------------------------------------------------------------------------
    auto fxOverdrive = [&]()
    {
        float* x = buffer.getWritePointer(0);
        const float pedalRamp = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);

        // OVERDRIVE: mid-boosted soft clipper with a tone filter
        {
            const bool on = param("overdriveOn") > 0.5f;

            if (on || odMix > 0.0001f)
            {
                const float k          = 1.0f + param("odDrive") * 40.0f;
                const float odToneCoeff = onePole(1200.0f + param("odTone") * 5800.0f);
                const float preCoeff   = onePole(720.0f);
                const float level      = juce::Decibels::decibelsToGain(param("odLevel"));
                const float target     = on ? 1.0f : 0.0f;

                for (int i = 0; i < numSamples; ++i)
                {
                    odMix += juce::jlimit(-pedalRamp, pedalRamp, target - odMix);

                    const float in = x[i];

                    odPreLP += preCoeff * (in - odPreLP);

                    const float emphasised = in + (in - odPreLP) * 2.0f;
                    const float clipped    = std::tanh(emphasised * k);

                    odToneLP += odToneCoeff * (clipped - odToneLP);

                    const float wet = odToneLP * level * 0.4f;
                    x[i] = in + (wet - in) * odMix;
                }
            }
        }
    };

    auto fxFuzz = [&]()
    {
        float* x = buffer.getWritePointer(0);
        const float pedalRamp = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);

        // FUZZ: biased, asymmetric, squared-off clipping with DC blocker
        {
            const bool on = param("fuzzOn") > 0.5f;

            if (on || fuzzMix > 0.0001f)
            {
                const float k         = 1.0f + param("fuzzAmount") * 120.0f;
                const float fuzzToneCoeff = onePole(1200.0f + param("fuzzTone") * 7000.0f);
                const float level     = juce::Decibels::decibelsToGain(param("fuzzLevel"));
                const float target    = on ? 1.0f : 0.0f;

                constexpr float bias     = 0.3f;
                const float     biasTanh = std::tanh(bias);

                for (int i = 0; i < numSamples; ++i)
                {
                    fuzzMix += juce::jlimit(-pedalRamp, pedalRamp, target - fuzzMix);

                    const float in = x[i];

                    float y = std::tanh(in * k * 0.5f + bias) - biasTanh;
                    y = std::tanh(y * 2.5f);

                    // DC blocker (the bias creates an offset)
                    const float dc = y - fuzzDCx + 0.995f * fuzzDCy;
                    fuzzDCx = y;
                    fuzzDCy = dc;

                    fuzzToneLP += fuzzToneCoeff * (dc - fuzzToneLP);

                    const float wet = fuzzToneLP * level * 0.5f;
                    x[i] = in + (wet - in) * fuzzMix;
                }
            }
        }
    };

    // ---- USER ROUTING: pre-amp pedals run in the order set on the RIG page
    {
        int order[3];
        readRoute(parameters, kRoutePreIds, 3, order);

        for (int k = 0; k < 3; ++k)
        {
            switch (order[k])
            {
                case 0:  fxSustain();   break;
                case 1:  fxOverdrive(); break;
                default: fxFuzz();      break;
            }
        }
    }

    //--------------------------------------------------------------------------
    // 3. AMP: INPUT STAGE -> PREAMP STAGE -> MASTER
    //
    //    INPUT  switch: input level + noise gate   (off = bypassed)
    //    PREAMP switch: gain, boost, saturation, EQ, tone (off = bypassed)
    //
    //    Both stages always keep their internal state running, and the switch
    //    only crossfades between processed and bypassed signal. That way
    //    toggling is free of clicks and of stale-filter jumps.
    //--------------------------------------------------------------------------
    for (int ch = 0; ch < inputChannels; ++ch)
    {
        float* samples = buffer.getWritePointer(ch);
        const int s = juce::jmin(ch, 1);

        float inMix  = startInputMix;
        float preMix = startPreampMix;

        float envelope        = gateEnvelope[s];
        float currentGateGain = gateGain[s];
        float lastInput       = previousInput[s];
        float lastHighPass    = previousHighPass[s];
        float toneMemory      = toneState[s];

        for (int i = 0; i < numSamples; ++i)
        {
            inMix  += juce::jlimit(-rampStep, rampStep, inputTarget  - inMix);
            preMix += juce::jlimit(-rampStep, rampStep, preampTarget - preMix);

            // ---- INPUT STAGE: input level + noise gate
            const float raw = samples[i];
            const float staged = raw * (1.0f + (inputLevel - 1.0f) * inMix);

            blockInputPeak = juce::jmax(blockInputPeak, std::abs(staged));

            const float magnitude = std::abs(staged);
            const float envelopeCoeff = magnitude > envelope ? gateAttack : gateRelease;

            envelope = envelopeCoeff * envelope + (1.0f - envelopeCoeff) * magnitude;

            const float gateTarget = juce::jlimit(
                0.0f, 1.0f,
                (envelope - gateThreshold * 0.25f) / (gateThreshold * 0.75f));

            const float gateCoeff =
                gateTarget > currentGateGain ? gateOpenAttack : gateCloseRelease;

            currentGateGain = gateCoeff * currentGateGain
                            + (1.0f - gateCoeff) * gateTarget;

            const float dry = staged * (1.0f + (currentGateGain - 1.0f) * inMix);

            // ---- PREAMP STAGE
            // gain + tight boost high-pass
            float wet = dry * gain;

            const float highPass =
                highPassCoeff * (lastHighPass + wet - lastInput);

            lastInput    = wet;
            lastHighPass = highPass;

            wet = highPass * boostAmount;

            // saturation: stage 1 (asymmetric) -> interstage HP + LP -> stage 2
            float stage = std::tanh(wet * stage1Gain + V.bias) - biasOffset;

            const float stageHP = stageHPCoeff * (ampHPy[s] + stage - ampHPx[s]);
            ampHPx[s] = stage;
            ampHPy[s] = stageHP;

            ampLPState[s] += stageLPCoeff * (stageHP - ampLPState[s]);

            stage = std::tanh(ampLPState[s] * stage2Gain) * 0.9f;
            wet = wet * (1.0f - saturationMix) + stage * saturationMix;

            // 3-band EQ + sweep + depth + presence
            bassState[s]     += bassCoeff     * (wet - bassState[s]);
            midLowState[s]   += midLowCoeff   * (wet - midLowState[s]);
            midSweepState[s] += midSweepCoeff * (wet - midSweepState[s]);
            highState[s]     += highCoeff     * (wet - highState[s]);

            const float lowBand  = bassState[s];
            const float midBand  = midSweepState[s] - midLowState[s];
            const float highBand = wet - highState[s];

            wet += lowBand  * (bassGain   - 1.0f);
            wet += midBand  * (midGain    - 1.0f);
            wet += highBand * (trebleGain - 1.0f);

            // depth: low-frequency weight
            wet += lowBand * ((depth - 0.5f) * 0.8f);

            // presence: upper-frequency articulation
            wet += highBand * (presenceGain - 1.0f);

            // tone filter
            toneMemory += toneCoeff * (wet - toneMemory);
            wet = toneMemory;

            // power amp: low-end weight, sag compression, soft clipping
            thumpState[s] += thumpCoeff * (wet - thumpState[s]);
            wet += thumpState[s] * thumpAmount;

            const float powerLevel = std::abs(wet);
            powerSag[s] += (powerLevel > powerSag[s] ? sagAttack : sagRelease)
                         * (powerLevel - powerSag[s]);
            wet = std::tanh(wet * V.powerDrive / (1.0f + powerSag[s] * V.sagK)) * V.outTrim;

            // ---- PREAMP SWITCH crossfade, then MASTER
            samples[i] = (dry + (wet - dry) * preMix) * master * V.levelTrim;
        }

        gateEnvelope[s]     = envelope;
        gateGain[s]         = currentGateGain;
        previousInput[s]    = lastInput;
        previousHighPass[s] = lastHighPass;
        toneState[s]        = toneMemory;

        endInputMix  = inMix;
        endPreampMix = preMix;
    }

    inputMix  = endInputMix;
    preampMix = endPreampMix;

    //--------------------------------------------------------------------------
    // 4. CABINET: two microphone slots (A / B), each with its own IR, level,
    //    pan and phase. Mono comes in, stereo comes out.
    //--------------------------------------------------------------------------
    {
        const int outCh = juce::jmin(outputChannels, 2);

        const bool useIR = cabinetIRLoaded.load()
                        && numSamples <= micBuffer[0].getNumSamples()
                        && numSamples <= micBuffer[1].getNumSamples()
                        && numSamples <= cabinetDryBuffer.getNumSamples();

        if (useIR)
        {
            const char* onIds[2]    = { "micAOn",    "micBOn"    };
            const char* levelIds[2] = { "micALevel", "micBLevel" };
            const char* panIds[2]   = { "micAPan",   "micBPan"   };
            const char* phaseIds[2] = { "micAPhase", "micBPhase" };

            cabinetDryBuffer.copyFrom(0, 0, buffer, 0, 0, numSamples);

            float target[2][2] {};
            bool anyActive = false;

            for (int m = 0; m < 2; ++m)
            {
                const bool active = micReady[m].load() && param(onIds[m]) > 0.5f;

                if (active)
                {
                    anyActive = true;

                    const float level = juce::Decibels::decibelsToGain(param(levelIds[m]))
                                      * (param(phaseIds[m]) > 0.5f ? -1.0f : 1.0f);

                    // constant-power pan, centre = unity gain on both sides
                    const float angle = (juce::jlimit(-1.0f, 1.0f, param(panIds[m])) + 1.0f)
                                      * juce::MathConstants<float>::pi * 0.25f;

                    target[m][0] = level * std::cos(angle) * juce::MathConstants<float>::sqrt2;
                    target[m][1] = level * std::sin(angle) * juce::MathConstants<float>::sqrt2;
                }

                const bool needed = active
                                 || std::abs(micGain[m][0]) > 1.0e-4f
                                 || std::abs(micGain[m][1]) > 1.0e-4f;

                if (needed)
                {
                    micBuffer[m].copyFrom(0, 0, buffer, 0, 0, numSamples);

                    juce::dsp::AudioBlock<float> block(micBuffer[m]);
                    auto sub = block.getSubBlock(0, (size_t) numSamples);
                    juce::dsp::ProcessContextReplacing<float> context(sub);
                    micConv[m].process(context);
                }
                else
                {
                    micBuffer[m].clear(0, 0, numSamples);
                }
            }

            const float mix        = param("cabinetMix");
            const float bypassGoal = anyActive ? 0.0f : 1.0f;   // both mics off
            const float inv        = 1.0f / (float) numSamples;

            const float* mA  = micBuffer[0].getReadPointer(0);
            const float* mB  = micBuffer[1].getReadPointer(0);
            const float* dry = cabinetDryBuffer.getReadPointer(0);
            float* outL = buffer.getWritePointer(0);
            float* outR = outCh > 1 ? buffer.getWritePointer(1) : nullptr;

            float gAL = micGain[0][0], gAR = micGain[0][1];
            float gBL = micGain[1][0], gBR = micGain[1][1];
            float gBy = micDryBypass;

            const float sAL = (target[0][0] - gAL) * inv;
            const float sAR = (target[0][1] - gAR) * inv;
            const float sBL = (target[1][0] - gBL) * inv;
            const float sBR = (target[1][1] - gBR) * inv;
            const float sBy = (bypassGoal   - gBy) * inv;

            for (int i = 0; i < numSamples; ++i)
            {
                gAL += sAL;  gAR += sAR;
                gBL += sBL;  gBR += sBR;
                gBy += sBy;

                const float d  = dry[i];
                const float wl = mA[i] * gAL + mB[i] * gBL + d * gBy;
                const float wr = mA[i] * gAR + mB[i] * gBR + d * gBy;

                const float dryPart = d * (1.0f - mix);
                const float l = dryPart + wl * mix;
                const float r = dryPart + wr * mix;

                if (outR != nullptr)
                {
                    outL[i] = l;
                    outR[i] = r;
                }
                else
                {
                    outL[i] = 0.5f * (l + r);
                }
            }

            micGain[0][0] = target[0][0];  micGain[0][1] = target[0][1];
            micGain[1][0] = target[1][0];  micGain[1][1] = target[1][1];
            micDryBypass  = bypassGoal;
        }
        else if (outCh > 1)
        {
            // no IR available: the mono signal feeds both sides
            buffer.copyFrom(1, 0, buffer, 0, 0, numSamples);
        }

        for (int ch = 2; ch < outputChannels; ++ch)
            buffer.clear(ch, 0, numSamples);
    }

    //--------------------------------------------------------------------------
    // 4b. GRAPHIC EQ (9 peaking bands, one octave apart)
    //--------------------------------------------------------------------------
    auto fxEq = [&]()
    {
        const bool eqEnabled = param("eqOn") > 0.5f;

        if (eqEnabled || eqOnMix > 0.0001f)
        {
            static constexpr float eqFreq[9] = { 65.0f, 125.0f, 250.0f, 500.0f, 1000.0f,
                                                 2000.0f, 4000.0f, 8000.0f, 16000.0f };
            static const char* const eqIds[9] = { "eqBand1", "eqBand2", "eqBand3", "eqBand4",
                                                  "eqBand5", "eqBand6", "eqBand7", "eqBand8",
                                                  "eqBand9" };

            const int eqCh = juce::jmin(outputChannels, 2);
            const float sr = (float) currentSampleRate;

            if (eqDryBuffer.getNumSamples() < numSamples)
                eqDryBuffer.setSize(2, numSamples, false, false, true);

            for (int ch = 0; ch < eqCh; ++ch)
                eqDryBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);

            for (int bnd = 0; bnd < 9; ++bnd)
            {
                auto& band = eqBand[bnd];
                const float gDb = param(eqIds[bnd]);

                if (gDb != band.gainDb)
                {
                    band.gainDb = gDb;

                    const float A  = std::pow(10.0f, gDb / 40.0f);
                    const float w0 = juce::MathConstants<float>::twoPi
                                   * juce::jmin(eqFreq[bnd], sr * 0.45f) / sr;
                    const float alpha = std::sin(w0) / (2.0f * 1.2f);   // Q = 1.2
                    const float cw = std::cos(w0);

                    const float a0 = 1.0f + alpha / A;
                    band.b0 = (1.0f + alpha * A) / a0;
                    band.b1 = (-2.0f * cw) / a0;
                    band.b2 = (1.0f - alpha * A) / a0;
                    band.a1 = (-2.0f * cw) / a0;
                    band.a2 = (1.0f - alpha / A) / a0;
                }

                if (std::abs(gDb) < 0.05f)
                {
                    band.z1[0] = band.z1[1] = band.z2[0] = band.z2[1] = 0.0f;
                    continue;   // flat band: nothing to do
                }

                for (int ch = 0; ch < eqCh; ++ch)
                {
                    float* x = buffer.getWritePointer(ch);
                    float z1 = band.z1[ch], z2 = band.z2[ch];

                    for (int i = 0; i < numSamples; ++i)
                    {
                        const float in = x[i];
                        const float out = band.b0 * in + z1;
                        z1 = band.b1 * in - band.a1 * out + z2;
                        z2 = band.b2 * in - band.a2 * out;
                        x[i] = out;
                    }

                    band.z1[ch] = z1;
                    band.z2[ch] = z2;
                }
            }

            // ON / OFF crossfade (about 10 ms) so switching never clicks
            const float target = eqEnabled ? 1.0f : 0.0f;
            const float ramp = 1.0f / juce::jmax(1.0f, 0.01f * sr);
            float mix = eqOnMix;

            for (int ch = 0; ch < eqCh; ++ch)
            {
                float* wet = buffer.getWritePointer(ch);
                const float* dry = eqDryBuffer.getReadPointer(ch);
                mix = eqOnMix;

                for (int i = 0; i < numSamples; ++i)
                {
                    mix += juce::jlimit(-ramp, ramp, target - mix);
                    wet[i] = dry[i] + (wet[i] - dry[i]) * mix;
                }
            }

            eqOnMix = mix;
        }
    };

    //--------------------------------------------------------------------------
    // 5. STEREO DOUBLER
    //--------------------------------------------------------------------------
    auto fxDoubler = [&]()
    {
    const bool doublerEnabled = param("doublerOn") > 0.5f;

    if (doublerEnabled && doublerDelayBuffer.getNumSamples() > 0)
    {
        const float doublerMix        = param("doublerMix");
        const float doublerWidth      = param("doublerWidth");
        const float doublerDelay      = param("doublerDelay");
        const float doublerOffset     = param("doublerOffset");
        const float doublerModulation = param("doublerDetune");
        const float doublerBalance    = param("doublerBalance");
        const bool  monoSafe          = param("doublerMonoSafe") > 0.5f;

        const int delayBufferSize = doublerDelayBuffer.getNumSamples();

        const float dryGain = std::cos(doublerMix * juce::MathConstants<float>::halfPi);
        const float wetGain = std::sin(doublerMix * juce::MathConstants<float>::halfPi);

        const float leftBalance  = std::sqrt(juce::jmax(0.0f, 1.0f - doublerBalance));
        const float rightBalance = std::sqrt(juce::jmax(0.0f, 1.0f + doublerBalance));

        const float modulationDepth =
            doublerModulation * 0.02f * 0.001f * sampleRate;

        const float modulationRate = 0.17f;

        for (int i = 0; i < numSamples; ++i)
        {
            const float modulation =
                std::sin(static_cast<float>(doublerPhase)) * modulationDepth;

            const float leftDelay =
                doublerDelay * 0.001f * sampleRate + modulation;

            const float rightDelay =
                (doublerDelay + doublerOffset) * 0.001f * sampleRate - modulation;

            float delayed[2] {};

            for (int ch = 0; ch < outputChannels; ++ch)
            {
                const int delayChannel = juce::jmin(ch, 1);
                const float delaySamples = ch == 0 ? leftDelay : rightDelay;

                float readPosition =
                    static_cast<float>(doublerWritePosition) - delaySamples;

                while (readPosition < 0.0f)
                    readPosition += static_cast<float>(delayBufferSize);

                const int indexA = static_cast<int>(readPosition) % delayBufferSize;
                const int indexB = (indexA + 1) % delayBufferSize;
                const float fraction = readPosition - std::floor(readPosition);

                const float sampleA = doublerDelayBuffer.getSample(delayChannel, indexA);
                const float sampleB = doublerDelayBuffer.getSample(delayChannel, indexB);

                delayed[ch] = sampleA + (sampleB - sampleA) * fraction;

                doublerDelayBuffer.setSample(delayChannel, doublerWritePosition,
                                             buffer.getSample(ch, i));
            }

            if (outputChannels == 2)
            {
                const float mid  = (delayed[0] + delayed[1]) * 0.5f;
                const float side = (delayed[0] - delayed[1]) * 0.5f;

                const float safeWidth =
                    monoSafe ? juce::jmin(doublerWidth, 1.5f) : doublerWidth;

                const float widenedSide = side * safeWidth;

                delayed[0] = mid + widenedSide;
                delayed[1] = mid - widenedSide;
            }

            for (int ch = 0; ch < outputChannels; ++ch)
            {
                const float balance = ch == 0 ? leftBalance : rightBalance;
                const float wet = delayed[ch] * balance;

                float* output = buffer.getWritePointer(ch);
                output[i] = output[i] * dryGain + wet * wetGain;
            }

            if (++doublerWritePosition >= delayBufferSize)
                doublerWritePosition = 0;

            doublerPhase += juce::MathConstants<double>::twoPi
                          * modulationRate / currentSampleRate;

            if (doublerPhase >= juce::MathConstants<double>::twoPi)
                doublerPhase -= juce::MathConstants<double>::twoPi;
        }
    }
    };

    //--------------------------------------------------------------------------
    // 5a. CHORUS PEDAL (after cabinet): two modulated delay lines, L/R 90 deg
    //--------------------------------------------------------------------------
    auto fxChorus = [&]()
    {
        const bool chorusEnabled = param("chorusOn") > 0.5f;

        if ((chorusEnabled || chorusOnMix > 0.0001f) && chorusLine.getNumSamples() > 0)
        {
            chorusNeedsClear = true;

            const int   size    = chorusLine.getNumSamples();
            const float rate    = param("chorusRate");
            const float chorusDepthAmt = param("chorusDepth");
            const float mix     = param("chorusMix");
            const int   chans   = juce::jmin(outputChannels, 2);

            const float baseDelay    = 0.012f * sampleRate;
            const float depthSamples = (0.001f + chorusDepthAmt * 0.007f) * sampleRate;
            const float ramp         = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
            const float target       = chorusEnabled ? 1.0f : 0.0f;
            const double phaseInc    = juce::MathConstants<double>::twoPi
                                       * (double) rate / currentSampleRate;

            for (int i = 0; i < numSamples; ++i)
            {
                chorusOnMix += juce::jlimit(-ramp, ramp, target - chorusOnMix);

                const float amount = mix * chorusOnMix;

                for (int ch = 0; ch < chans; ++ch)
                {
                    const float lfo = (float) std::sin(
                        chorusPhase + (ch == 0 ? 0.0 : juce::MathConstants<double>::halfPi));

                    float readPos = (float) chorusWritePos - (baseDelay + lfo * depthSamples);

                    while (readPos < 0.0f)
                        readPos += (float) size;

                    const int   indexA   = (int) readPos % size;
                    const int   indexB   = (indexA + 1) % size;
                    const float fraction = readPos - std::floor(readPos);

                    const float a = chorusLine.getSample(ch, indexA);
                    const float b = chorusLine.getSample(ch, indexB);
                    const float delayed = a + (b - a) * fraction;

                    const float in = buffer.getSample(ch, i);

                    chorusLine.setSample(ch, chorusWritePos, in);
                    buffer.setSample(ch, i, in * (1.0f - 0.5f * amount) + delayed * amount);
                }

                if (++chorusWritePos >= size)
                    chorusWritePos = 0;

                chorusPhase += phaseInc;

                if (chorusPhase >= juce::MathConstants<double>::twoPi)
                    chorusPhase -= juce::MathConstants<double>::twoPi;
            }
        }
        else if (chorusNeedsClear)
        {
            chorusLine.clear();
            chorusNeedsClear = false;
        }
    };

    //--------------------------------------------------------------------------
    // 5b. DELAY PEDAL (after cabinet): filtered feedback echo
    //--------------------------------------------------------------------------
    auto fxDelay = [&]()
    {
        const bool delayEnabled = param("delayOn") > 0.5f;

        if ((delayEnabled || delayMixOn > 0.0001f) && delayLine.getNumSamples() > 0)
        {
            delayNeedsClear = true;

            const int   size      = delayLine.getNumSamples();
            const float feedback  = param("delayFeedback");
            const float mixAmount = param("delayMix");
            const float targetSamples = juce::jlimit(
                1.0f, (float) (size - 2), param("delayTime") * 0.001f * sampleRate);

            const float timeCoeff = 1.0f - std::exp(-1.0f / (sampleRate * 0.05f));
            const float lpCoeff   = onePole(1500.0f + param("delayTone") * 8500.0f);
            const float ramp      = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
            const float target    = delayEnabled ? 1.0f : 0.0f;
            const int   chans     = juce::jmin(outputChannels, 2);

            for (int i = 0; i < numSamples; ++i)
            {
                delayTimeSmooth += timeCoeff * (targetSamples - delayTimeSmooth);
                delayMixOn += juce::jlimit(-ramp, ramp, target - delayMixOn);

                float readPos = (float) delayWritePos - delayTimeSmooth;

                while (readPos < 0.0f)
                    readPos += (float) size;

                const int   indexA   = (int) readPos % size;
                const int   indexB   = (indexA + 1) % size;
                const float fraction = readPos - std::floor(readPos);

                for (int ch = 0; ch < chans; ++ch)
                {
                    const float a = delayLine.getSample(ch, indexA);
                    const float b = delayLine.getSample(ch, indexB);
                    const float delayed = a + (b - a) * fraction;

                    delayLP[ch] += lpCoeff * (delayed - delayLP[ch]);

                    const float in = buffer.getSample(ch, i);

                    delayLine.setSample(ch, delayWritePos, in + delayLP[ch] * feedback);
                    buffer.setSample(ch, i, in + delayLP[ch] * mixAmount * delayMixOn);
                }

                if (++delayWritePos >= size)
                    delayWritePos = 0;
            }
        }
        else if (delayNeedsClear)
        {
            delayLine.clear();
            delayLP[0] = delayLP[1] = 0.0f;
            delayNeedsClear = false;
        }
    };

    //--------------------------------------------------------------------------
    // 5c. REVERB PEDAL (after cabinet / delay)
    //--------------------------------------------------------------------------
    auto fxReverb = [&]()
    {
        const bool reverbEnabled = param("reverbOn") > 0.5f;

        if ((reverbEnabled || reverbOnMix > 0.0001f)
            && numSamples <= reverbBuffer.getNumSamples())
        {
            reverbNeedsReset = true;

            const float size      = param("reverbSize");
            const float damping   = param("reverbDamp");
            const float mixAmount = param("reverbMix");

            if (size != lastReverbSize || damping != lastReverbDamp)
            {
                juce::Reverb::Parameters rp;
                rp.roomSize   = size;
                rp.damping    = damping;
                rp.wetLevel   = 0.45f;
                rp.dryLevel   = 0.0f;     // dry signal is kept in the main buffer
                rp.width      = 1.0f;
                rp.freezeMode = 0.0f;
                reverb.setParameters(rp);

                lastReverbSize = size;
                lastReverbDamp = damping;
            }

            const int chans = juce::jmin(outputChannels, 2);

            for (int ch = 0; ch < chans; ++ch)
                reverbBuffer.copyFrom(ch, 0, buffer, ch, 0, numSamples);

            if (chans == 2)
                reverb.processStereo(reverbBuffer.getWritePointer(0),
                                     reverbBuffer.getWritePointer(1), numSamples);
            else
                reverb.processMono(reverbBuffer.getWritePointer(0), numSamples);

            const float ramp   = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
            const float target = reverbEnabled ? 1.0f : 0.0f;

            for (int i = 0; i < numSamples; ++i)
            {
                reverbOnMix += juce::jlimit(-ramp, ramp, target - reverbOnMix);

                const float wetGain = mixAmount * reverbOnMix;

                for (int ch = 0; ch < chans; ++ch)
                    buffer.setSample(ch, i, buffer.getSample(ch, i)
                                            + reverbBuffer.getSample(ch, i) * wetGain);
            }
        }
        else if (reverbNeedsReset)
        {
            reverb.reset();
            reverbNeedsReset = false;
        }
    };

    //--------------------------------------------------------------------------
    // 5d. WARM WIND PEDAL (after reverb): an airy, slowly drifting wind-like
    //     pad (band-passed noise that swells with your playing) plus a little
    //     low-end warmth on the signal itself.
    //--------------------------------------------------------------------------
    auto fxWind = [&]()
    {
        const bool windEnabled = param("windOn") > 0.5f;

        if (windEnabled || windOnMix > 0.0001f)
        {
            const float amount = param("windAmount");
            const float warmth = param("windWarmth");
            const float motion = param("windMotion");
            const int   chans  = juce::jmin(outputChannels, 2);

            const float envAttack  = std::exp(-1.0f / (sampleRate * 0.15f));
            const float envRelease = std::exp(-1.0f / (sampleRate * 1.2f));
            const float outCoeff   = onePole(700.0f + (1.0f - warmth) * 5500.0f);
            const float warmCoeff  = onePole(280.0f);
            const float ramp       = 1.0f / juce::jmax(1.0f, sampleRate * 0.020f);
            const float target     = windEnabled ? 1.0f : 0.0f;
            const double phaseInc  = juce::MathConstants<double>::twoPi
                                     * (0.04 + (double) motion * 0.5) / currentSampleRate;

            for (int i = 0; i < numSamples; ++i)
            {
                windOnMix += juce::jlimit(-ramp, ramp, target - windOnMix);

                float detect = 0.0f;

                for (int ch = 0; ch < chans; ++ch)
                    detect = juce::jmax(detect, std::abs(buffer.getSample(ch, i)));

                windEnv = detect > windEnv ? envAttack  * windEnv + (1.0f - envAttack)  * detect
                                           : envRelease * windEnv + (1.0f - envRelease) * detect;

                const float level = amount * (0.04f + 0.5f * juce::jmin(windEnv, 1.0f));

                for (int ch = 0; ch < chans; ++ch)
                {
                    windSeed = windSeed * 1664525u + 1013904223u;
                    const float noise = (float) (int) windSeed / 2147483648.0f;

                    const float lfo = (float) std::sin(windPhase + (double) ch * 1.7);
                    const float fc  = 300.0f + 1500.0f * (0.5f + 0.5f * lfo);
                    const float f   = juce::jmin(0.9f, 2.0f * std::sin(
                                          juce::MathConstants<float>::pi * fc / sampleRate));

                    // state-variable band-pass over the noise
                    windLow[ch]  += f * windBand[ch];
                    const float high = noise - windLow[ch] - 0.35f * windBand[ch];
                    windBand[ch] += f * high;

                    windLP[ch] += outCoeff * (windBand[ch] - windLP[ch]);

                    const float in = buffer.getSample(ch, i);

                    windWarmLP[ch] += warmCoeff * (in - windWarmLP[ch]);

                    const float add = windLP[ch] * level * 2.0f
                                    + windWarmLP[ch] * warmth * 0.4f;

                    buffer.setSample(ch, i, in + add * windOnMix);
                }

                windPhase += phaseInc;

                if (windPhase >= juce::MathConstants<double>::twoPi)
                    windPhase -= juce::MathConstants<double>::twoPi;
            }
        }
    };

    // ---- USER ROUTING: post-cabinet effects run in the order set on the RIG page
    {
        int order[6];
        readRoute(parameters, kRoutePostIds, 6, order);

        for (int k = 0; k < 6; ++k)
        {
            switch (order[k])
            {
                case 0:  fxEq();      break;
                case 1:  fxDoubler(); break;
                case 2:  fxChorus();  break;
                case 3:  fxDelay();   break;
                case 4:  fxReverb();  break;
                default: fxWind();    break;
            }
        }
    }

    //--------------------------------------------------------------------------
    // 6. OUTPUT LEVEL + METERS
    //--------------------------------------------------------------------------
    float blockOutputPeak = 0.0f;

    // Tuner mute: fades the output out while the tuner page is open
    const float muteTarget = (tunerActive.load() && param("tunerMute") > 0.5f) ? 0.0f : 1.0f;
    const float muteStep   = 1.0f / juce::jmax(1.0f, sampleRate * 0.010f);
    const float startMute  = tunerMuteMix;
    float endMute = startMute;

    for (int ch = 0; ch < outputChannels; ++ch)
    {
        float* samples = buffer.getWritePointer(ch);
        float m = startMute;

        for (int i = 0; i < numSamples; ++i)
        {
            m += juce::jlimit(-muteStep, muteStep, muteTarget - m);
            float x = samples[i] * outputLevel * m;

            // soft-knee output limiter: keeps hot, powerful presets below 0 dBFS
            const float ax = std::abs(x);

            if (ax > 0.8f)
                x = std::copysign(0.8f + 0.2f * std::tanh((ax - 0.8f) / 0.2f), x);

            samples[i] = x;
            blockOutputPeak = juce::jmax(blockOutputPeak, std::abs(x));
        }

        endMute = m;
    }

    tunerMuteMix = endMute;

    inputPeak.store(blockInputPeak);
    outputPeak.store(blockOutputPeak);
}

//==============================================================================
// Editor / state / cabinet IR
//==============================================================================
juce::AudioProcessorEditor* MEDUSAAudioProcessor::createEditor()
{
    return new MEDUSAAudioProcessorEditor(*this);
}

void MEDUSAAudioProcessor::getStateInformation(juce::MemoryBlock& destinationData)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    copyXmlToBinary(*xml, destinationData);
}

void MEDUSAAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));

    if (xml != nullptr && xml->hasTagName(parameters.state.getType()))
        parameters.replaceState(juce::ValueTree::fromXml(*xml));

    triggerAsyncUpdate();   // IR files may have changed with the new state
}

int MEDUSAAudioProcessor::readTunerSamples(float* dest, int maxNum)
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    tunerFifo.prepareToRead(maxNum, start1, size1, start2, size2);

    for (int i = 0; i < size1; ++i) dest[i]         = tunerData[(size_t) (start1 + i)];
    for (int i = 0; i < size2; ++i) dest[size1 + i] = tunerData[(size_t) (start2 + i)];

    tunerFifo.finishedRead(size1 + size2);
    return size1 + size2;
}

// Message thread: (re)loads the IR file of each mic slot when its selection
// changed.
void MEDUSAAudioProcessor::updateCabinetIRs(bool forceReload)
{
    if (irLibrary.empty())
        rescanIRLibrary();

    ensureDefaultSelection();

    auto raw = [this](const char* id) { return parameters.getRawParameterValue(id)->load(); };

    const char* onIds[2] = { "micAOn", "micBOn" };

    juce::String status;
    bool anyFound = false;

    for (int m = 0; m < 2; ++m)
    {
        const auto key = getMicSelection(m);
        const bool on  = raw(onIds[m]) > 0.5f;

        juce::File file;

        if (key.isNotEmpty())
            file = juce::File::isAbsolutePath(key) ? juce::File(key)
                                                   : irRoot.getChildFile(key);

        juce::String shown;

        if (file != juce::File() && file.existsAsFile())
        {
            const auto path = file.getFullPathName();

            if (forceReload || path != loadedIRKey[m])
            {
                juce::AudioBuffer<float> ir;
                double irRate = 0.0;

                if (readCleanIR(file, ir, irRate))
                    micConv[m].loadImpulseResponse(std::move(ir), irRate,
                                                   juce::dsp::Convolution::Stereo::no,
                                                   juce::dsp::Convolution::Trim::yes,
                                                   juce::dsp::Convolution::Normalise::yes);
                else
                    micConv[m].loadImpulseResponse(file,
                                                   juce::dsp::Convolution::Stereo::no,
                                                   juce::dsp::Convolution::Trim::yes,
                                                   0,
                                                   juce::dsp::Convolution::Normalise::yes);
                loadedIRKey[m] = path;
            }

            micReady[m].store(true);
            anyFound = true;
            shown = file.getFileNameWithoutExtension();
        }
        else
        {
            micReady[m].store(false);
            loadedIRKey[m] = {};
            shown = key.isEmpty() ? "NO IR" : "NOT FOUND";
        }

        status += juce::String(m == 0 ? "A: " : "B: ") + shown + (on ? "" : " (off)");

        if (m == 0)
            status += "        ";
    }

    if (! anyFound && ! irRoot.isDirectory())
        status = "IR FOLDER NOT FOUND - click SET RESOURCES FOLDER";

    cabinetIRLoaded.store(micReady[0].load() || micReady[1].load());
    cabinetStatus = status;
}

// Called after the user picked a new Resources folder (message thread).
void MEDUSAAudioProcessor::refreshResources()
{
    rescanIRLibrary();

    // a stored selection that does not exist in the new folder -> reset it
    for (int m = 0; m < 2; ++m)
    {
        const auto key = getMicSelection(m);

        if (key.isNotEmpty() && ! juce::File::isAbsolutePath(key)
            && ! irRoot.getChildFile(key).existsAsFile())
            parameters.state.setProperty(micSelectionProps[m], juce::String(), nullptr);
    }

    updateCabinetIRs(true);
}

// Custom file (LOAD CABINET IR button): goes into mic slot A and switches it on.
bool MEDUSAAudioProcessor::loadCabinetIR(const juce::File& file)
{
    if (! file.existsAsFile())
        return false;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));

    if (reader == nullptr)
        return false;

    if (auto* on = parameters.getParameter("micAOn"))
        on->setValueNotifyingHost(1.0f);

    setMicSelection(0, file.getFullPathName());
    return micReady[0].load();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MEDUSAAudioProcessor();
}
