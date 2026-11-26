#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

// PEDAL page: 7 stompboxes, 21 knobs.
//   before amp:     0 SUSTAIN, 1 OVERDRIVE, 2 FUZZ
//   after cabinet:  3 CHORUS, 4 DELAY, 5 REVERB, 6 WARM WIND
constexpr int kNumPedals     = 7;
constexpr int kNumPedalKnobs = 21;

// AMP faceplate: 12 knobs in two rows of six.
//   row 1 (preamp): BOOST, DRIVE, GAIN, FUZZ, TONE, MASTER
//   row 2 (EQ):     LOW, MID, SWEEP, HIGH, PRESENCE, DEPTH
constexpr int kNumPlateKnobs = 12;

// -----------------------------------------------------------------------------
// MEDUSA look and feel (matte black hardware, machined aluminium knobs with
// printed 0-10 scales, flat tabs)
// -----------------------------------------------------------------------------
class MedusaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MedusaLookAndFeel();

    void drawRotarySlider(juce::Graphics&,
                          int x, int y, int width, int height,
                          float sliderPosProportional,
                          float rotaryStartAngle,
                          float rotaryEndAngle,
                          juce::Slider&) override;

    void drawButtonBackground(juce::Graphics&,
                              juce::Button&,
                              const juce::Colour& backgroundColour,
                              bool shouldDrawButtonAsHighlighted,
                              bool shouldDrawButtonAsDown) override;

    void drawButtonText(juce::Graphics&,
                        juce::TextButton&,
                        bool shouldDrawButtonAsHighlighted,
                        bool shouldDrawButtonAsDown) override;

    // Compact drop-down / popup menus (IR lists can hold hundreds of long names)
    juce::Font getPopupMenuFont() override;

    void getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                   int standardMenuItemHeight,
                                   int& idealWidth, int& idealHeight) override;

    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox&,
                                                            juce::Label&) override;

    // Graphic EQ faders (sliders named "eq"): dark slot + glowing white cap
    int getSliderThumbRadius(juce::Slider&) override;

    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height,
                          float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle, juce::Slider&) override;
};

// Amp-style power switch: red jewel lamp (lit when ON) + chrome toggle lever.
// It is a normal juce::Button, so it works with ButtonAttachment.
class LedToggle : public juce::Button
{
public:
    explicit LedToggle(const juce::String& caption);

    void paintButton(juce::Graphics&,
                     bool shouldDrawButtonAsHighlighted,
                     bool shouldDrawButtonAsDown) override;
};

// Small gear icon (bottom-left) that opens the Audio Settings dialog
// (standalone app only: ASIO / device / channels / sample rate / buffer).
class GearButton : public juce::Button
{
public:
    GearButton();

    void paintButton(juce::Graphics&,
                     bool shouldDrawButtonAsHighlighted,
                     bool shouldDrawButtonAsDown) override;
};

// RIG page: a studio rig in one view (amp head + cabinet + pedalboard).
//   - amp knobs, amp model, preamp switch, cabinet / mic selectors are live controls
//   - every pedal has its own knobs; click the footswitch to switch it on / off
//   - drag a pedal sideways to change the signal order (routing)
//       pre-amp:  3 pedals  -> AMP        CABINET -> 6 post-cabinet effects
class RoutingView : public juce::Component,
                    private juce::Timer
{
public:
    explicit RoutingView(MEDUSAAudioProcessor& processor);
    ~RoutingView() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    class KnobLookAndFeel;     // black knobs with printed scale (defined in the .cpp)

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    void timerCallback() override;

    // geometry
    juce::Rectangle<float> boardRect() const;
    juce::Rectangle<float> chainRect() const;
    juce::Rectangle<float> pedalRect(int group, int slot) const;
    juce::Rectangle<float> chainIconRect(int group, int slot) const;
    int  targetSlotFor(int group, float x) const;
    void layoutPedalKnobs();

    // drawing
    void drawAmpHead(juce::Graphics&) const;
    void drawCabinet(juce::Graphics&) const;
    void drawMeter(juce::Graphics&) const;
    void drawBoard(juce::Graphics&) const;
    void drawChain(juce::Graphics&) const;
    void drawPedal(juce::Graphics&, juce::Rectangle<float>, int pedal, bool ghost) const;
    bool isPedalOn(int pedal) const;

    // cabinet / mic selectors (IR library)
    void refreshCabinetBoxes();
    void fillMicBox(int folderIndex, int selectedLibraryIndex);
    void selectMic(int libraryIndex);

    // mouse
    struct Hit { int group = -1; int slot = -1; bool foot = false; bool chain = false; };
    Hit hitTest(juce::Point<float>) const;
    void togglePedal(int group, int module);

    MEDUSAAudioProcessor& proc;
    std::unique_ptr<KnobLookAndFeel> knobLnF;

    juce::Slider ampKnob[6];
    std::unique_ptr<SliderAtt> ampKnobAtt[6];
    juce::ComboBox ampModelBox, cabBox, micBox;
    std::unique_ptr<ComboAtt> ampModelAtt;
    LedToggle preampSwitch { "PREAMP" };
    std::unique_ptr<ButtonAtt> preampAtt;

    juce::Slider pedalKnob[kNumPedalKnobs];
    std::unique_ptr<SliderAtt> pedalKnobAtt[kNumPedalKnobs];
    int knobPedal[kNumPedalKnobs] {};          // rig pedal (0..8) a knob belongs to

    juce::StringArray cabFolders;
    std::vector<int>  micItems;                // library indices of the shown folder
    size_t libSize = (size_t) -1;
    juce::String shownMicKey;

    int cachedOrder[2][6] {};
    unsigned stateKey = 0;
    float meterLevel = 0.0f;
    juce::Rectangle<int> meterBounds;

    Hit press;
    juce::Point<float> pressPos;
    bool dragging = false;
    int dragGroup = -1, dragModule = -1, dragFrom = -1, dragTarget = -1;
    juce::Point<float> dragMouse, dragGrab;
};

class MEDUSAAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit MEDUSAAudioProcessorEditor(MEDUSAAudioProcessor& processor);
    ~MEDUSAAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;

private:
    void timerCallback() override;

    MEDUSAAudioProcessor& audioProcessor;
    MedusaLookAndFeel lookAndFeel;

    // Navigation
    juce::TextButton ampTab { "AMP" };
    juce::TextButton cabinetTab { "CABINET" };
    juce::TextButton effectsTab { "PEDAL" };
    juce::TextButton presetsTab { "PRESETS" };
    juce::TextButton eqTab { "EQ" };
    juce::TextButton rigTab { "RIG" };
    juce::TextButton tunerTab { "TUNER" };

    juce::TextButton tunerCloseButton { "EXIT TUNER" };

    // TUNER controls
    juce::Slider tunerRefSlider;
    juce::Label tunerRefLabel;
    LedToggle tunerMuteSwitch { "MUTE" };

    // PEDAL controls (page 2). Two sub-pages:
    //   BEFORE AMP:     SUSTAIN, OVERDRIVE, FUZZ
    //   AFTER CABINET:  CHORUS, DELAY, REVERB, WARM WIND
    LedToggle sustainSwitch   { "SUSTAIN" };
    LedToggle overdriveSwitch { "OVERDRIVE" };
    LedToggle fuzzSwitch      { "FUZZ" };
    LedToggle chorusSwitch    { "CHORUS" };
    LedToggle delaySwitch     { "DELAY" };
    LedToggle reverbSwitch    { "REVERB" };
    LedToggle windSwitch      { "WIND" };
    LedToggle* pedalSwitches[kNumPedals] {};   // filled in the constructor
    juce::Slider pedalSliders[kNumPedalKnobs];
    juce::Label  pedalNames[kNumPedalKnobs];
    juce::Label  pedalValues[kNumPedalKnobs];
    juce::Rectangle<int> pedalBounds[kNumPedals];
    juce::Rectangle<int> pedalFootBounds[kNumPedals];   // clickable footswitches
    juce::Image          pedalBodyCache[kNumPedals];    // pre-rendered stompbox bodies
    juce::TextButton     pedalPreTab  { "BEFORE AMP" };
    juce::TextButton     pedalPostTab { "AFTER CABINET" };
    int pedalPage = 0;                                  // 0 = before amp, 1 = after cabinet
    void setPedalPage(int page);
    void renderPedalCache();
    void drawPedals(juce::Graphics&) const;

    // Audio settings (standalone): gear button + dark dialog
    GearButton audioSettingsButton;
    void showAudioSettings();

    // AMP controls
    LedToggle inputOnSwitch  { "INPUT" };
    LedToggle preampOnSwitch { "PREAMP" };

    juce::Slider inputSlider;
    juce::Slider gateSlider;
    juce::Slider boostSlider;
    juce::Slider driveSlider;
    juce::Slider gainSlider;
    juce::Slider toneSlider;
    juce::Slider masterSlider;
    juce::Slider fuzzSlider, bassSlider, midSlider, sweepSlider, trebleSlider,
                 presenceSlider, depthSlider;

    juce::Slider* plateSlider(int i)
    {
        juce::Slider* a[kNumPlateKnobs] = {
            &boostSlider, &driveSlider, &gainSlider, &fuzzSlider, &toneSlider, &masterSlider,
            &bassSlider, &midSlider, &sweepSlider, &trebleSlider, &presenceSlider, &depthSlider };
        return a[juce::jlimit(0, kNumPlateKnobs - 1, i)];
    }

    juce::Label* plateLabel(int i)
    {
        juce::Label* a[kNumPlateKnobs] = {
            &boostLabel, &driveLabel, &gainLabel, &fuzzLabel, &toneLabel, &masterLabel,
            &bassLabel, &midLabel, &sweepLabel, &trebleLabel, &presenceLabel, &depthLabel };
        return a[juce::jlimit(0, kNumPlateKnobs - 1, i)];
    }
    juce::Slider outputSlider;

    // CABINET controls
    juce::Slider cabinetMixSlider;
    juce::Slider tuningSlider;
    juce::Slider doublerSlider;
    LedToggle doublerSwitch { "DOUBLER" };
    juce::Label tuningLabel;
    juce::Label doublerLabel;
    juce::TextButton loadIRButton { "LOAD CABINET IR" };
    std::unique_ptr<juce::FileChooser> fileChooser;
    std::unique_ptr<juce::FileChooser> folderChooser;
    juce::TextButton setResourcesButton { "SET RESOURCES FOLDER" };
    void applyResourcesFolder(const juce::File& folder);

    // Labels
    juce::Label titleLabel;
    juce::Label subtitleLabel;
    juce::Label sectionLabel;

    juce::Label inputLabel;
    juce::Label gateLabel;
    juce::Label boostLabel;
    juce::Label driveLabel;
    juce::Label gainLabel;
    juce::Label toneLabel;
    juce::Label masterLabel;
    juce::Label fuzzLabel, bassLabel, midLabel, sweepLabel, trebleLabel,
                presenceLabel, depthLabel;
    juce::Label outputLabel;
    juce::Label cabinetMixLabel;
    juce::Label irFileLabel;

    juce::Label effectsInfoLabel;
    juce::Label presetsInfoLabel;

    using SliderAttachment =
        juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment =
        juce::AudioProcessorValueTreeState::ButtonAttachment;

    std::unique_ptr<SliderAttachment> inputAttachment;
    std::unique_ptr<SliderAttachment> gateAttachment;
    std::unique_ptr<SliderAttachment> boostAttachment;
    std::unique_ptr<SliderAttachment> driveAttachment;
    std::unique_ptr<SliderAttachment> gainAttachment;
    std::unique_ptr<SliderAttachment> toneAttachment;
    std::unique_ptr<SliderAttachment> masterAttachment;
    std::unique_ptr<SliderAttachment> fuzzAttachment, bassAttachment, midAttachment,
                                      sweepAttachment, trebleAttachment,
                                      presenceAttachment, depthAttachment;
    std::unique_ptr<SliderAttachment> outputAttachment;
    std::unique_ptr<SliderAttachment> cabinetMixAttachment;
    std::unique_ptr<SliderAttachment> tuningAttachment;
    std::unique_ptr<SliderAttachment> doublerAttachment;
    std::unique_ptr<ButtonAttachment> doublerSwitchAttachment;
    std::unique_ptr<SliderAttachment> tunerRefAttachment;
    std::unique_ptr<ButtonAttachment> tunerMuteAttachment;
    std::unique_ptr<SliderAttachment> pedalAttachments[kNumPedalKnobs];
    std::unique_ptr<ButtonAttachment> pedalSwitchAttachments[kNumPedals];
    std::unique_ptr<ButtonAttachment> inputOnAttachment;
    std::unique_ptr<ButtonAttachment> preampOnAttachment;

    // CABINET page: two microphone slots (A / B) + MPT switch.
    // Components first, attachments after (attachments are destroyed first).
    using ComboBoxAttachment =
        juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    // Input source (MONO L / MONO R / L + R), top bar next to the INPUT switch
    juce::ComboBox inputSourceCombo;
    juce::Label    inputSourceLabel;
    std::unique_ptr<ComboBoxAttachment> inputSourceAttachment;

    // IR library selection per mic slot: folder list + IR list of that folder
    juce::ComboBox micFolderCombo[2];
    juce::ComboBox micIRCombo[2];
    std::vector<juce::String>      irFolderNames;
    std::vector<std::vector<int>>  irFolderItems;   // indices into the processor's IR library
    void rebuildIRLists();
    void fillIRCombo(int slot, int folderIndex);
    void syncSlotFromSelection(int slot);

    LedToggle micAOnSwitch { "MIC A" };
    LedToggle micBOnSwitch { "MIC B" };
    juce::Slider micLevelSlider[2];
    juce::Slider micPanSlider[2];
    juce::Label  micLevelName[2], micLevelValue[2];
    juce::Label  micPanName[2],   micPanValue[2];
    juce::TextButton micPhaseButton[2];
    juce::Rectangle<int> micColumnBounds[2];
    juce::Rectangle<int> cabinetViewBounds;

    std::unique_ptr<SliderAttachment>   micLevelAttachment[2];
    std::unique_ptr<SliderAttachment>   micPanAttachment[2];
    std::unique_ptr<ButtonAttachment>   micOnAttachment[2];
    std::unique_ptr<ButtonAttachment>   micPhaseAttachment[2];

    // Layout regions (computed in resized, used in paint)
    juce::Rectangle<int> presetBounds;
    juce::Rectangle<int> inMeterBounds;
    juce::Rectangle<int> outMeterBounds;
    juce::Rectangle<int> panelBounds;
    juce::Rectangle<int> chassisBounds;
    juce::Rectangle<int> artBounds;
    juce::Rectangle<int> plateBounds;
    juce::Rectangle<int> cabinetArtBounds;

    // Artwork shown in the centre of the amp head
    juce::Image medusaBackground;

    // Pre-rendered amp head (handle, tolex, trim, faceplate, cabinet strip).
    // Rebuilt on resize.
    juce::Image chassisCache;
    juce::Rectangle<int> chassisCacheBounds;

    // Value read-outs under the round knobs:
    // 0 input, 1 gate, 2 output, 3 tuning, 4 doubler, 5 cabinet mix,
    // 6 tuner reference
    juce::Label valueLabels[7];
    std::vector<std::pair<juce::Slider*, juce::Label*>> readouts;
    void updateReadouts();

    // Meter state (0..1)
    float inLevel = 0.0f;
    float outLevel = 0.0f;

    int currentPage = 0;

    // Tuner (page 4): pitch detection (YIN) runs here on the message thread
    juce::Rectangle<int> tunerBounds;
    std::vector<float> tunerBuffer;
    float tunerFreq   = 0.0f;
    float tunerCents  = 0.0f;
    float tunerNeedle = 0.0f;
    int   tunerHold   = 0;
    juce::String tunerNote;

    void updateTuner();
    void drawTuner(juce::Graphics&, juce::Rectangle<float> area) const;

    void setPage(int page);
    void setupSlider(juce::Slider& slider);
    void setupLabel(juce::Label& label,
                    const juce::String& text,
                    float fontSize);

    void renderChassisCache();

    // Presets (dropdown on the top-bar preset box)
    juce::String currentPresetName { "INIT PRESET" };

    struct PresetEntry
    {
        juce::String name;
        juce::String category;
        int order = 1000;
        std::vector<std::pair<juce::String, float>> values;   // paramID, value
        juce::StringArray warnings;                           // unknown keys / out-of-range values
        juce::String file;
    };

    std::vector<PresetEntry> presetList;
    void loadPresetList();          // reads the Presets folder (*.xml, sub-folders included)
    void showPresetMenu();
    void applyPreset(int index);

    // Amp window: diamond mesh over a row of glowing tubes, transformers on
    // both sides and a brushed-metal logo plate on top.
    float tubeGlow = 0.0f;                       // 0 = cold, 1 = fully lit
    juce::Image windowMesh;                      // pre-rendered diamond mesh
    void renderWindowMesh();
    void drawValveWindow(juce::Graphics&, juce::Rectangle<float> art,
                         float glow) const;
    void drawTube(juce::Graphics&, juce::Rectangle<float> bounds,
                  float glow, bool smallTube) const;

    void drawMeter(juce::Graphics&,
                   juce::Rectangle<int> bounds,
                   float level) const;

    // GRAPHIC EQ page (page 5): 9 faders, 65 Hz ... 16 kHz, +/- 12 dB
    LedToggle    eqOnSwitch { "EQ" };
    juce::Slider eqSlider[9];
    juce::Label  eqValueLabel[9];
    juce::Label  eqFreqLabel[9];
    juce::Rectangle<int> eqPanelBounds;
    juce::Image  eqPanelCache;
    std::unique_ptr<SliderAttachment> eqAttachment[9];
    std::unique_ptr<ButtonAttachment> eqOnAttachment;
    void renderEqCache();
    void drawEqPanel(juce::Graphics&) const;
    void updateEqLabels();

    // AMP MODEL (character) selector, below the preset box
    juce::ComboBox ampModelCombo;
    juce::Label    ampModelLabel;
    std::unique_ptr<ComboBoxAttachment> ampModelAttachment;

    // RIG page (page 6): effect routing
    RoutingView rigView { audioProcessor };

    // Fixed credit line in the footer (click opens the Facebook page)
    juce::Rectangle<int> creditBounds;
    bool creditHover = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MEDUSAAudioProcessorEditor)
};
