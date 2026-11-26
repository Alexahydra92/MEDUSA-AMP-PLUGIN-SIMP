#include "PluginEditor.h"
#include "MedusaPaths.h"
#include <cmath>
#include <functional>
#include <map>
#include <set>

// StandalonePluginHolder (gives access to the AudioDeviceManager of the
// standalone app). Only needed / available in the Standalone target.
#if JucePlugin_Build_Standalone
 #if defined(__has_include)
  #if __has_include(<juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>)
   #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
  #endif
 #endif
#endif

namespace
{
    // MEDUSA palette - matte black hardware, red accent (brand colour kept)
    const juce::Colour backgroundColour { 0xff0b0c0f };
    const juce::Colour panelColour      { 0xff17181d };
    const juce::Colour panelDark        { 0xff101114 };
    const juce::Colour lineColour       { 0xff262930 };
    const juce::Colour accentColour     { 0xffb52b38 };
    const juce::Colour textColour       { 0xfff2f2f3 };
    const juce::Colour mutedColour      { 0xff8d909a };
    const juce::Colour printColour      { 0xffd3d6dc };   // text printed on the faceplate

    // Artwork in the centre of the amp head (unchanged location).
    const char* const artworkPath = "D:/MEDUSA/Resources/Images/bg.jpg";

    // Light comes from the upper left; used for knob and switch shading.
    constexpr float lightX = -0.55f;
    constexpr float lightY = -0.835f;

    // Faceplate geometry shared by layout and painting
    constexpr int plateKnobFirst   = 175;   // x of first amp knob centre, from plate left
    constexpr int plateKnobSpacing = 104;   // six knobs per row
    constexpr int plateKnobSize    = 60;
    constexpr int plateRowPitch    = 80;
    constexpr int plateHeight      = 166;
    constexpr int plateJackX       = 50;
    constexpr int plateToggleX     = 820;   // centre of the power toggle

    juce::Font boldFont(float size)
    {
       #if JUCE_MAJOR_VERSION >= 8
        return juce::Font(juce::FontOptions(size, juce::Font::bold));
       #else
        return juce::Font(size, juce::Font::bold);
       #endif
    }

    // Looks for the artwork in several places so it also shows up when the
    // plugin runs on another machine / inside a DAW (not only from D:/MEDUSA).
    juce::File findArtworkFile()
    {
        juce::Array<juce::File> candidates;

        for (const auto& base : MedusaPaths::savedBases())   // user-chosen folder
        {
            candidates.add(base.getChildFile("Images/bg.jpg"));
            candidates.add(base.getChildFile("Resources/Images/bg.jpg"));
            candidates.add(base.getChildFile("bg.jpg"));
        }

        candidates.add(juce::File(artworkPath));   // original development path

        auto dir = juce::File::getSpecialLocation(
                       juce::File::currentExecutableFile).getParentDirectory();

        for (int i = 0; i < 6; ++i)               // plugin folder and its parents
        {
            candidates.add(dir.getChildFile("Resources/Images/bg.jpg"));
            candidates.add(dir.getChildFile("Images/bg.jpg"));
            candidates.add(dir.getChildFile("bg.jpg"));
            dir = dir.getParentDirectory();
        }

        candidates.add(juce::File::getSpecialLocation(
            juce::File::userDocumentsDirectory).getChildFile("MEDUSA/bg.jpg"));
        candidates.add(juce::File::getSpecialLocation(
            juce::File::commonApplicationDataDirectory).getChildFile("MEDUSA/bg.jpg"));

        for (const auto& f : candidates)
            if (f.existsAsFile())
                return f;

        return {};
    }

    void drawScrew(juce::Graphics& g, float x, float y, float slotAngle = 0.6f)
    {
        const auto r = juce::Rectangle<float>(x, y, 9.0f, 9.0f);
        const auto c = r.getCentre();

        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillEllipse(r.translated(0.0f, 0.8f));

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff80868f), r.getX(), r.getY(),
            juce::Colour(0xff23262c), r.getRight(), r.getBottom(), false));
        g.fillEllipse(r);

        g.setColour(juce::Colour(0xff0a0b0d));
        g.drawEllipse(r, 0.8f);

        const float dx = std::cos(slotAngle) * 3.2f;
        const float dy = std::sin(slotAngle) * 3.2f;
        g.setColour(juce::Colour(0xff0d0e11));
        g.drawLine(c.x - dx, c.y - dy, c.x + dx, c.y + dy, 1.4f);
    }
}

namespace
{
    const char* const kCreditText = "Developed By Alexa Hydra";
    const char* const kCreditUrl  = "https://www.facebook.com/hydraalexa";
}

// =============================================================================
// Look and feel
// =============================================================================
MedusaLookAndFeel::MedusaLookAndFeel()
{
    setColour(juce::Slider::textBoxTextColourId, textColour);
    setColour(juce::Slider::textBoxBackgroundColourId,
              juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId,
              juce::Colours::transparentBlack);

    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff15161b));
    setColour(juce::PopupMenu::textColourId, textColour);
    setColour(juce::PopupMenu::headerTextColourId, accentColour.brighter(0.3f));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accentColour);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

// Popup menus: small font, 22 px rows, one column, width capped. Long IR names
// are cut with "..." instead of making the menu wider than the window.
juce::Font MedusaLookAndFeel::getPopupMenuFont()
{
   #if JUCE_MAJOR_VERSION >= 8
    return juce::Font(juce::FontOptions(12.0f));
   #else
    return juce::Font(12.0f);
   #endif
}

void MedusaLookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator,
                                                  int standardMenuItemHeight,
                                                  int& idealWidth, int& idealHeight)
{
    juce::LookAndFeel_V4::getIdealPopupMenuItemSize(text, isSeparator, standardMenuItemHeight,
                                                    idealWidth, idealHeight);

    if (! isSeparator)
    {
        idealWidth  = juce::jmin(idealWidth, 280);
        idealHeight = juce::jmin(idealHeight, 20);
    }
}

juce::PopupMenu::Options MedusaLookAndFeel::getOptionsForComboBoxPopupMenu(juce::ComboBox& box,
                                                                           juce::Label&)
{
    return juce::PopupMenu::Options()
               .withTargetComponent(&box)
               .withItemThatMustBeVisible(box.getSelectedId())
               .withInitiallySelectedItem(box.getSelectedId())
               .withMinimumWidth(box.getWidth())
               .withMaximumNumColumns(1)
               .withStandardItemHeight(20);
}

int MedusaLookAndFeel::getSliderThumbRadius(juce::Slider& slider)
{
    if (slider.getName() == "eq")
        return 21;                       // half of the 40 px fader cap + 1

    return juce::LookAndFeel_V4::getSliderThumbRadius(slider);
}

void MedusaLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float minSliderPos, float maxSliderPos,
                                         const juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (slider.getName() != "eq" || style != juce::Slider::LinearVertical)
    {
        juce::LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos,
                                               minSliderPos, maxSliderPos, style, slider);
        return;
    }

    const bool lit = (bool) slider.getProperties().getWithDefault("lit", false);
    const float cx = (float) x + (float) width * 0.5f;

    // slot
    const juce::Rectangle<float> slot(cx - 9.0f, (float) y, 18.0f, (float) height);

    g.setColour(juce::Colour(0x30ffffff));
    g.fillRoundedRectangle(slot.expanded(1.5f), 9.0f);

    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff010101), slot.getX(), 0.0f,
                                           juce::Colour(0xff17181a), slot.getRight(), 0.0f, false));
    g.fillRoundedRectangle(slot, 8.0f);

    // fader cap
    const juce::Rectangle<float> cap(cx - 15.0f, sliderPos - 20.0f, 30.0f, 40.0f);

    if (lit)
    {
        for (int i = 4; i >= 1; --i)
        {
            g.setColour(juce::Colours::white.withAlpha(0.045f * (float) (5 - i)));
            g.fillRoundedRectangle(cap.expanded((float) i * 2.6f), 6.0f + (float) i * 2.0f);
        }
    }

    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff4a4c50), 0.0f, cap.getY(),
                                           juce::Colour(0xff0d0e10), 0.0f, cap.getBottom(), false));
    g.fillRoundedRectangle(cap, 5.0f);
    g.setColour(juce::Colour(0xff000000));
    g.drawRoundedRectangle(cap, 5.0f, 1.2f);

    const auto window = cap.reduced(5.0f, 7.0f);

    if (lit)
    {
        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.fillRoundedRectangle(window.expanded(2.0f), 5.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffffffff), window.getCentreX(), window.getCentreY(),
                                               juce::Colour(0xffcfd2d6), window.getX(), window.getY(), true));
    }
    else
    {
        g.setColour(juce::Colour(0xff5a5d61));
    }

    g.fillRoundedRectangle(window, 3.5f);
}

void MedusaLookAndFeel::drawRotarySlider(
    juce::Graphics& g, int x, int y, int width, int height,
    float pos, float startAngle, float endAngle, juce::Slider& slider)
{
    const auto area = juce::Rectangle<float>((float) x, (float) y,
                                             (float) width, (float) height)
                          .reduced(2.0f);

    const float radius = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
    const auto centre = area.getCentre();
    const float cx = centre.x;
    const float cy = centre.y;
    const float angle = startAngle + pos * (endAngle - startAngle);

    // "ampKnob" = amp-style knob with a printed 0-10 scale (faceplate).
    const bool ampStyle =
        (bool) slider.getProperties().getWithDefault("ampKnob", false);

    // "dotKnob" = compact faceplate knob: ring of dots instead of numerals.
    const bool dotStyle =
        (bool) slider.getProperties().getWithDefault("dotKnob", false);
    const bool plateStyle = ampStyle || dotStyle;

    auto polar = [cx, cy](float a, float r)
    {
        return juce::Point<float>(cx + std::sin(a) * r, cy - std::cos(a) * r);
    };

    float bodyR;

    if (ampStyle)
    {
        // Printed scale: numerals 0..10 with small tick marks
        g.setFont(boldFont(7.5f));

        for (int i = 0; i <= 10; ++i)
        {
            const float t = (float) i / 10.0f;
            const float a = startAngle + t * (endAngle - startAngle);

            g.setColour(printColour.withAlpha(0.85f));
            g.drawText(juce::String(i),
                       juce::Rectangle<float>(14.0f, 9.0f)
                           .withCentre(polar(a, radius - 5.0f)),
                       juce::Justification::centred, false);

            g.setColour(printColour.withAlpha(0.6f));
            g.drawLine(juce::Line<float>(polar(a, radius - 12.5f),
                                         polar(a, radius - 10.0f)), 1.0f);
        }

        bodyR = radius - 17.0f;
    }
    else if (dotStyle)
    {
        for (int i = 0; i <= 10; ++i)
        {
            const float t = (float) i / 10.0f;
            const float a = startAngle + t * (endAngle - startAngle);
            const bool lit = t <= pos + 0.001f;
            const auto dp = polar(a, radius - 2.5f);

            g.setColour(lit ? printColour.withAlpha(0.95f) : printColour.withAlpha(0.38f));
            g.fillEllipse(dp.x - 1.3f, dp.y - 1.3f, 2.6f, 2.6f);
        }

        bodyR = radius - 8.0f;
    }
    else
    {
        // Modern knob: illuminated value arc around the body
        const float arcR = radius - 2.5f;

        // Optional per-knob arc colour (used by the pedals)
        const juce::String arcProp = slider.getProperties()["arcColour"].toString();
        const juce::Colour arc = arcProp.isNotEmpty() ? juce::Colour::fromString(arcProp)
                                                      : accentColour;

        juce::Path track;
        track.addCentredArc(cx, cy, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour(juce::Colour(0xff2a2d34));
        g.strokePath(track, juce::PathStrokeType(
            2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (pos > 0.001f)
        {
            juce::Path value;
            value.addCentredArc(cx, cy, arcR, arcR, 0.0f, startAngle, angle, true);

            g.setColour(arc.withAlpha(0.28f));
            g.strokePath(value, juce::PathStrokeType(
                6.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            g.setColour(arc.brighter(0.25f));
            g.strokePath(value, juce::PathStrokeType(
                2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        bodyR = arcR - (radius < 28.0f ? 3.5f : 4.5f);
    }

    const bool smallBody = bodyR < 24.0f;

    // Soft contact shadow
    for (int i = 0; i < 4; ++i)
    {
        const float grow = (float) i * 1.4f;
        g.setColour(juce::Colours::black.withAlpha(0.20f));
        g.fillEllipse(cx - bodyR - grow, cy - bodyR - grow + 3.0f,
                      (bodyR + grow) * 2.0f, (bodyR + grow) * 2.0f);
    }

    // Base disc
    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff4a4d55), cx + lightX * bodyR, cy + lightY * bodyR,
        juce::Colour(0xff0b0c0e), cx - lightX * bodyR, cy - lightY * bodyR,
        false));
    g.fillEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f);

    // Knurled grip: ridges are lit according to the angle they face
    {
        const int ridges = smallBody ? 40 : 64;
        const float inner = bodyR * 0.80f;
        const float outer = bodyR * 0.985f;

        for (int i = 0; i < ridges; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::twoPi
                            / (float) ridges;

            const float dot = std::sin(a) * lightX + (-std::cos(a)) * lightY;
            const float b = 0.10f + 0.36f * juce::jmax(0.0f, dot)
                          + 0.04f * std::abs(dot);

            g.setColour(juce::Colour::fromHSV(0.62f, 0.05f, b, 1.0f));
            g.drawLine(juce::Line<float>(polar(a, inner), polar(a, outer)),
                       smallBody ? 1.2f : 1.6f);
        }
    }

    g.setColour(juce::Colour(0xff7a808c).withAlpha(0.55f));
    g.drawEllipse(cx - bodyR, cy - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

    // Machined aluminium top cap with anisotropic highlight
    const float capR = bodyR * 0.74f;

    g.setColour(juce::Colour(0xff050506));
    g.fillEllipse(cx - capR - 1.2f, cy - capR - 1.2f,
                  (capR + 1.2f) * 2.0f, (capR + 1.2f) * 2.0f);

    {
        const int wedges = smallBody ? 36 : 72;
        const float step = juce::MathConstants<float>::twoPi / (float) wedges;

        for (int k = 0; k < wedges; ++k)
        {
            const float a0 = (float) k * step;
            const float a1 = a0 + step * 1.05f;
            const float mid = (a0 + a1) * 0.5f;

            const float dot = std::sin(mid) * lightX + (-std::cos(mid)) * lightY;
            const float jitter = (float) ((k * 37) % 11) / 11.0f * 0.025f;
            const float b = juce::jlimit(
                0.0f, 1.0f, 0.17f + 0.38f * std::pow(std::abs(dot), 4.0f) + jitter);

            juce::Path wedge;
            wedge.addPieSegment(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f,
                                a0, a1, 0.0f);

            g.setColour(juce::Colour::fromHSV(0.62f, 0.05f, b, 1.0f));
            g.fillPath(wedge);
        }
    }

    // Spun-metal concentric rings
    g.setColour(juce::Colours::white.withAlpha(0.03f));
    for (float r = 1.5f; r < capR; r += (smallBody ? 2.2f : 1.7f))
        g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, 0.6f);

    // Soft specular highlight
    {
        const float hx = cx + lightX * capR * 0.6f;
        const float hy = cy + lightY * capR * 0.6f;

        g.setGradientFill(juce::ColourGradient(
            juce::Colours::white.withAlpha(0.15f), hx, hy,
            juce::Colours::white.withAlpha(0.0f), hx + capR * 0.95f, hy, true));
        g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
    }

    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f, 1.0f);

    // Pointer (amp knobs: the line runs over the cap and the grip)
    const auto p1 = polar(angle, plateStyle ? capR * 0.12f : capR * 0.30f);
    const auto p2 = polar(angle, plateStyle ? bodyR * 0.95f : capR * 0.93f);
    const float pointerWidth = smallBody ? 2.0f : 2.6f;

    juce::Path pointer;
    pointer.startNewSubPath(p1);
    pointer.lineTo(p2);

    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.strokePath(pointer,
                 juce::PathStrokeType(pointerWidth + 1.2f,
                                      juce::PathStrokeType::curved,
                                      juce::PathStrokeType::rounded),
                 juce::AffineTransform::translation(0.6f, 0.9f));

    g.setColour(juce::Colour(0xfff6f3ec));
    g.strokePath(pointer,
                 juce::PathStrokeType(pointerWidth,
                                      juce::PathStrokeType::curved,
                                      juce::PathStrokeType::rounded));
}

void MedusaLookAndFeel::drawButtonBackground(
    juce::Graphics& g, juce::Button& button, const juce::Colour& bg,
    bool highlighted, bool down)
{
    auto b = button.getLocalBounds().toFloat();

    // Flat underlined navigation tabs
    if (button.getRadioGroupId() == 1001)
    {
        auto underline = b.removeFromBottom(3.0f).reduced(12.0f, 0.0f);

        if (button.getToggleState())
        {
            g.setColour(accentColour);
            g.fillRect(underline);
        }
        else if (highlighted)
        {
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            g.fillRect(underline);
        }
        return;
    }

    // Plain push buttons
    b = b.reduced(1.0f);
    auto fill = bg;

    if (down)             fill = fill.darker(0.2f);
    else if (highlighted) fill = fill.brighter(0.15f);

    g.setColour(fill);
    g.fillRoundedRectangle(b, 4.0f);
    g.setColour(juce::Colours::white.withAlpha(0.12f));
    g.drawRoundedRectangle(b, 4.0f, 1.0f);
}

void MedusaLookAndFeel::drawButtonText(
    juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    if (button.getRadioGroupId() == 1001)
    {
        g.setFont(boldFont(13.0f));
        g.setColour(button.getToggleState() ? textColour : mutedColour);
        g.drawText(button.getButtonText(), button.getLocalBounds(),
                   juce::Justification::centred);
        return;
    }

    g.setFont(boldFont(12.0f));
    g.setColour(textColour);
    g.drawText(button.getButtonText(), button.getLocalBounds(),
               juce::Justification::centred);
}

// =============================================================================
// LedToggle: jewel lamp + chrome toggle (ON = lever up, lamp lit)
// Drawn in an 84 x 50 design space and scaled to the component bounds.
// =============================================================================
GearButton::GearButton() : juce::Button("audioSettings")
{
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setTooltip("Audio settings");
}

void GearButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat().reduced(2.0f);
    const auto ctr = b.getCentre();
    const float R = juce::jmin(b.getWidth(), b.getHeight()) * 0.5f;

    auto polar = [ctr](float a, float r)
    {
        return juce::Point<float>(ctr.x + std::sin(a) * r, ctr.y - std::cos(a) * r);
    };

    juce::Path gear;
    const int teeth = 8;
    const float step = juce::MathConstants<float>::twoPi / (float) teeth;
    const float inner = R * 0.76f;

    for (int i = 0; i < teeth; ++i)
    {
        const float a = (float) i * step;
        const float hw = step * 0.17f;

        const auto p0 = polar(a - hw * 1.9f, inner);
        const auto p1 = polar(a - hw,        R);
        const auto p2 = polar(a + hw,        R);
        const auto p3 = polar(a + hw * 1.9f, inner);

        if (i == 0) gear.startNewSubPath(p0); else gear.lineTo(p0);
        gear.lineTo(p1);
        gear.lineTo(p2);
        gear.lineTo(p3);
    }

    gear.closeSubPath();
    gear.addEllipse(ctr.x - R * 0.33f, ctr.y - R * 0.33f, R * 0.66f, R * 0.66f);
    gear.setUsingNonZeroWinding(false);

    g.setColour((highlighted || down) ? textColour : mutedColour);
    g.fillPath(gear);
}

LedToggle::LedToggle(const juce::String& caption)
    : juce::Button(caption)
{
    setClickingTogglesState(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LedToggle::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    juce::ignoreUnused(down);

    const bool on = getToggleState();
    const auto area = getLocalBounds().toFloat();
    const float s = juce::jmin(area.getWidth() / 84.0f, area.getHeight() / 50.0f);

    if (s <= 0.0f)
        return;

    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::scale(s).translated(
        area.getCentreX() - 42.0f * s, area.getCentreY() - 25.0f * s));

    constexpr float ledX = 22.0f, ledY = 28.0f;
    constexpr float togX = 62.0f, togY = 25.0f;

    // ---- printed legends: caption above the lamp, ON above / OFF below the lever
    g.setFont(boldFont(7.5f));

    g.setColour(printColour);
    g.drawText(getButtonText(), juce::Rectangle<float>(0.0f, 0.0f, 46.0f, 9.0f),
               juce::Justification::centred, false);

    g.setColour(on ? textColour : juce::Colour(0xff626672));
    g.drawText("ON", juce::Rectangle<float>(togX - 16.0f, 0.0f, 32.0f, 9.0f),
               juce::Justification::centred, false);

    g.setColour(on ? juce::Colour(0xff626672) : textColour);
    g.drawText("OFF", juce::Rectangle<float>(togX - 16.0f, 41.0f, 32.0f, 9.0f),
               juce::Justification::centred, false);

    // ---- jewel lamp
    if (on)
    {
        for (int i = 3; i >= 1; --i)
        {
            const float r = 9.0f + (float) i * 2.6f;
            g.setColour(juce::Colour(0xffff2a35).withAlpha(0.07f));
            g.fillEllipse(ledX - r, ledY - r, r * 2.0f, r * 2.0f);
        }
    }

    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillEllipse(ledX - 11.5f, ledY - 10.3f, 23.0f, 23.0f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xfff2f4f8), ledX - 8.0f, ledY - 9.0f,
        juce::Colour(0xff3a3e46), ledX + 8.0f, ledY + 9.0f, false));
    g.fillEllipse(ledX - 11.5f, ledY - 11.5f, 23.0f, 23.0f);

    g.setColour(juce::Colour(0xff0c0d10));
    g.fillEllipse(ledX - 9.3f, ledY - 9.3f, 18.6f, 18.6f);

    if (on)
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xffff8f94), ledX - 2.5f, ledY - 3.0f,
            juce::Colour(0xffb30f1d), ledX + 8.0f, ledY + 8.0f, true));
    else
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff6a1018), ledX - 2.5f, ledY - 3.0f,
            juce::Colour(0xff1c0407), ledX + 8.0f, ledY + 8.0f, true));

    g.fillEllipse(ledX - 8.2f, ledY - 8.2f, 16.4f, 16.4f);

    g.setColour(juce::Colours::white.withAlpha(on ? 0.65f : 0.28f));
    g.fillEllipse(ledX - 5.0f, ledY - 6.5f, 5.5f, 3.2f);

    // ---- chrome toggle: nut
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillEllipse(togX - 10.5f, togY - 8.5f, 21.0f, 21.0f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xfff2f4f8), togX - 7.0f, togY - 8.0f,
        juce::Colour(0xff4a4e57), togX + 7.0f, togY + 8.0f, false));
    g.fillEllipse(togX - 10.0f, togY - 10.0f, 20.0f, 20.0f);

    g.setColour(juce::Colour(0xff15171b));
    g.drawEllipse(togX - 10.0f, togY - 10.0f, 20.0f, 20.0f, 1.0f);

    g.setColour(juce::Colour(0xff0d0e11));
    g.fillEllipse(togX - 6.0f, togY - 6.0f, 12.0f, 12.0f);

    if (highlighted)
    {
        g.setColour(accentColour.brighter(0.4f).withAlpha(0.8f));
        g.drawEllipse(togX - 11.5f, togY - 11.5f, 23.0f, 23.0f, 1.2f);
    }

    // ---- chrome toggle: lever (up = ON, down = OFF)
    const float tipY = on ? togY - 11.0f : togY + 11.0f;
    const juce::Line<float> lever(togX, togY, togX, tipY);

    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawLine(togX + 1.2f, togY + 1.6f, togX + 1.2f, tipY + 1.6f, 5.0f);

    g.setColour(juce::Colour(0xff2a2d34));
    g.drawLine(lever, 5.0f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xfff4f5f7), togX - 2.0f, togY,
        juce::Colour(0xff7d828c), togX + 2.0f, togY, false));
    g.drawLine(lever, 3.4f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xffffffff), togX - 2.0f, tipY - 3.0f,
        juce::Colour(0xff6c717b), togX + 3.0f, tipY + 4.0f, false));
    g.fillEllipse(togX - 4.2f, tipY - 4.2f, 8.4f, 8.4f);

    g.setColour(juce::Colour(0xff2a2d34));
    g.drawEllipse(togX - 4.2f, tipY - 4.2f, 8.4f, 8.4f, 0.8f);
}

namespace
{
    // Every Presets folder that contains *.xml files (sub-folders included).
    // All of them are read and merged, so it does not matter which copy
    // (source folder, build folder, Documents ...) the new presets were put in.
    juce::Array<juce::File> findPresetFolders()
    {
        juce::Array<juce::File> candidates;

        for (const auto& base : MedusaPaths::savedBases())   // user-chosen folder
        {
            candidates.add(base.getChildFile("Presets"));
            candidates.add(base.getChildFile("Resources/Presets"));
        }

        candidates.add(juce::File("D:/MEDUSA/Source/Presets"));   // development path

        auto dir = juce::File::getSpecialLocation(
                       juce::File::currentExecutableFile).getParentDirectory();

        for (int i = 0; i < 6; ++i)               // plugin folder and its parents
        {
            candidates.add(dir.getChildFile("Presets"));
            candidates.add(dir.getChildFile("Source/Presets"));
            dir = dir.getParentDirectory();
        }

        candidates.add(juce::File::getSpecialLocation(
            juce::File::userDocumentsDirectory).getChildFile("MEDUSA/Presets"));
        candidates.add(juce::File::getSpecialLocation(
            juce::File::commonApplicationDataDirectory).getChildFile("MEDUSA/Presets"));

        juce::Array<juce::File> found;

        for (const auto& f : candidates)
        {
            if (! f.isDirectory() || found.contains(f))
                continue;

            juce::Array<juce::File> files;
            f.findChildFiles(files, juce::File::findFiles, true, "*.xml");

            if (! files.isEmpty())
                found.add(f);
        }

        return found;
    }
}

namespace
{
    // Shown as greyed-out lines at the top of the preset menu (diagnostics).
    juce::String presetStatusText;
    juce::String presetHintText;
    juce::String presetSkipReport;      // files that could not be read, and why
    juce::String presetFoldersReport;   // folders that were scanned

    // XML attribute / element text -> number ("true"/"false" accepted for switches)
    bool presetXmlNumber(const juce::String& text, float& out)
    {
        const auto t = text.trim();

        if (t.equalsIgnoreCase("true") || t.equalsIgnoreCase("on"))  { out = 1.0f; return true; }
        if (t.equalsIgnoreCase("false") || t.equalsIgnoreCase("off")) { out = 0.0f; return true; }

        if (t.isNotEmpty() && t.containsOnly("0123456789.-+eE"))
        {
            out = t.getFloatValue();
            return true;
        }

        return false;
    }

    // Collects (parameter id, text) pairs from any of these XML layouts:
    //   <PARAM id="gain" value="5"/>                (JUCE APVTS state)
    //   <Param name="gain" value="5"/>
    //   <gain value="5"/>   or   <gain>5</gain>
    //   <Preset gain="5" drive="7" .../>            (flat attributes)
    // Containers such as <Parameters> / <Params> are searched recursively.
    void presetCollectXml(const juce::XmlElement& e, bool isRoot,
                          std::vector<std::pair<juce::String, juce::String>>& out)
    {
        static const juce::StringArray metaKeys { "name", "category", "order", "description", "author",
                                                  "tags", "version", "id", "presetname", "date", "comment" };

        if (isRoot)
        {
            for (int i = 0; i < e.getNumAttributes(); ++i)
                if (! metaKeys.contains(e.getAttributeName(i), true))
                    out.emplace_back(e.getAttributeName(i), e.getAttributeValue(i));
        }
        else
        {
            juce::String id;

            for (const char* a : { "id", "paramID", "param", "name" })
                if (id.isEmpty())
                    id = e.getStringAttribute(a);

            if (id.isNotEmpty() && e.hasAttribute("value"))
            {
                out.emplace_back(id, e.getStringAttribute("value"));
                return;
            }

            if (e.getNumChildElements() == 0)
            {
                if (metaKeys.contains(e.getTagName(), true))
                    return;

                if (e.hasAttribute("value"))
                    out.emplace_back(e.getTagName(), e.getStringAttribute("value"));
                else if (e.getAllSubText().trim().isNotEmpty())
                    out.emplace_back(e.getTagName(), e.getAllSubText());

                return;
            }
        }

        for (auto* child : e.getChildIterator())
            presetCollectXml(*child, false, out);
    }

    // Text of a meta value: attribute on the root or a child element <name>..</name>
    juce::String presetXmlMeta(const juce::XmlElement& root, const char* key)
    {
        if (root.hasAttribute(key))
            return root.getStringAttribute(key);

        if (auto* c = root.getChildByName(key))
            return c->getAllSubText().trim();

        return {};
    }

    // Neural DSP "Archetype" presets (binary JUCE ValueTree, PARAM id/value children)
    // -> MEDUSA parameters. Approximate: amp channel is picked from ampType
    // (0 clean, 1 rhythm, 2 lead); knobs 0..1 are scaled to MEDUSA's ranges.
    void presetConvertArchetype(const std::map<juce::String, double>& m,
                                std::vector<std::pair<juce::String, juce::String>>& out,
                                const juce::String& prefixOverride = {})
    {
        auto get = [&](const juce::String& k, double d = 0.0)
        {
            const auto it = m.find(k);
            return it != m.end() ? it->second : d;
        };

        auto add = [&](const char* id, double v) { out.emplace_back(id, juce::String(v, 4)); };
        auto lim = [](double v, double lo, double hi) { return juce::jlimit(lo, hi, v); };

        const int amp = juce::jlimit(0, 2, (int) std::lround(get("ampType", 2.0)));
        const juce::String p = prefixOverride.isNotEmpty() ? prefixOverride
                             : amp == 0 ? "cleanAmp" : amp == 1 ? "rhythmAmp" : "leadAmp";
        auto a = [&](const char* s, double d = 0.5) { return get(p + s, d); };

        const bool fx      = get("fxActive", 1.0) > 0.5;
        const bool pedals  = get("pedalsActive", 1.0) > 0.5;

        // amp model: clean -> LAB CLEAN, rhythm -> DJENT TIGHT, lead -> MODERN HG
        add("ampModel", amp == 0 ? 0.0 : amp == 1 ? 5.0 : 4.0);

        // input / gate / amp
        add("inputLevel", lim(get("inputGain"), -24.0, 12.0));
        add("gate",       lim(get("gateThreshold", -55.0), -80.0, -20.0));

        const double g = amp == 0 ? 0.1 : a("Gain");
        add("drive",    1.0 + g * 9.0);
        add("gain",     1.0 + g * 2.0);
        add("bass",     (a("Bass")   - 0.5) * 24.0);
        add("mid",      (a("Mid")    - 0.5) * 24.0);
        add("treble",   (a("Treble") - 0.5) * 24.0);
        add("presence", (a("Presence") - 0.5) * 24.0);
        add("depth",    a("Resonance"));
        add("outputLevel", lim(a("Output", 0.0) + get("outputGain"), -24.0, 6.0));

        // cabinet: cab 1 -> MIC A, cab 2 -> MIC B
        const bool cab = get("cabActive", 1.0) > 0.5;
        add("micAOn",    cab && get("cab1Active", 1.0) > 0.5 ? 1.0 : 0.0);
        add("micALevel", lim(get("cab1Level"), -24.0, 12.0));
        add("micAPan",   lim(get("cab1Pan"), -1.0, 1.0));
        add("micAPhase", get("cab1Phase") > 0.5 ? 1.0 : 0.0);
        add("micBOn",    cab && get("cab2Active", 1.0) > 0.5 ? 1.0 : 0.0);
        add("micBLevel", lim(get("cab2Level"), -24.0, 12.0));
        add("micBPan",   lim(get("cab2Pan"), -1.0, 1.0));
        add("micBPhase", get("cab2Phase") > 0.5 ? 1.0 : 0.0);

        // graphic EQ: the amp channel's 9 bands (dB)
        {
            const juce::String eqPrefix = prefixOverride.isNotEmpty() ? p.replace("Amp", "Eq")
                                        : amp == 0 ? "cleanEq" : amp == 1 ? "rhythmEq" : "leadEq";

            add("eqOn", get("eqActive", 1.0) > 0.5 && get(eqPrefix + "Active", 1.0) > 0.5 ? 1.0 : 0.0);

            for (int i = 1; i <= 9; ++i)
                out.emplace_back("eqBand" + juce::String(i),
                                 juce::String(lim(get(eqPrefix + "Band" + juce::String(i)), -12.0, 12.0), 4));
        }

        // delay (note value is not decoded: dotted eighth at the preset tempo)
        add("delayOn",       fx && get("delayActive") > 0.5 ? 1.0 : 0.0);
        add("delayTime",     lim(60000.0 / juce::jmax(40.0, get("delayTempo", 120.0)) * 0.75, 20.0, 1000.0));
        add("delayFeedback", lim(get("delayFeedback"), 0.0, 0.9));
        add("delayMix",      lim(get("delayDryWet"), 0.0, 1.0));
        add("delayTone",     lim(get("delayTone", 0.5), 0.0, 1.0));

        // reverb (time in ms -> size, high cut in Hz -> damping)
        add("reverbOn",   fx && get("reverbActive") > 0.5 ? 1.0 : 0.0);
        add("reverbSize", lim(get("reverbTime", 2000.0) / 8000.0, 0.0, 1.0));
        add("reverbDamp", lim(1.0 - get("reverbHighCut", 8000.0) / 12000.0, 0.0, 1.0));
        add("reverbMix",  lim(get("reverbDryWet"), 0.0, 1.0));

        // pedals: 2 -> overdrive, 3 -> fuzz, 5 -> chorus
        add("overdriveOn", pedals && get("pedal2Active") > 0.5 ? 1.0 : 0.0);
        add("odDrive",     get("pedal2Overdrive", 0.5));
        add("odTone",      get("pedal2Tone", 0.5));
        add("odLevel",     (get("pedal2Level", 0.5) - 0.5) * 24.0);

        add("fuzzOn",     pedals && get("pedal3Active") > 0.5 ? 1.0 : 0.0);
        add("fuzzAmount", get("pedal3Distortion", 0.5));
        add("fuzzTone",   get("pedal3Filter", 0.5));
        add("fuzzLevel",  -18.0 + get("pedal3Volume", 0.5) * 24.0);

        add("chorusOn",    pedals && get("pedal5Active") > 0.5 ? 1.0 : 0.0);
        add("chorusRate",  0.1 + get("pedal5Rate", 0.5) * 4.9);
        add("chorusDepth", get("pedal5Depth", 0.5));
        add("chorusMix",   get("pedal5Mix", 0.5));
    }

    // Neural DSP presets of any other plugin: the parameter names are unknown, so the
    // important ones are found by keywords (gain / bass / mid / treble / ...) and
    // handed to the Archetype converter under one synthetic channel name.
    bool presetConvertGeneric(const std::map<juce::String, double>& m,
                              std::vector<std::pair<juce::String, juce::String>>& out)
    {
        auto find = [&](std::initializer_list<const char*> must,
                        std::initializer_list<const char*> mustNot = {}) -> const double*
        {
            for (const auto& kv : m)
            {
                const auto k = kv.first.toLowerCase();
                bool ok = true;

                for (auto* t : must)    ok = ok && k.contains(t);
                for (auto* t : mustNot) ok = ok && ! k.contains(t);

                if (ok)
                    return &kv.second;
            }

            return nullptr;
        };

        auto knob = [](double v) { return v > 1.0 ? juce::jlimit(0.0, 1.0, v / 10.0) : v; };

        std::map<juce::String, double> syn;
        int found = 0;

        auto put = [&](const char* key, const double* v, bool asKnob)
        {
            if (v != nullptr) { syn[key] = asKnob ? knob(*v) : *v; ++found; }
        };

        const double* gain = find({ "gain" }, { "input", "output", "gate", "master", "eq", "delay", "reverb", "pedal" });

        if (gain == nullptr)
            gain = find({ "drive" }, { "pedal", "overdrive" });

        put("genAmpGain",      gain, true);
        put("genAmpBass",      find({ "bass" }, { "pedal" }), true);
        put("genAmpMid",       find({ "mid" }, { "pedal", "sweep" }), true);
        put("genAmpTreble",    find({ "treble" }, { "pedal" }), true);
        put("genAmpPresence",  find({ "presence" }), true);
        put("genAmpResonance", find({ "resonance" }), true);
        put("inputGain",       find({ "input", "gain" }), false);
        put("outputGain",      find({ "output", "gain" }), false);
        put("gateThreshold",   find({ "gate", "thresh" }), false);

        if (auto* v = find({ "delay", "mix" }))       { syn["delayDryWet"] = *v;  syn["delayActive"] = *v > 0.01 ? 1.0 : 0.0; ++found; }
        if (auto* v = find({ "delay", "feedback" }))  { syn["delayFeedback"] = *v; }
        if (auto* v = find({ "reverb", "mix" }))      { syn["reverbDryWet"] = *v; syn["reverbActive"] = *v > 0.01 ? 1.0 : 0.0; ++found; }

        if (found < 3)
            return false;

        syn["ampType"] = 2.0;
        syn["fxActive"] = 1.0;
        presetConvertArchetype(syn, out, "genAmp");
        return true;
    }

    bool presetNumber(const juce::var& v, float& out)
    {
        juce::var x = v;

        if (auto* o = x.getDynamicObject())          // { "value": 5 }
        {
            if (! o->hasProperty("value"))
                return false;

            x = o->getProperty("value");
        }

        if (x.isDouble() || x.isInt() || x.isInt64() || x.isBool())
        {
            out = (float) (double) x;
            return true;
        }

        if (x.isString())
        {
            const auto t = x.toString().trim();

            if (t.isNotEmpty() && t.containsOnly("0123456789.-+eE"))
            {
                out = t.getFloatValue();
                return true;
            }
        }

        return false;
    }
}

void MEDUSAAudioProcessorEditor::loadPresetList()
{
    presetList.clear();
    presetStatusText = {};
    presetHintText = {};
    presetSkipReport = {};
    presetFoldersReport = {};

    // parameter IDs by lower-case name (so "Gain" / "gain" both work)
    std::map<juce::String, juce::String> idMap;

    for (auto* p : audioProcessor.getParameters())
        if (auto* pid = dynamic_cast<juce::AudioProcessorParameterWithID*>(p))
            idMap[pid->paramID.toLowerCase()] = pid->paramID;

    const auto folders = findPresetFolders();

    if (! folders.isEmpty())
    {
        juce::Array<juce::File> files;

        for (const auto& folder : folders)
        {
            juce::Array<juce::File> inFolder;
            folder.findChildFiles(inFolder, juce::File::findFiles, true, "*.xml");

            for (const auto& f : inFolder)
                files.addIfNotAlreadyThere(f);
        }

        files.sort();

        for (const auto& folder : folders)
            presetFoldersReport << "scanned: " << folder.getFullPathName() << "\n";

        presetFoldersReport << (int) files.size() << " .xml files found\n";

        int skipped = 0;

        // Adds one preset from raw (parameter id, text) pairs; false if nothing usable.
        auto addPresetRaw = [&](juce::String name, juce::String category, int order,
                                const std::vector<std::pair<juce::String, juce::String>>& raw,
                                const juce::File& f) -> bool
        {
            PresetEntry e;
            e.file = f.getFullPathName();

            for (const auto& kv : raw)
            {
                const auto it = idMap.find(kv.first.toLowerCase());
                float value = 0.0f;

                if (it == idMap.end())
                    e.warnings.add("unknown key: " + kv.first);
                else if (presetXmlNumber(kv.second, value))
                {
                    const auto range = audioProcessor.parameters.getParameterRange(it->second);

                    if (value < range.start - 0.001f || value > range.end + 0.001f)
                        e.warnings.add(kv.first + " = " + juce::String(value) + " is outside "
                                       + juce::String(range.start) + " .. " + juce::String(range.end)
                                       + " (clamped)");

                    e.values.emplace_back(it->second, value);
                }
                else
                    e.warnings.add(kv.first + ": not a number");
            }

            if (e.values.empty())
            {
                if (presetHintText.isEmpty())
                {
                    juce::StringArray keys;

                    for (const auto& kv : raw)
                        if (keys.size() < 6)
                            keys.add(kv.first);

                    presetHintText = f.getFileName() + " keys: " + keys.joinIntoString(", ");
                }

                return false;
            }

            if (name.trim().isEmpty())
                name = f.getFileNameWithoutExtension();

            // No category in the file: use the sub-folder name (Artists, Factory, User ...).
            // Files directly in the Presets folder (Default.xml ...) go to INIT.
            if (category.trim().isEmpty())
            {
                const auto parent = f.getParentDirectory();
                category = folders.contains(parent) ? juce::String("INIT") : parent.getFileName();
            }

            e.name     = name.trim();
            e.category = category.trim().toUpperCase();
            e.order    = order;

            if (e.category.isEmpty())
                e.category = "USER";

            for (auto& old : presetList)
            {
                if (old.category == e.category && old.name.equalsIgnoreCase(e.name))
                {
                    if (juce::File(e.file).getLastModificationTime()
                            > juce::File(old.file).getLastModificationTime())
                        old = std::move(e);

                    return true;
                }
            }

            presetList.push_back(std::move(e));
            return true;
        };

        // One XML element (text XML preset).
        auto addPresetXml = [&](const juce::XmlElement& root, const juce::File& f) -> bool
        {
            std::vector<std::pair<juce::String, juce::String>> raw;
            presetCollectXml(root, true, raw);

            juce::String name = presetXmlMeta(root, "name");

            if (name.isEmpty())
                name = presetXmlMeta(root, "presetName");

            const auto orderText = presetXmlMeta(root, "order");

            return addPresetRaw(name, presetXmlMeta(root, "category"),
                                orderText.isNotEmpty() ? orderText.getIntValue() : 1000, raw, f);
        };

        // Binary JUCE ValueTree preset (Neural DSP files saved as .xml).
        auto addPresetBinary = [&](const juce::File& f) -> bool
        {
            juce::MemoryBlock mb;

            if (! f.loadFileAsData(mb) || mb.getSize() < 8)
            {
                presetSkipReport << f.getFullPathName() << "\n    empty or unreadable file\n";
                return false;
            }

            auto tree = juce::ValueTree::readFromData(mb.getData(), mb.getSize());

            if (! tree.isValid())
                tree = juce::ValueTree::readFromGZIPData(mb.getData(), mb.getSize());

            if (! tree.isValid())
            {
                presetSkipReport << f.getFullPathName()
                                 << "\n    not XML text and not a JUCE ValueTree file\n";
                return false;
            }

            std::map<juce::String, double> values;
            std::vector<std::pair<juce::String, juce::String>> raw;

            // PARAM-like children anywhere in the tree (id + value)
            std::function<void(const juce::ValueTree&)> walk = [&](const juce::ValueTree& t)
            {
                for (int i = 0; i < t.getNumChildren(); ++i)
                {
                    const auto child = t.getChild(i);
                    auto id = child["id"].toString();

                    if (id.isEmpty())
                        id = child["name"].toString();

                    if (id.isNotEmpty() && child.hasProperty("value"))
                    {
                        const auto v = child["value"];

                        if (v.isDouble() || v.isInt() || v.isInt64() || v.isBool())
                        {
                            values[id] = (double) v;
                            raw.emplace_back(id, v.toString());
                        }
                    }

                    walk(child);
                }
            };

            walk(tree);

            if (values.empty())
            {
                presetSkipReport << f.getFullPathName() << "\n    ValueTree type \"" << tree.getType().toString()
                                 << "\" has no id/value parameters\n";
                return false;
            }

            bool converted = false;

            if (values.count("ampType") > 0)              // Archetype -> MEDUSA
            {
                raw.clear();
                presetConvertArchetype(values, raw);
                converted = true;
            }
            else
            {
                // "<prefix>Bass" + "<prefix>Treble" pair: the loudest channel wins
                juce::String bestPrefix;
                double bestGain = -1.0;

                for (const auto& kv : values)
                {
                    if (! kv.first.endsWith("Bass"))
                        continue;

                    const auto prefix = kv.first.dropLastCharacters(4);

                    if (values.count(prefix + "Treble") == 0)
                        continue;

                    const auto g = values.count(prefix + "Gain") > 0 ? values[prefix + "Gain"] : 0.0;

                    if (g > bestGain)
                    {
                        bestGain = g;
                        bestPrefix = prefix;
                    }
                }

                if (bestPrefix.isNotEmpty())
                {
                    raw.clear();
                    presetConvertArchetype(values, raw, bestPrefix);
                    converted = true;
                }
                else
                {
                    std::vector<std::pair<juce::String, juce::String>> generic;

                    if (presetConvertGeneric(values, generic))
                    {
                        raw = std::move(generic);
                        converted = true;
                    }
                }
            }

            auto name = tree["presetNameProp"].toString();

            if (name.isEmpty()) name = tree["presetName"].toString();
            if (name.isEmpty()) name = tree["name"].toString();

            const bool ok = addPresetRaw(name, {}, 1000, raw, f);

            if (! ok)
            {
                juce::StringArray keys;

                for (const auto& kv : values)
                    if (keys.size() < 40)
                        keys.add(kv.first);

                presetSkipReport << f.getFullPathName() << "\n    "
                                 << (converted ? "converted but nothing usable" : "unknown parameter names")
                                 << ". Tree type: " << tree.getType().toString()
                                 << ". First keys: " << keys.joinIntoString(", ") << "\n";
            }

            return ok;
        };

        for (const auto& f : files)
        {
            std::unique_ptr<juce::XmlElement> xml(juce::XmlDocument::parse(f));
            bool any = false;

            if (xml != nullptr)
            {
                if (xml->hasTagName("presets") || xml->hasTagName("Presets"))   // <Presets><Preset .../>...</Presets>
                {
                    for (auto* item : xml->getChildIterator())
                        any = addPresetXml(*item, f) || any;
                }
                else
                {
                    any = addPresetXml(*xml, f);
                }
            }
            else
            {
                any = addPresetBinary(f);
            }

            if (! any)
            {
                ++skipped;

                if (xml != nullptr && ! presetSkipReport.contains(f.getFullPathName()))
                    presetSkipReport << f.getFullPathName() << "\n    XML has no known parameter names\n";

                if (presetHintText.isEmpty())
                    presetHintText = f.getFileName() + (xml == nullptr ? ": not a readable preset"
                                                                       : ": no known parameter names");
            }
        }

        presetStatusText = juce::String((int) presetList.size()) + " presets from "
                         + juce::String(folders.size()) + " folder(s)";

        if (skipped > 0)
            presetStatusText += "  (" + juce::String(skipped) + " files skipped)";
    }
    else
    {
        presetStatusText = "Presets folder not found";
    }

    // Fixed category order first (INIT on top, USER last, others A-Z in between),
    // then the "order" value of the preset, then the name (natural sort, so
    // "Preset 2" comes before "Preset 10").
    auto categoryRank = [](const juce::String& c) -> int
    {
        static const char* const known[] = {
            "INIT", "DJENT RHYTHM", "LEAD", "CLEAN / AMBIENT", "WIDE / STEREO", "DETUNED" };

        for (int i = 0; i < (int) (sizeof(known) / sizeof(known[0])); ++i)
            if (c == known[i])
                return i;

        return c == "USER" ? 1000 : 100;
    };

    std::stable_sort(presetList.begin(), presetList.end(),
                     [&categoryRank](const PresetEntry& a, const PresetEntry& b)
                     {
                         const int ra = categoryRank(a.category);
                         const int rb = categoryRank(b.category);

                         if (ra != rb)                 return ra < rb;
                         if (a.category != b.category) return a.category.compareNatural(b.category) < 0;
                         if (a.order != b.order)       return a.order < b.order;
                         return a.name.compareNatural(b.name) < 0;
                     });

    // Remove duplicates (same category + same name): the first one wins.
    {
        std::vector<PresetEntry> unique;

        for (auto& p : presetList)
        {
            bool duplicate = false;

            for (const auto& u : unique)
                if (u.category == p.category && u.name.equalsIgnoreCase(p.name))
                {
                    duplicate = true;
                    break;
                }

            if (! duplicate)
                unique.push_back(std::move(p));
        }

        presetList = std::move(unique);
    }

    // Report: which presets have keys the amp does not know, or values out of range.
    {
        juce::String report;
        int bad = 0;

        for (const auto& p : presetList)
        {
            if (p.warnings.isEmpty())
                continue;

            ++bad;
            report << p.category << " / " << p.name << "   (" << p.file << ")\n";

            for (const auto& w : p.warnings)
                report << "    " << w << "\n";
        }

        report = juce::String((int) presetList.size()) + " presets, " + juce::String(bad)
               + " with problems\n\n" + presetFoldersReport + "\n"
               + (presetSkipReport.isNotEmpty() ? "NOT READ:\n" + presetSkipReport + "\n" : juce::String())
               + report;

        if (presetSkipReport.isNotEmpty())
            presetHintText = "some files were not read - see preset_report.txt";

        const auto rf = MedusaPaths::configFile().getSiblingFile("preset_report.txt");
        rf.getParentDirectory().createDirectory();
        rf.replaceWithText(report);

        if (bad > 0)
            presetHintText = juce::String(bad) + " presets have unmatched keys - see preset_report.txt";
    }
}

void MEDUSAAudioProcessorEditor::showPresetMenu()
{
    loadPresetList();   // picks up files added while the plugin is open

    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);

    // Layout: INIT presets sit directly at the top, every other category is
    // one sub-menu (so the list stays short however many presets there are).
    {
        bool anyInit = false;

        for (int i = 0; i < (int) presetList.size(); ++i)
        {
            const auto& p = presetList[(size_t) i];

            if (p.category == "INIT")
            {
                menu.addItem(i + 1, p.name, true, currentPresetName == p.name);
                anyInit = true;
            }
        }

        if (anyInit)
            menu.addSeparator();

        int i = 0;

        while (i < (int) presetList.size())
        {
            const juce::String category = presetList[(size_t) i].category;

            if (category == "INIT")
            {
                ++i;
                continue;
            }

            juce::PopupMenu sub;
            sub.setLookAndFeel(&lookAndFeel);

            bool hasCurrent = false;
            int count = 0;

            for (; i < (int) presetList.size() && presetList[(size_t) i].category == category; ++i)
            {
                const auto& p = presetList[(size_t) i];
                const bool isCurrent = currentPresetName == p.name;

                sub.addItem(i + 1, p.name, true, isCurrent);
                hasCurrent = hasCurrent || isCurrent;
                ++count;
            }

            menu.addSubMenu(category + "  (" + juce::String(count) + ")", sub, true, nullptr, hasCurrent);
        }
    }

    if (presetList.empty())
    {
        menu.addItem(100001, "(no presets found)", false, false);
        menu.addItem(100002, "put .xml presets in  D:\\MEDUSA\\Source\\Presets", false, false);

        if (presetSkipReport.isNotEmpty())
            menu.addItem(100003, "some files could not be read - see preset_report.txt", false, false);
    }

    juce::Component::SafePointer<MEDUSAAudioProcessorEditor> safeThis(this);

    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetScreenArea(localAreaToGlobal(presetBounds))
            .withMinimumWidth(juce::jmin(presetBounds.getWidth(), 220))
            .withMaximumNumColumns(1)
            .withStandardItemHeight(20),
        [safeThis](int result)
        {
            if (safeThis != nullptr && result > 0)
                safeThis->applyPreset(result - 1);
        });
}

void MEDUSAAudioProcessorEditor::applyPreset(int index)
{
    if (index < 0 || index >= (int) presetList.size())
        return;

    const auto& p = presetList[(size_t) index];
    auto& apvts = audioProcessor.parameters;

    // A preset defines the whole sound: everything it does not mention goes back
    // to its default (pedals off, etc.). Routing / hardware settings stay as they are.
    {
        std::set<juce::String> given;

        for (const auto& kv : p.values)
            given.insert(kv.first);

        for (auto* ap : audioProcessor.getParameters())
        {
            auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(ap);

            if (withId == nullptr || given.count(withId->paramID) > 0)
                continue;

            const auto& id = withId->paramID;

            if (id == "inputOn" || id == "preampOn" || id == "inputSource"
                || id == "tunerRef" || id == "tunerMute" || id.startsWith("mic")
                || id.startsWith("route"))
                continue;

            ap->setValueNotifyingHost(ap->getDefaultValue());
        }
    }

    for (const auto& kv : p.values)
        if (auto* param = apvts.getParameter(kv.first))
            param->setValueNotifyingHost(
                juce::jlimit(0.0f, 1.0f, param->convertTo0to1(kv.second)));

    currentPresetName = p.name;
    apvts.state.setProperty("presetName", currentPresetName, nullptr);

    updateReadouts();
    repaint();
}

// -----------------------------------------------------------------------------
// Valve tube: glass envelope with a ladder of rungs that heat up orange.
// Small tubes glow dimmer (like the preamp valves in the reference).
// -----------------------------------------------------------------------------
void MEDUSAAudioProcessorEditor::drawTube(
    juce::Graphics& g, juce::Rectangle<float> b, float glow, bool smallTube) const
{
    if (b.isEmpty())
        return;

    glow = juce::jlimit(0.0f, 1.0f, glow);
    glow = glow * glow * (3.0f - 2.0f * glow);          // ease in / out

    if (smallTube)
        glow *= 0.4f;

    const float cx = b.getCentreX();
    const float w  = b.getWidth();

    // halo around the tube
    if (glow > 0.01f)
    {
        const float R  = b.getHeight() * 0.7f;
        const float cy = b.getCentreY();

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xffff8a2a).withAlpha(0.34f * glow), cx, cy,
            juce::Colour(0xffff8a2a).withAlpha(0.0f), cx + R, cy, true));
        g.fillEllipse(cx - R, cy - R, R * 2.0f, R * 2.0f);
    }

    // glass envelope
    juce::Path glass;
    glass.addRoundedRectangle(b.getX(), b.getY(), w, b.getHeight(),
                              w * 0.5f, w * 0.5f, true, true, false, false);

    g.setColour(juce::Colour(0xff0d0e11).withAlpha(0.55f));
    g.fillPath(glass);

    if (glow > 0.01f)
    {
        g.setColour(juce::Colour(0xffff9a4a).withAlpha(0.16f * glow));
        g.fillPath(glass);
    }

    // ladder: two rails and glowing rungs
    const float railOff = w * 0.20f;
    const float y1 = b.getY() + w * 0.55f;
    const float y2 = b.getBottom() - 4.0f;

    g.setColour(juce::Colour(0xff2a2c32).interpolatedWith(
                    juce::Colour(0xffd0702a), glow));
    g.drawLine(cx - railOff, y1, cx - railOff, y2, 1.6f);
    g.drawLine(cx + railOff, y1, cx + railOff, y2, 1.6f);

    const float pitch = smallTube ? 4.5f : 6.5f;
    int idx = 0;

    for (float y = y2 - 3.0f; y > y1; y -= pitch, ++idx)
    {
        const float flick = 0.85f + 0.15f * std::sin((float) idx * 1.3f);
        const float heat = glow * flick;

        if (heat > 0.02f)
        {
            g.setColour(juce::Colour(0xffff8a2a).withAlpha(0.30f * heat));
            g.drawLine(cx - railOff, y, cx + railOff, y, 4.2f);
        }

        g.setColour(juce::Colour(0xff3a2018).interpolatedWith(
                        juce::Colour(0xffffb25a), heat));
        g.drawLine(cx - railOff, y, cx + railOff, y, 1.8f);
    }

    if (glow > 0.01f)
    {
        g.setColour(juce::Colour(0xffffe0a0).withAlpha(0.55f * glow));
        g.drawLine(cx, y1 + 2.0f, cx, y2 - 2.0f, 1.2f);
    }

    // glass reflection and outline
    g.setColour(juce::Colours::white.withAlpha(0.13f + 0.07f * glow));
    g.fillRoundedRectangle(b.getX() + w * 0.14f, b.getY() + w * 0.5f,
                           w * 0.12f, b.getHeight() * 0.62f, w * 0.06f);

    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.strokePath(glass, juce::PathStrokeType(1.3f));

    // socket
    const auto socket = juce::Rectangle<float>(cx - w * 0.62f, b.getBottom(),
                                               w * 1.24f, 12.0f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff7b808a), socket.getX(), socket.getY(),
        juce::Colour(0xff17181c), socket.getX(), socket.getBottom(), false));
    g.fillRoundedRectangle(socket, 2.5f);

    g.setColour(juce::Colour(0xff0b0c0f));
    g.drawRoundedRectangle(socket, 2.5f, 1.0f);

    for (int i = 0; i < 3; ++i)
    {
        const float px = socket.getX() + socket.getWidth() * (0.25f + 0.25f * (float) i);
        g.fillEllipse(px - 1.5f, socket.getY() + 5.0f, 3.0f, 3.0f);
    }
}

// The whole amp window, in the style of a valve head: dark back wall,
// transformers on both sides, a row of tubes (big, big, small, big, small,
// big, big), a diamond mesh grille in front of them and the logo plate on top.
void MEDUSAAudioProcessorEditor::drawValveWindow(
    juce::Graphics& g, juce::Rectangle<float> art, float glow) const
{
    float eased = juce::jlimit(0.0f, 1.0f, glow);
    eased = eased * eased * (3.0f - 2.0f * eased);

    const float cx = art.getCentreX();
    const float baseY = art.getBottom() - 32.0f;

    // ---- back wall (artwork, if any, stays faintly visible behind it)
    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff15161a).withAlpha(0.62f), 0.0f, art.getY(),
        juce::Colour(0xff060607).withAlpha(0.62f), 0.0f, art.getBottom(), false));
    g.fillRect(art);

    // warm light on the back wall
    if (eased > 0.01f)
    {
        const float cy = art.getCentreY() + 20.0f;

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xffff7a22).withAlpha(0.30f * eased), cx, cy,
            juce::Colour(0xffff7a22).withAlpha(0.0f), cx + art.getWidth() * 0.5f, cy, true));
        g.fillRect(art);
    }

    // ---- ledge the tube sockets sit on
    g.setColour(juce::Colour(0xff0a0b0d));
    g.fillRect(art.getX(), baseY, art.getWidth(), art.getBottom() - baseY);
    g.setColour(juce::Colour(0xff3a3e47).withAlpha(0.8f));
    g.fillRect(art.getX(), baseY, art.getWidth(), 1.2f);

    // ---- transformers (left and right)
    auto transformer = [&g, &art, baseY](float x)
    {
        const float top = art.getY() + 62.0f;
        const juce::Rectangle<float> t(x, top, 92.0f, baseY - top + 6.0f);

        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.fillRoundedRectangle(t.translated(2.0f, 3.0f), 8.0f);

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff30323a), t.getX(), t.getY(),
            juce::Colour(0xff0a0b0d), t.getRight(), t.getBottom(), false));
        g.fillRoundedRectangle(t, 8.0f);

        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(t.reduced(3.0f), 6.0f);
            g.reduceClipRegion(clip);

            // laminated core
            g.setColour(juce::Colours::white.withAlpha(0.05f));
            for (float yy = t.getY() + 4.0f; yy < t.getY() + t.getHeight() * 0.5f; yy += 3.0f)
                g.drawHorizontalLine((int) yy, t.getX() + 4.0f, t.getRight() - 4.0f);

            // winding
            const auto coil = t.withTrimmedTop(t.getHeight() * 0.5f).reduced(8.0f, 6.0f);
            g.setColour(juce::Colour(0xff050506));
            g.fillRoundedRectangle(coil, 5.0f);

            g.setColour(juce::Colours::white.withAlpha(0.06f));
            for (float xx = coil.getX() + 4.0f; xx < coil.getRight(); xx += 4.0f)
                g.drawVerticalLine((int) xx, coil.getY() + 3.0f, coil.getBottom() - 3.0f);
        }

        g.setColour(juce::Colour(0xff4a4e57).withAlpha(0.8f));
        g.drawRoundedRectangle(t, 8.0f, 1.2f);
    };

    transformer(art.getX() + 30.0f);
    transformer(art.getRight() - 30.0f - 92.0f);

    // ---- tubes
    struct Slot { float dx; bool small; };
    const Slot slots[] = { { -192.0f, false }, { -128.0f, false }, { -64.0f, true },
                           {    0.0f, false },
                           {   64.0f, true  }, {  128.0f, false }, { 192.0f, false } };

    for (const auto& s : slots)
    {
        const float tw = s.small ? 20.0f : 26.0f;
        const float th = s.small ? 52.0f : 112.0f;
        const float bottom = s.small ? baseY + 2.0f : baseY;

        drawTube(g, { cx + s.dx - tw * 0.5f, bottom - th, tw, th }, glow, s.small);
    }

    // ---- mesh grille in front of tubes and transformers
    if (windowMesh.isValid())
        g.drawImageAt(windowMesh, (int) art.getX(), (int) art.getY());

    // ---- brushed-metal logo plate (in front of the mesh)
    {
        const float py = art.getY() + 10.0f;
        const float ph = 56.0f;

        juce::Path plate;
        plate.startNewSubPath(cx - 300.0f, py);
        plate.lineTo(cx + 300.0f, py);
        plate.lineTo(cx + 262.0f, py + ph);
        plate.lineTo(cx - 262.0f, py + ph);
        plate.closeSubPath();

        const auto rounded = plate.createPathWithRoundedCorners(6.0f);

        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillPath(rounded, juce::AffineTransform::translation(0.0f, 3.0f));

        juce::ColourGradient grad(juce::Colour(0xffb9bec7), cx - 300.0f, 0.0f,
                                  juce::Colour(0xffb9bec7), cx + 300.0f, 0.0f, false);
        grad.addColour(0.20, juce::Colour(0xfff1f3f6));
        grad.addColour(0.50, juce::Colour(0xff8a909b));
        grad.addColour(0.80, juce::Colour(0xfff1f3f6));
        g.setGradientFill(grad);
        g.fillPath(rounded);

        {
            juce::Graphics::ScopedSaveState state(g);
            g.reduceClipRegion(rounded);

            for (float yy = py + 1.0f; yy < py + ph; yy += 2.0f)
            {
                g.setColour(juce::Colours::black.withAlpha(0.05f));
                g.drawHorizontalLine((int) yy, cx - 300.0f, cx + 300.0f);
            }
        }

        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.strokePath(rounded, juce::PathStrokeType(1.2f));

        // engraved logo
        const juce::Rectangle<float> logoArea(cx - 220.0f, py + 3.0f, 440.0f, 36.0f);

        g.setFont(boldFont(34.0f));
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        g.drawText("MEDUSA", logoArea.translated(0.0f, 1.2f),
                   juce::Justification::centred, false);
        g.setColour(juce::Colour(0xff1b1d22));
        g.drawText("MEDUSA", logoArea, juce::Justification::centred, false);

        g.setFont(boldFont(8.0f));
        g.setColour(juce::Colour(0xff2a2d34));
        g.drawText("HIGH GAIN SYSTEM",
                   juce::Rectangle<float>(cx - 220.0f, py + 38.0f, 440.0f, 12.0f),
                   juce::Justification::centred, false);
    }

    g.setColour(mutedColour.withAlpha(0.7f));
    g.setFont(boldFont(7.0f));
    g.drawText("OREXYN STUDIO",
               juce::Rectangle<float>(art.getRight() - 130.0f, art.getY() + 8.0f, 110.0f, 10.0f),
               juce::Justification::centredRight, false);

    // ---- inner shadow so the window looks recessed
    for (int i = 0; i < 5; ++i)
    {
        g.setColour(juce::Colours::black.withAlpha(0.32f - (float) i * 0.06f));
        g.drawRoundedRectangle(art.reduced((float) i + 0.5f), 6.0f, 1.0f);
    }
}

// Diamond mesh (dark wires + metal glints, transparent holes), rendered once
// per size so painting stays cheap.
void MEDUSAAudioProcessorEditor::renderWindowMesh()
{
    const int w = artBounds.getWidth();
    const int h = artBounds.getHeight();

    if (w <= 0 || h <= 0)
    {
        windowMesh = juce::Image();
        return;
    }

    if (windowMesh.isValid() && windowMesh.getWidth() == w && windowMesh.getHeight() == h)
        return;

    windowMesh = juce::Image(juce::Image::ARGB, w, h, true);

    juce::Graphics g(windowMesh);

    const float step = 6.0f;
    const float fw = (float) w;
    const float fh = (float) h;

    g.setColour(juce::Colour(0xff050506).withAlpha(0.85f));
    for (float k = -fh; k < fw + fh; k += step)
    {
        g.drawLine(k, 0.0f, k + fh, fh, 1.5f);
        g.drawLine(k, fh, k + fh, 0.0f, 1.5f);
    }

    g.setColour(juce::Colour(0xffc2c7d0).withAlpha(0.20f));
    for (float k = -fh; k < fw + fh; k += step)
    {
        g.drawLine(k + 1.0f, 0.0f, k + 1.0f + fh, fh, 0.8f);
        g.drawLine(k + 1.0f, fh, k + 1.0f + fh, 0.0f, 0.8f);
    }
}

// =============================================================================
// Editor
// =============================================================================
namespace
{
    // PEDAL page layout data.
    // unit: 0 = percent, 1 = milliseconds, 2 = dB, 3 = Hz
    // x = knob centre as fraction of the pedal width, row = 0 / 1
    struct PedalKnob { const char* id; const char* name; int module; int unit; float x; int row; };

    const PedalKnob pedalKnobs[kNumPedalKnobs] = {
        // 0 SUSTAIN
        { "sustainAmount", "AMOUNT",   0, 0, 0.30f, 0 },
        { "sustainLevel",  "LEVEL",    0, 2, 0.70f, 0 },
        // 1 OVERDRIVE
        { "odDrive",       "DRIVE",    1, 0, 0.30f, 0 },
        { "odTone",        "TONE",     1, 0, 0.70f, 0 },
        { "odLevel",       "LEVEL",    1, 2, 0.50f, 1 },
        // 2 FUZZ
        { "fuzzAmount",    "FUZZ",     2, 0, 0.30f, 0 },
        { "fuzzTone",      "TONE",     2, 0, 0.70f, 0 },
        { "fuzzLevel",     "LEVEL",    2, 2, 0.50f, 1 },
        // 3 CHORUS
        { "chorusRate",    "RATE",     3, 3, 0.30f, 0 },
        { "chorusDepth",   "DEPTH",    3, 0, 0.70f, 0 },
        { "chorusMix",     "MIX",      3, 0, 0.50f, 1 },
        // 4 DELAY
        { "delayTime",     "TIME",     4, 1, 0.30f, 1 },
        { "delayFeedback", "FEEDBACK", 4, 0, 0.70f, 0 },
        { "delayMix",      "MIX",      4, 0, 0.30f, 0 },
        { "delayTone",     "TONE",     4, 0, 0.70f, 1 },
        // 5 REVERB
        { "reverbSize",    "SIZE",     5, 0, 0.30f, 0 },
        { "reverbDamp",    "DAMPING",  5, 0, 0.70f, 0 },
        { "reverbMix",     "MIX",      5, 0, 0.50f, 1 },
        // 6 WARM WIND
        { "windAmount",    "AMOUNT",   6, 0, 0.30f, 0 },
        { "windWarmth",    "WARMTH",   6, 0, 0.70f, 0 },
        { "windMotion",    "MOTION",   6, 0, 0.50f, 1 } };

    constexpr int pedalDelayTimeKnob = 11;   // index of "delayTime" (LCD read-out)
    constexpr int pedalDelayModule   = 4;

    const char* const pedalSwitchIds[kNumPedals] = {
        "sustainOn", "overdriveOn", "fuzzOn", "chorusOn", "delayOn", "reverbOn", "windOn" };

    const char* const pedalTitles[kNumPedals] = {
        "SUSTAIN", "OVERDRIVE", "FUZZ", "CHORUS", "DELAY", "REVERB", "WARM WIND" };

    const char* const pedalSubtitles[kNumPedals] = {
        "COMPRESSOR  |  BEFORE AMP",
        "OVERDRIVE  |  BEFORE AMP",
        "FUZZ  |  BEFORE AMP",
        "MODULATION  |  AFTER CABINET",
        "ECHO  |  AFTER CABINET",
        "ROOM  |  AFTER CABINET",
        "AMBIENT AIR  |  AFTER CABINET" };

    // Stompbox look: dark tinted brushed metal, bright accent for LED / arcs.
    const juce::Colour pedalTop[kNumPedals] {
        juce::Colour(0xff3c3f46), juce::Colour(0xff1f4a2a), juce::Colour(0xff5a1f24),
        juce::Colour(0xff1f3c66), juce::Colour(0xff3d2766), juce::Colour(0xff17524d),
        juce::Colour(0xff5a3d1c) };
    const juce::Colour pedalBottom[kNumPedals] {
        juce::Colour(0xff1a1c20), juce::Colour(0xff0c2412), juce::Colour(0xff2a0d10),
        juce::Colour(0xff0c1c33), juce::Colour(0xff180f2e), juce::Colour(0xff0a2724),
        juce::Colour(0xff2a1a0a) };
    const juce::Colour pedalAccent[kNumPedals] {
        juce::Colour(0xffdfe3ea), juce::Colour(0xff7dff8a), juce::Colour(0xffff6b78),
        juce::Colour(0xff6fb4ff), juce::Colour(0xffb792ff), juce::Colour(0xff35e3c6),
        juce::Colour(0xffffb25a) };

    constexpr int pedalW        = 235;
    constexpr int pedalPad      = 14;     // room for the shadow in the cache
    constexpr int pedalKnobSize = 68;
    constexpr int pedalTitleY   = 270;
    constexpr int pedalLedY     = 332;
    constexpr int pedalFootY    = 382;

    // Vertical offset per pedal so pedals with fewer knobs are centred nicely.
    const int pedalYOffset[kNumPedals] = { 52, 8, 8, 8, 0, 8, 8 };

    // Sub-page of the PEDAL tab a pedal lives on, and its slot on that page.
    constexpr int pedalsOnPage0 = 3;
    inline int pedalPageOf(int m)  { return m < pedalsOnPage0 ? 0 : 1; }
    inline int pedalSlotOf(int m)  { return m < pedalsOnPage0 ? m : m - pedalsOnPage0; }
    inline int pedalsOnPage(int p) { return p == 0 ? pedalsOnPage0 : kNumPedals - pedalsOnPage0; }

    juce::Point<int> pedalKnobCentre(int i, const juce::Rectangle<int>& pb)
    {
        const int m = pedalKnobs[i].module;
        const int cx = pb.getX() + juce::roundToInt(pedalKnobs[i].x * (float) pb.getWidth());
        const int top = pb.getY() + 70 + pedalYOffset[m] + pedalKnobs[i].row * 110;
        return { cx, top + pedalKnobSize / 2 };
    }
}

// =============================================================================
// Audio settings dialog (standalone only) - dark, like a hardware menu
// =============================================================================
#if JucePlugin_Build_Standalone
namespace
{
    class AudioSettingsLookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        AudioSettingsLookAndFeel()
        {
            setColourScheme(juce::LookAndFeel_V4::ColourScheme(
                juce::Colour(0xff15161b),   // window background
                juce::Colour(0xff3b3c40),   // widget background
                juce::Colour(0xff15161b),   // menu background
                juce::Colour(0xff2c2f37),   // outline
                juce::Colour(0xffe6e7ea),   // default text
                juce::Colour(0xff3a3d45),   // default fill
                juce::Colour(0xffffffff),   // highlighted text
                accentColour,               // highlighted fill
                juce::Colour(0xffe6e7ea))); // menu text

            setColour(juce::TextButton::buttonColourId,   juce::Colour(0xff3b3c40));
            setColour(juce::TextButton::textColourOffId,  juce::Colour(0xffe6e7ea));
            setColour(juce::ListBox::backgroundColourId,  juce::Colour(0xff3b3c40));
            setColour(juce::ListBox::outlineColourId,     juce::Colour(0xff2c2f37));
            setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff3b3c40));
            setColour(juce::ComboBox::outlineColourId,    juce::Colour(0xff2c2f37));
            setColour(juce::ToggleButton::tickColourId,   juce::Colour(0xffe6e7ea));
            setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff15161b));
            setColour(juce::PopupMenu::highlightedBackgroundColourId, accentColour);
        }
    };

    class AudioSettingsContent : public juce::Component
    {
    public:
        AudioSettingsContent(juce::AudioDeviceManager& dm, juce::Value& muteInputValue,
                             juce::AudioProcessorValueTreeState& apvts)
            // min/max input (up to two: input 1 = left, input 2 = right),
            // min/max output, MIDI in, MIDI out, stereo pairs OFF (each input
            // channel is listed on its own), hide-advanced-options
            : selector(dm, 0, 2, 0, 2, true, false, false, false),
              muteValue(muteInputValue)
        {
            setLookAndFeel(&laf);

            // Which input feeds the amp: MONO L / MONO R / L + R
            sourceLabel.setText("Input source", juce::dontSendNotification);
            sourceLabel.setColour(juce::Label::textColourId, textColour);
            sourceLabel.setFont(boldFont(13.0f));
            addAndMakeVisible(sourceLabel);

            sourceCombo.addItem("MONO L  (input 1)", 1);
            sourceCombo.addItem("MONO R  (input 2)", 2);
            sourceCombo.addItem("L + R  (mix of both)", 3);
            addAndMakeVisible(sourceCombo);
            sourceAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(
                apvts, "inputSource", sourceCombo);

            // The JUCE standalone mutes the audio input by default (feedback
            // protection). This is the switch for it.
            muteToggle.setToggleState((bool) muteValue.getValue(), juce::dontSendNotification);
            muteToggle.onClick = [this] { muteValue.setValue(muteToggle.getToggleState()); };
            addAndMakeVisible(muteToggle);

            addAndMakeVisible(selector);

            closeButton.setColour(juce::TextButton::buttonColourId,
                                  juce::Colours::transparentBlack);
            closeButton.setColour(juce::TextButton::textColourOffId, textColour);
            closeButton.onClick = [this]
            {
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState(0);
            };
            addAndMakeVisible(closeButton);
        }

        ~AudioSettingsContent() override { setLookAndFeel(nullptr); }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(juce::Colour(0xff15161b));

            g.setColour(juce::Colour(0xff2c2f37));
            g.drawRect(getLocalBounds(), 1);

            g.setColour(textColour);
            g.setFont(boldFont(16.0f));
            g.drawText("Audio Settings", getLocalBounds().removeFromTop(52),
                       juce::Justification::centred, false);
        }

        void resized() override
        {
            closeButton.setBounds(getWidth() - 46, 10, 34, 30);
            auto area = getLocalBounds().reduced(20).withTrimmedTop(40);
            muteToggle.setBounds(area.removeFromBottom(30));
            area.removeFromBottom(8);

            auto sourceRow = area.removeFromBottom(30);
            sourceLabel.setBounds(sourceRow.removeFromLeft(110));
            sourceCombo.setBounds(sourceRow);
            area.removeFromBottom(8);

            selector.setBounds(area);
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            dragging = e.y < 52;

            if (dragging)
                dragger.startDraggingComponent(getTopLevelComponent(), e);
        }

        void mouseDrag(const juce::MouseEvent& e) override
        {
            if (dragging)
                dragger.dragComponent(getTopLevelComponent(), e, nullptr);
        }

    private:
        AudioSettingsLookAndFeel laf;                 // must outlive children
        juce::AudioDeviceSelectorComponent selector;
        juce::Label sourceLabel;
        juce::ComboBox sourceCombo;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> sourceAttachment;
        juce::Value muteValue;
        juce::ToggleButton muteToggle { "Mute audio input (avoids feedback with speakers)" };
        juce::TextButton closeButton { "X" };
        juce::ComponentDragger dragger;
        bool dragging = false;
    };
}
#endif

MEDUSAAudioProcessorEditor::MEDUSAAudioProcessorEditor(
    MEDUSAAudioProcessor& processor)
    : AudioProcessorEditor(&processor),
      audioProcessor(processor)
{
    setLookAndFeel(&lookAndFeel);
    setSize(1100, 720);

    // Small screens / Windows scaling: shrink the window so it always fits.
    {
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto area = display->userArea;
            const double s = juce::jmin(1.0,
                                        (area.getWidth()  - 40) / 1100.0,
                                        (area.getHeight() - 90) /  720.0);
            if (s < 1.0)
                setScaleFactor((float) s);
        }
    }

    // Artwork is loaded here (not at static-initialisation time).
    {
        const juce::File artFile = findArtworkFile();

        if (artFile.existsAsFile())
            medusaBackground = juce::ImageFileFormat::loadFrom(artFile);
    }

    setupLabel(titleLabel, "MEDUSA", 34.0f);
    titleLabel.setVisible(false);

    setupLabel(subtitleLabel, "MODERN METAL AMPLIFICATION", 10.0f);
    subtitleLabel.setColour(juce::Label::textColourId, mutedColour);
    subtitleLabel.setJustificationType(juce::Justification::centredRight);

    setupLabel(sectionLabel, "AMPLIFIER", 13.0f);
    sectionLabel.setColour(juce::Label::textColourId, mutedColour);
    sectionLabel.setJustificationType(juce::Justification::centredLeft);

    // Names above the faceplate knobs are "printed" on the plate
    setupLabel(boostLabel, "BOOST", 9.0f);
    setupLabel(driveLabel, "DRIVE", 9.0f);
    setupLabel(gainLabel, "GAIN", 9.0f);
    setupLabel(toneLabel, "TONE", 9.0f);
    setupLabel(masterLabel, "MASTER", 9.0f);
    setupLabel(fuzzLabel, "FUZZ", 9.0f);
    setupLabel(bassLabel, "LOW", 9.0f);
    setupLabel(midLabel, "MID", 9.0f);
    setupLabel(sweepLabel, "SWEEP", 9.0f);
    setupLabel(trebleLabel, "HIGH", 9.0f);
    setupLabel(presenceLabel, "PRESENCE", 9.0f);
    setupLabel(depthLabel, "DEPTH", 9.0f);

    for (int i = 0; i < kNumPlateKnobs; ++i)
        plateLabel(i)->setColour(juce::Label::textColourId, printColour);

    // Names under the round knobs in the top bar
    setupLabel(inputLabel, "INPUT", 9.0f);
    setupLabel(gateLabel, "GATE", 9.0f);
    setupLabel(outputLabel, "OUTPUT", 9.0f);
    setupLabel(tuningLabel, "TUNING", 9.0f);
    setupLabel(doublerLabel, "DOUBLER", 9.0f);
    setupLabel(cabinetMixLabel, "CABINET MIX", 9.0f);
    setupLabel(tunerRefLabel, "REFERENCE A4", 10.0f);

    for (auto& v : valueLabels)
    {
        setupLabel(v, "", 9.5f);
        v.setColour(juce::Label::textColourId, juce::Colour(0xffb9bcc5));
    }

    setupLabel(irFileLabel, "", 11.0f);
    irFileLabel.setColour(juce::Label::textColourId, mutedColour);

    setupLabel(effectsInfoLabel,
               "PEDAL BOARD\n\nOVERDRIVE  |  COMPRESSOR  |  EQ  |  DELAY  |  REVERB",
               15.0f);

    setupLabel(presetsInfoLabel,
               "MEDUSA PRESET LIBRARY\n\nYour modern metal tones will live here.",
               16.0f);

    effectsInfoLabel.setColour(juce::Label::textColourId, mutedColour);
    presetsInfoLabel.setColour(juce::Label::textColourId, mutedColour);

    for (auto* s : { &inputSlider, &gateSlider, &outputSlider,
                     &tuningSlider, &doublerSlider, &cabinetMixSlider,
                     &boostSlider, &driveSlider, &gainSlider,
                     &toneSlider, &masterSlider, &tunerRefSlider,
                     &fuzzSlider, &bassSlider, &midSlider, &sweepSlider,
                     &trebleSlider, &presenceSlider, &depthSlider })
        setupSlider(*s);

    tunerCloseButton.setColour(juce::TextButton::buttonColourId, panelColour);
    tunerCloseButton.onClick = [this] { setPage(0); };

    // Amp-style knobs on the faceplate (printed 0-10 scale, value on drag)
    for (int i = 0; i < kNumPlateKnobs; ++i)
    {
        plateSlider(i)->getProperties().set("dotKnob", true);
        plateSlider(i)->setPopupDisplayEnabled(true, true, this);
    }

    tuningSlider.setRange(-12.0, 12.0, 0.01);
    doublerSlider.setRange(0.0, 1.0, 0.01);

    // ON / OFF switches are LedToggle components (lamp + chrome toggle).

    auto setupTab = [](juce::TextButton& button)
    {
        button.setClickingTogglesState(true);
        button.setRadioGroupId(1001);
        button.setColour(juce::TextButton::buttonColourId, panelColour);
        button.setColour(juce::TextButton::buttonOnColourId, accentColour);
        button.setColour(juce::TextButton::textColourOffId, mutedColour);
        button.setColour(juce::TextButton::textColourOnId, textColour);
    };

    setupTab(ampTab);
    setupTab(cabinetTab);
    setupTab(effectsTab);
    setupTab(presetsTab);
    setupTab(tunerTab);
    setupTab(eqTab);
    setupTab(rigTab);

    tunerTab.onClick = [this] { setPage(currentPage == 4 ? 0 : 4); };

    ampTab.onClick     = [this] { setPage(0); };
    cabinetTab.onClick = [this] { setPage(1); };
    effectsTab.onClick = [this] { setPage(2); };
    eqTab.onClick      = [this] { setPage(5); };
    rigTab.onClick     = [this] { setPage(6); };
    presetsTab.onClick = [this] { setPage(3); };

    loadIRButton.setColour(juce::TextButton::buttonColourId, accentColour);
    loadIRButton.setColour(juce::TextButton::textColourOffId, textColour);

    loadIRButton.onClick = [this]
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Select Cabinet Impulse Response (loads into MIC A)", juce::File{}, "*.wav");

        juce::Component::SafePointer<MEDUSAAudioProcessorEditor> safeThis(this);

        fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectFiles,
            [safeThis](const juce::FileChooser& chooser)
            {
                if (safeThis == nullptr)
                    return;

                const auto file = chooser.getResult();

                if (file.existsAsFile())
                {
                    const bool ok = safeThis->audioProcessor.loadCabinetIR(file);
                    safeThis->syncSlotFromSelection(0);

                    if (! ok)
                        juce::AlertWindow::showMessageBoxAsync(
                            juce::MessageBoxIconType::WarningIcon,
                            "MEDUSA", "This IR file could not be loaded.");
                }
            });
    };

    setResourcesButton.setColour(juce::TextButton::buttonColourId, panelColour);
    setResourcesButton.setColour(juce::TextButton::textColourOffId, textColour);
    setResourcesButton.onClick = [this]
    {
        const auto start = MedusaPaths::getSavedRoot() != juce::File()
                               ? MedusaPaths::getSavedRoot()
                               : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);

        folderChooser = std::make_unique<juce::FileChooser>(
            "Select the MEDUSA Resources folder (contains IR, Presets, Images)", start);

        juce::Component::SafePointer<MEDUSAAudioProcessorEditor> safeThis(this);

        folderChooser->launchAsync(
            juce::FileBrowserComponent::openMode |
            juce::FileBrowserComponent::canSelectDirectories,
            [safeThis](const juce::FileChooser& chooser)
            {
                if (safeThis == nullptr)
                    return;

                const auto folder = chooser.getResult();

                if (folder.isDirectory())
                    safeThis->applyResourcesFolder(folder);
            });
    };

    for (juce::Component* c : std::initializer_list<juce::Component*> {
            &subtitleLabel, &sectionLabel, &setResourcesButton,
            &ampTab, &cabinetTab, &effectsTab, &presetsTab,
            &inputSlider, &gateSlider, &outputSlider, &tuningSlider, &doublerSlider,
            &inputLabel, &gateLabel, &outputLabel, &tuningLabel, &doublerLabel,
            &inputOnSwitch, &doublerSwitch,
            &boostSlider, &driveSlider, &gainSlider, &toneSlider, &masterSlider,
            &boostLabel, &driveLabel, &gainLabel, &toneLabel, &masterLabel,
            &fuzzSlider, &bassSlider, &midSlider, &sweepSlider, &trebleSlider,
            &presenceSlider, &depthSlider,
            &fuzzLabel, &bassLabel, &midLabel, &sweepLabel, &trebleLabel,
            &presenceLabel, &depthLabel,
            &preampOnSwitch,
            &cabinetMixSlider, &cabinetMixLabel, &loadIRButton, &irFileLabel,
            &effectsInfoLabel, &presetsInfoLabel,
            &tunerTab, &eqTab, &rigTab, &tunerCloseButton,
            &tunerRefSlider, &tunerRefLabel, &tunerMuteSwitch })
        addAndMakeVisible(*c);

    for (auto& v : valueLabels)
        addAndMakeVisible(v);

    // Audio settings gear: only meaningful in the standalone app
    audioSettingsButton.onClick = [this] { showAudioSettings(); };
    addChildComponent(audioSettingsButton);
   #if JucePlugin_Build_Standalone
    audioSettingsButton.setVisible(juce::JUCEApplicationBase::isStandaloneApp());

    // JUCE standalone starts with the audio input MUTED -> "soundcard not read".
    // Unmute it (use headphones, or re-mute in Audio Settings).
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->shouldMuteInput.setValue(false);
   #endif

    readouts = {
        { &inputSlider,      &valueLabels[0] },
        { &gateSlider,       &valueLabels[1] },
        { &outputSlider,     &valueLabels[2] },
        { &tuningSlider,     &valueLabels[3] },
        { &doublerSlider,    &valueLabels[4] },
        { &cabinetMixSlider, &valueLabels[5] },
        { &tunerRefSlider,   &valueLabels[6] }
    };

    // Connect controls to the audio parameters (IDs unchanged).
    auto& apvts = audioProcessor.parameters;

    inputAttachment      = std::make_unique<SliderAttachment>(apvts, "inputLevel",  inputSlider);
    gateAttachment       = std::make_unique<SliderAttachment>(apvts, "gate",        gateSlider);
    boostAttachment      = std::make_unique<SliderAttachment>(apvts, "boost",       boostSlider);
    driveAttachment      = std::make_unique<SliderAttachment>(apvts, "drive",       driveSlider);
    gainAttachment       = std::make_unique<SliderAttachment>(apvts, "gain",        gainSlider);
    toneAttachment       = std::make_unique<SliderAttachment>(apvts, "tone",        toneSlider);
    masterAttachment     = std::make_unique<SliderAttachment>(apvts, "master",      masterSlider);
    fuzzAttachment       = std::make_unique<SliderAttachment>(apvts, "fuzziness",   fuzzSlider);
    bassAttachment       = std::make_unique<SliderAttachment>(apvts, "bass",        bassSlider);
    midAttachment        = std::make_unique<SliderAttachment>(apvts, "mid",         midSlider);
    sweepAttachment      = std::make_unique<SliderAttachment>(apvts, "sweep",       sweepSlider);
    trebleAttachment     = std::make_unique<SliderAttachment>(apvts, "treble",      trebleSlider);
    presenceAttachment   = std::make_unique<SliderAttachment>(apvts, "presence",    presenceSlider);
    depthAttachment      = std::make_unique<SliderAttachment>(apvts, "depth",       depthSlider);
    outputAttachment     = std::make_unique<SliderAttachment>(apvts, "outputLevel", outputSlider);
    cabinetMixAttachment = std::make_unique<SliderAttachment>(apvts, "cabinetMix",  cabinetMixSlider);
    tuningAttachment     = std::make_unique<SliderAttachment>(apvts, "tuning",      tuningSlider);
    doublerAttachment    = std::make_unique<SliderAttachment>(apvts, "doublerMix",  doublerSlider);

    tunerRefAttachment   = std::make_unique<SliderAttachment>(apvts, "tunerRef",    tunerRefSlider);
    tunerMuteAttachment  = std::make_unique<ButtonAttachment>(apvts, "tunerMute",   tunerMuteSwitch);

    tunerRefSlider.setTextValueSuffix(" Hz");

    // PEDAL page: seven pedals with real DSP behind them
    {
        LedToggle* switches[kNumPedals] = { &sustainSwitch, &overdriveSwitch, &fuzzSwitch,
                                            &chorusSwitch, &delaySwitch, &reverbSwitch,
                                            &windSwitch };

        for (int i = 0; i < kNumPedals; ++i)
        {
            pedalSwitches[i] = switches[i];
            addAndMakeVisible(*switches[i]);
            pedalSwitchAttachments[i] = std::make_unique<ButtonAttachment>(
                apvts, pedalSwitchIds[i], *switches[i]);
        }

        for (auto* tab : { &pedalPreTab, &pedalPostTab })
        {
            tab->setClickingTogglesState(true);
            tab->setRadioGroupId(1002);
            tab->setColour(juce::TextButton::buttonColourId, panelColour);
            tab->setColour(juce::TextButton::buttonOnColourId, accentColour);
            tab->setColour(juce::TextButton::textColourOffId, mutedColour);
            tab->setColour(juce::TextButton::textColourOnId, textColour);
            addChildComponent(*tab);
        }

        pedalPreTab.setToggleState(true, juce::dontSendNotification);
        pedalPreTab.onClick  = [this] { setPedalPage(0); };
        pedalPostTab.onClick = [this] { setPedalPage(1); };

        for (int i = 0; i < kNumPedalKnobs; ++i)
        {
            auto& slider = pedalSliders[i];

            setupSlider(slider);
            addAndMakeVisible(slider);

            slider.getProperties().set("arcColour",
                                       pedalAccent[pedalKnobs[i].module].toString());

            setupLabel(pedalNames[i], pedalKnobs[i].name, 9.0f);
            pedalNames[i].setColour(juce::Label::textColourId, printColour);
            addAndMakeVisible(pedalNames[i]);

            setupLabel(pedalValues[i], "", 9.5f);
            pedalValues[i].setColour(juce::Label::textColourId, juce::Colour(0xffb9bcc5));
            addAndMakeVisible(pedalValues[i]);

            pedalAttachments[i] = std::make_unique<SliderAttachment>(
                apvts, pedalKnobs[i].id, slider);

            const int unit = pedalKnobs[i].unit;

            slider.textFromValueFunction = [unit](double v)
            {
                if (unit == 0) return juce::String(juce::roundToInt(v * 100.0)) + " %";
                if (unit == 1) return juce::String(juce::roundToInt(v)) + " ms";
                if (unit == 3) return juce::String(v, 2) + " Hz";
                return juce::String(v >= 0.0 ? "+" : "") + juce::String(v, 1) + " dB";
            };
            slider.updateText();

            readouts.emplace_back(&slider, &pedalValues[i]);
        }
    }

    doublerSwitchAttachment = std::make_unique<ButtonAttachment>(apvts, "doublerOn", doublerSwitch);
    inputOnAttachment       = std::make_unique<ButtonAttachment>(apvts, "inputOn",   inputOnSwitch);
    preampOnAttachment      = std::make_unique<ButtonAttachment>(apvts, "preampOn",  preampOnSwitch);

    // Input source: MONO L / MONO R / L + R
    inputSourceCombo.addItem("MONO L", 1);
    inputSourceCombo.addItem("MONO R", 2);
    inputSourceCombo.addItem("L + R", 3);
    inputSourceCombo.setColour(juce::ComboBox::backgroundColourId, panelColour);
    inputSourceCombo.setColour(juce::ComboBox::textColourId,       textColour);
    inputSourceCombo.setColour(juce::ComboBox::outlineColourId,    lineColour.brighter(0.2f));
    inputSourceCombo.setColour(juce::ComboBox::arrowColourId,      mutedColour);
    inputSourceCombo.setJustificationType(juce::Justification::centredLeft);
    addAndMakeVisible(inputSourceCombo);
    inputSourceAttachment = std::make_unique<ComboBoxAttachment>(apvts, "inputSource", inputSourceCombo);

    setupLabel(inputSourceLabel, "SOURCE", 9.0f);
    addAndMakeVisible(inputSourceLabel);

    // Amp model: each one is a different voicing (clean, crunch, blues, lead, modern, djent, doom, metal)
    {
        static const char* const models[8] = { "LAB CLEAN", "BRIT CRUNCH", "BLUES COMBO", "CALI LEAD",
                                               "MODERN HG", "DJENT TIGHT", "DOOM STACK", "METAL BITE" };

        for (int i = 0; i < 8; ++i)
            ampModelCombo.addItem(models[i], i + 1);

        ampModelCombo.setColour(juce::ComboBox::backgroundColourId, panelColour);
        ampModelCombo.setColour(juce::ComboBox::textColourId,       textColour);
        ampModelCombo.setColour(juce::ComboBox::outlineColourId,    lineColour.brighter(0.2f));
        ampModelCombo.setColour(juce::ComboBox::arrowColourId,      mutedColour);
        ampModelCombo.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(ampModelCombo);
        ampModelAttachment = std::make_unique<ComboBoxAttachment>(apvts, "ampModel", ampModelCombo);

        setupLabel(ampModelLabel, "AMP MODEL", 9.0f);
        addAndMakeVisible(ampModelLabel);
    }

    addChildComponent(rigView);

    // CABINET page: mic A / mic B (IR folder, IR file, level, pan, phase)
    {
        LedToggle* ons[2] = { &micAOnSwitch, &micBOnSwitch };

        const char* levelIds[2] = { "micALevel", "micBLevel" };
        const char* panIds[2]   = { "micAPan",   "micBPan"   };
        const char* onIds[2]    = { "micAOn",    "micBOn"    };
        const char* phaseIds[2] = { "micAPhase", "micBPhase" };

        const juce::Colour slotColour[2] = { accentColour.brighter(0.35f),
                                             juce::Colour(0xff35e3c6) };

        audioProcessor.rescanIRLibrary();   // picks up IRs added since the last start
        rebuildIRLists();

        for (int m = 0; m < 2; ++m)
        {
            for (auto* combo : { &micFolderCombo[m], &micIRCombo[m] })
            {
                combo->setColour(juce::ComboBox::backgroundColourId, panelColour);
                combo->setColour(juce::ComboBox::textColourId,       textColour);
                combo->setColour(juce::ComboBox::outlineColourId,    lineColour.brighter(0.2f));
                combo->setColour(juce::ComboBox::arrowColourId,      mutedColour);
                combo->setJustificationType(juce::Justification::centredLeft);
                addAndMakeVisible(*combo);
            }

            micFolderCombo[m].setTextWhenNothingSelected("IR FOLDER");
            micIRCombo[m].setTextWhenNothingSelected("IR FILE");

            for (int i = 0; i < (int) irFolderNames.size(); ++i)
                micFolderCombo[m].addItem(irFolderNames[(size_t) i], i + 1);

            // folder chosen: list its IRs and load the first one
            micFolderCombo[m].onChange = [this, m]
            {
                const int folder = micFolderCombo[m].getSelectedId() - 1;

                if (folder < 0 || folder >= (int) irFolderItems.size())
                    return;

                fillIRCombo(m, folder);

                const auto& items = irFolderItems[(size_t) folder];

                if (! items.empty())
                {
                    micIRCombo[m].setSelectedId(1, juce::dontSendNotification);
                    audioProcessor.setMicSelection(
                        m, audioProcessor.getIRLibrary()[(size_t) items[0]].key);
                }
            };

            // IR chosen: load it
            micIRCombo[m].onChange = [this, m]
            {
                const int folder = micFolderCombo[m].getSelectedId() - 1;
                const int k = micIRCombo[m].getSelectedId() - 1;

                if (folder < 0 || folder >= (int) irFolderItems.size() || k < 0
                    || k >= (int) irFolderItems[(size_t) folder].size())
                    return;

                audioProcessor.setMicSelection(
                    m, audioProcessor.getIRLibrary()[(size_t) irFolderItems[(size_t) folder][(size_t) k]].key);
            };

            syncSlotFromSelection(m);

            addAndMakeVisible(*ons[m]);

            micPhaseButton[m].setButtonText(juce::String::fromUTF8("PHASE  \xc3\x98"));
            micPhaseButton[m].setColour(juce::TextButton::buttonColourId,   panelColour);
            micPhaseButton[m].setColour(juce::TextButton::buttonOnColourId, accentColour);
            micPhaseButton[m].setColour(juce::TextButton::textColourOffId,  mutedColour);
            micPhaseButton[m].setColour(juce::TextButton::textColourOnId,   textColour);
            addAndMakeVisible(micPhaseButton[m]);

            juce::Slider* sliders[2] = { &micLevelSlider[m], &micPanSlider[m] };
            juce::Label*  names[2]   = { &micLevelName[m],   &micPanName[m]   };
            juce::Label*  values[2]  = { &micLevelValue[m],  &micPanValue[m]  };
            const char*   titles[2]  = { "MIC LEVEL", "PAN" };

            for (int k = 0; k < 2; ++k)
            {
                setupSlider(*sliders[k]);
                sliders[k]->getProperties().set("arcColour", slotColour[m].toString());
                addAndMakeVisible(*sliders[k]);

                setupLabel(*names[k], titles[k], 9.0f);
                names[k]->setColour(juce::Label::textColourId, printColour);
                addAndMakeVisible(*names[k]);

                setupLabel(*values[k], "", 9.5f);
                values[k]->setColour(juce::Label::textColourId, juce::Colour(0xffb9bcc5));
                addAndMakeVisible(*values[k]);
            }

            micLevelAttachment[m] = std::make_unique<SliderAttachment>(apvts, levelIds[m], micLevelSlider[m]);
            micPanAttachment[m]   = std::make_unique<SliderAttachment>(apvts, panIds[m],   micPanSlider[m]);
            micOnAttachment[m]    = std::make_unique<ButtonAttachment>(apvts, onIds[m],    *ons[m]);
            micPhaseAttachment[m] = std::make_unique<ButtonAttachment>(apvts, phaseIds[m], micPhaseButton[m]);

            // readable values (set after the attachments, which install their own)
            micLevelSlider[m].textFromValueFunction = [](double v)
            {
                return juce::String(v >= 0.0 ? "+" : "") + juce::String(v, 1) + " dB";
            };

            micPanSlider[m].textFromValueFunction = [](double v)
            {
                const int pct = juce::roundToInt(std::abs(v) * 100.0);
                if (pct == 0) return juce::String("C");
                return juce::String(v < 0.0 ? "L " : "R ") + juce::String(pct);
            };

            for (int k = 0; k < 2; ++k)
            {
                sliders[k]->updateText();
                readouts.emplace_back(sliders[k], values[k]);
            }
        }
    }

    currentPresetName = audioProcessor.parameters.state
                            .getProperty("presetName", "INIT PRESET").toString();
    tubeGlow = preampOnSwitch.getToggleState() ? 1.0f : 0.0f;

    // ---- Graphic EQ page: 9 faders + on/off switch
    {
        static const char* const freqNames[9] = { "65 Hz", "125 Hz", "250 Hz", "500 Hz", "1 kHz",
                                                  "2 kHz", "4 kHz", "8 kHz", "16 kHz" };
        auto& eqApvts = audioProcessor.parameters;

        for (int i = 0; i < 9; ++i)
        {
            auto& sl = eqSlider[i];

            sl.setName("eq");
            sl.setSliderStyle(juce::Slider::LinearVertical);
            sl.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
            sl.setDoubleClickReturnValue(true, 0.0);
            addChildComponent(sl);

            eqAttachment[i] = std::make_unique<SliderAttachment>(
                eqApvts, "eqBand" + juce::String(i + 1), sl);

            setupLabel(eqValueLabel[i], "0.0 dB", 10.0f);
            setupLabel(eqFreqLabel[i], freqNames[i], 10.0f);
            addChildComponent(eqValueLabel[i]);
            addChildComponent(eqFreqLabel[i]);
        }

        addChildComponent(eqOnSwitch);
        eqOnAttachment = std::make_unique<ButtonAttachment>(eqApvts, "eqOn", eqOnSwitch);
        updateEqLabels();
    }

    setPage(0);
    updateReadouts();
    startTimerHz(30);
}

MEDUSAAudioProcessorEditor::~MEDUSAAudioProcessorEditor()
{
    stopTimer();
    audioProcessor.setTunerActive(false);   // never leave the output muted
    setLookAndFeel(nullptr);
}

void MEDUSAAudioProcessorEditor::setupLabel(
    juce::Label& label, const juce::String& text, float fontSize)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(boldFont(fontSize));
    label.setColour(juce::Label::textColourId, textColour);
    label.setJustificationType(juce::Justification::centred);
    label.setInterceptsMouseClicks(false, false);
}

void MEDUSAAudioProcessorEditor::setupSlider(juce::Slider& slider)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setRotaryParameters(juce::degreesToRadians(225.0f),
                               juce::degreesToRadians(495.0f),
                               true);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
}

void MEDUSAAudioProcessorEditor::setPage(int page)
{
    currentPage = juce::jlimit(0, 6, page);

    ampTab.setToggleState(currentPage == 0, juce::dontSendNotification);
    cabinetTab.setToggleState(currentPage == 1, juce::dontSendNotification);
    effectsTab.setToggleState(currentPage == 2, juce::dontSendNotification);
    presetsTab.setToggleState(currentPage == 3, juce::dontSendNotification);
    tunerTab.setToggleState(currentPage == 4, juce::dontSendNotification);
    eqTab.setToggleState(currentPage == 5, juce::dontSendNotification);
    rigTab.setToggleState(currentPage == 6, juce::dontSendNotification);
    rigView.setVisible(currentPage == 6);

    const bool showAmp = currentPage == 0;
    const bool showCabinet = currentPage == 1;
    const bool showEffects = currentPage == 2;
    const bool showPresets = currentPage == 3;
    const bool showTuner = currentPage == 4;
    const bool showEq = currentPage == 5;

    for (int i = 0; i < 9; ++i)
    {
        eqSlider[i].setVisible(showEq);
        eqValueLabel[i].setVisible(showEq);
        eqFreqLabel[i].setVisible(showEq);
    }

    eqOnSwitch.setVisible(showEq);

    if (showEq)
        updateEqLabels();

    // The tuner only listens (and mutes, if enabled) while its page is open.
    audioProcessor.setTunerActive(showTuner);
    tunerBuffer.clear();
    tunerFreq = 0.0f;
    tunerHold = 0;
    tunerNeedle = 0.0f;

    tunerRefSlider.setVisible(showTuner);
    tunerRefLabel.setVisible(showTuner);
    valueLabels[6].setVisible(showTuner);
    tunerMuteSwitch.setVisible(showTuner);
    tunerCloseButton.setVisible(showTuner);

    {
        for (auto* sw : pedalSwitches)
            if (sw != nullptr)
                sw->setVisible(false);   // pedals use their drawn footswitch

        for (int i = 0; i < kNumPedalKnobs; ++i)
        {
            const bool onPage = showEffects && pedalPageOf(pedalKnobs[i].module) == pedalPage;

            pedalSliders[i].setVisible(onPage);
            pedalNames[i].setVisible(onPage);
            pedalValues[i].setVisible(onPage);
        }

        pedalPreTab.setVisible(showEffects);
        pedalPostTab.setVisible(showEffects);
    }

    // Faceplate controls belong to the amp page only.
    for (int i = 0; i < kNumPlateKnobs; ++i)
    {
        plateSlider(i)->setVisible(showAmp);
        plateLabel(i)->setVisible(showAmp);
    }

    // Lamp + toggle switches: INPUT and DOUBLER live in the top bar (always
    // visible), PREAMP sits on the amp faceplate.
    inputOnSwitch.setVisible(true);
    doublerSwitch.setVisible(true);
    preampOnSwitch.setVisible(showAmp);

    cabinetMixSlider.setVisible(showCabinet);
    cabinetMixLabel.setVisible(showCabinet);
    valueLabels[5].setVisible(showCabinet);
    loadIRButton.setVisible(showCabinet);
    setResourcesButton.setVisible(showCabinet);
    irFileLabel.setVisible(showCabinet);

    for (int m = 0; m < 2; ++m)
    {
        micFolderCombo[m].setVisible(showCabinet);
        micIRCombo[m].setVisible(showCabinet);
        micLevelSlider[m].setVisible(showCabinet);
        micPanSlider[m].setVisible(showCabinet);
        micLevelName[m].setVisible(showCabinet);   micLevelValue[m].setVisible(showCabinet);
        micPanName[m].setVisible(showCabinet);     micPanValue[m].setVisible(showCabinet);
        micPhaseButton[m].setVisible(showCabinet);
    }

    micAOnSwitch.setVisible(showCabinet);
    micBOnSwitch.setVisible(showCabinet);

    effectsInfoLabel.setVisible(false);   // replaced by the real pedals
    presetsInfoLabel.setVisible(showPresets);

    sectionLabel.setVisible(! showAmp);

    if (showCabinet)      sectionLabel.setText("CABINET  /  MICROPHONES", juce::dontSendNotification);
    else if (showEffects) sectionLabel.setText("PEDAL",        juce::dontSendNotification);
    else if (showPresets) sectionLabel.setText("PRESET LIBRARY", juce::dontSendNotification);
    else if (showTuner)   sectionLabel.setText("TUNER",          juce::dontSendNotification);
    else if (showEq)      sectionLabel.setText("GRAPHIC EQ",     juce::dontSendNotification);
    else if (currentPage == 6) sectionLabel.setText("SIGNAL ROUTING", juce::dontSendNotification);

    resized();
    repaint();
}

// ---------------------------------------------------------------------------
// IR library lists (cabinet page)
// ---------------------------------------------------------------------------
// New Resources folder chosen: remember it and reload IRs, presets and artwork.
void MEDUSAAudioProcessorEditor::applyResourcesFolder(const juce::File& folder)
{
    MedusaPaths::setSavedRoot(folder);

    audioProcessor.refreshResources();
    rebuildIRLists();

    for (int m = 0; m < 2; ++m)
    {
        micFolderCombo[m].clear(juce::dontSendNotification);
        micIRCombo[m].clear(juce::dontSendNotification);

        for (int i = 0; i < (int) irFolderNames.size(); ++i)
            micFolderCombo[m].addItem(irFolderNames[(size_t) i], i + 1);

        syncSlotFromSelection(m);
    }

    const auto art = findArtworkFile();
    if (art.existsAsFile())
        medusaBackground = juce::ImageFileFormat::loadFrom(art);

    loadPresetList();
    irFileLabel.setText(audioProcessor.getCabinetStatus(), juce::dontSendNotification);

    const int n = (int) audioProcessor.getIRLibrary().size();

    juce::AlertWindow::showMessageBoxAsync(
        n > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
        "MEDUSA",
        n > 0 ? juce::String(n) + " IR files found in:\n" + audioProcessor.getIRRoot().getFullPathName()
              : "No .wav IR files found. Choose the folder that contains the IR folder.");

    repaint();
}

void MEDUSAAudioProcessorEditor::rebuildIRLists()
{
    irFolderNames.clear();
    irFolderItems.clear();

    const auto& lib = audioProcessor.getIRLibrary();

    for (int i = 0; i < (int) lib.size(); ++i)
    {
        if (irFolderNames.empty() || irFolderNames.back() != lib[(size_t) i].folder)
        {
            irFolderNames.push_back(lib[(size_t) i].folder);
            irFolderItems.emplace_back();
        }

        irFolderItems.back().push_back(i);
    }
}

void MEDUSAAudioProcessorEditor::fillIRCombo(int slot, int folderIndex)
{
    auto& combo = micIRCombo[slot];
    combo.clear(juce::dontSendNotification);

    if (folderIndex < 0 || folderIndex >= (int) irFolderItems.size())
        return;

    const auto& lib = audioProcessor.getIRLibrary();
    const auto& items = irFolderItems[(size_t) folderIndex];

    for (int k = 0; k < (int) items.size(); ++k)
        combo.addItem(lib[(size_t) items[(size_t) k]].name, k + 1);
}

// Shows the saved selection of a mic slot in its two combo boxes.
void MEDUSAAudioProcessorEditor::syncSlotFromSelection(int slot)
{
    const auto key = audioProcessor.getMicSelection(slot);
    const auto& lib = audioProcessor.getIRLibrary();

    for (int f = 0; f < (int) irFolderItems.size(); ++f)
    {
        const auto& items = irFolderItems[(size_t) f];

        for (int k = 0; k < (int) items.size(); ++k)
        {
            if (lib[(size_t) items[(size_t) k]].key == key)
            {
                micFolderCombo[slot].setSelectedId(f + 1, juce::dontSendNotification);
                fillIRCombo(slot, f);
                micIRCombo[slot].setSelectedId(k + 1, juce::dontSendNotification);
                return;
            }
        }
    }

    // not in the library: custom file (LOAD CABINET IR) or nothing chosen yet
    micFolderCombo[slot].setSelectedId(0, juce::dontSendNotification);
    micIRCombo[slot].clear(juce::dontSendNotification);

    if (key.isNotEmpty())
    {
        micFolderCombo[slot].setText("CUSTOM IR", juce::dontSendNotification);
        micIRCombo[slot].setText(juce::File(key).getFileNameWithoutExtension(),
                                 juce::dontSendNotification);
    }
}

void MEDUSAAudioProcessorEditor::setPedalPage(int page)
{
    pedalPage = juce::jlimit(0, 1, page);

    pedalPreTab.setToggleState(pedalPage == 0, juce::dontSendNotification);
    pedalPostTab.setToggleState(pedalPage == 1, juce::dontSendNotification);

    setPage(currentPage);   // refreshes visibility, layout and the pedal cache
}

void MEDUSAAudioProcessorEditor::mouseMove(const juce::MouseEvent& e)
{
    bool overFoot = creditBounds.contains(e.getPosition());

    if (overFoot != creditHover)
    {
        creditHover = overFoot;
        repaint(creditBounds.expanded(4));
    }

    if (currentPage == 2)
        for (const auto& fb : pedalFootBounds)
            overFoot = overFoot || fb.contains(e.getPosition());

    setMouseCursor(overFoot ? juce::MouseCursor::PointingHandCursor
                            : juce::MouseCursor::NormalCursor);
}

// -----------------------------------------------------------------------------
// Graphic EQ page
// -----------------------------------------------------------------------------
void MEDUSAAudioProcessorEditor::updateEqLabels()
{
    const bool lit = eqOnSwitch.getToggleState();
    bool changed = false;

    for (int i = 0; i < 9; ++i)
    {
        double v = eqSlider[i].getValue();

        if (std::abs(v) < 0.05)
            v = 0.0;

        const auto text = juce::String(v, 1) + " dB";

        if (eqValueLabel[i].getText() != text)
            eqValueLabel[i].setText(text, juce::dontSendNotification);

        auto& props = eqSlider[i].getProperties();

        if ((bool) props.getWithDefault("lit", false) != lit)
        {
            props.set("lit", lit);
            eqSlider[i].repaint();
            changed = true;
        }
    }

    if (changed)
        repaint(eqPanelBounds);
}

// Scratched dark-metal unit with rubber feet, rendered once per size.
void MEDUSAAudioProcessorEditor::renderEqCache()
{
    const int w = eqPanelBounds.getWidth();
    const int h = eqPanelBounds.getHeight();

    if (w <= 0 || h <= 0 || (eqPanelCache.isValid() && eqPanelCache.getWidth() == w
                             && eqPanelCache.getHeight() == h))
        return;

    eqPanelCache = juce::Image(juce::Image::ARGB, w, h, true);
    juce::Graphics g(eqPanelCache);

    const float faceH = (float) h - 28.0f;
    const juce::Rectangle<float> face(0.0f, 0.0f, (float) w, faceH);

    // rubber feet
    for (float fx : { (float) w * 0.075f, (float) w * 0.885f })
    {
        const juce::Rectangle<float> foot(fx, faceH - 2.0f, 90.0f, 28.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3b3d), 0.0f, foot.getY(),
                                               juce::Colour(0xff0b0b0c), 0.0f, foot.getBottom(), false));
        g.fillRoundedRectangle(foot, 7.0f);
    }

    juce::Graphics::ScopedSaveState state(g);
    juce::Path clip;
    clip.addRoundedRectangle(face, 4.0f);
    g.reduceClipRegion(clip);

    // base metal
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff626667), 0.0f, 0.0f,
                                           juce::Colour(0xff35383a), 0.0f, faceH, false));
    g.fillRect(face);

    // blotches (worn paint)
    juce::Random rng(20261121);

    for (int i = 0; i < 260; ++i)
    {
        const float r = 6.0f + rng.nextFloat() * 54.0f;
        const float px = rng.nextFloat() * (float) w;
        const float py = rng.nextFloat() * faceH;
        const bool light = rng.nextBool();

        g.setColour((light ? juce::Colour(0xffb9bdbd) : juce::Colour(0xff0f1011))
                        .withAlpha(0.025f + rng.nextFloat() * 0.06f));
        g.fillEllipse(px - r, py - r * 0.7f, r * 2.0f, r * 1.4f);
    }

    // scratches
    for (int i = 0; i < 320; ++i)
    {
        const float px = rng.nextFloat() * (float) w;
        const float py = rng.nextFloat() * faceH;
        const float len = 8.0f + rng.nextFloat() * 70.0f;
        const float ang = juce::degreesToRadians(-40.0f + rng.nextFloat() * 80.0f);
        const bool light = rng.nextFloat() > 0.22f;

        g.setColour((light ? juce::Colour(0xffe6e8e8) : juce::Colour(0xff000000))
                        .withAlpha(0.04f + rng.nextFloat() * 0.16f));
        g.drawLine(px, py, px + std::cos(ang) * len, py + std::sin(ang) * len, 0.6f);
    }

    // left side bevel (lighter) and right / bottom falloff (darker)
    g.setGradientFill(juce::ColourGradient(juce::Colour(0x40ffffff), 0.0f, 0.0f,
                                           juce::Colour(0x00ffffff), (float) w * 0.10f, 0.0f, false));
    g.fillRect(0.0f, 0.0f, (float) w * 0.10f, faceH);

    g.setGradientFill(juce::ColourGradient(juce::Colour(0x00000000), (float) w * 0.78f, 0.0f,
                                           juce::Colour(0xb0000000), (float) w, 0.0f, false));
    g.fillRect((float) w * 0.78f, 0.0f, (float) w * 0.22f, faceH);

    g.setGradientFill(juce::ColourGradient(juce::Colour(0x00000000), 0.0f, faceH * 0.7f,
                                           juce::Colour(0x70000000), 0.0f, faceH, false));
    g.fillRect(0.0f, faceH * 0.7f, (float) w, faceH * 0.3f);

    // top edge highlight, bottom edge shadow
    g.setColour(juce::Colour(0x70ffffff));
    g.fillRect(0.0f, 0.0f, (float) w, 2.0f);
    g.setColour(juce::Colour(0xff000000));
    g.fillRect(0.0f, faceH - 3.0f, (float) w, 3.0f);
}

void MEDUSAAudioProcessorEditor::drawEqPanel(juce::Graphics& g) const
{
    if (eqPanelCache.isValid())
        g.drawImageAt(eqPanelCache, eqPanelBounds.getX(), eqPanelBounds.getY());

    // indicator lamp on the right of the faders
    const float faceH = (float) eqPanelBounds.getHeight() - 28.0f;
    const float lx = (float) eqPanelBounds.getRight() - 90.0f;
    const float ly = (float) eqPanelBounds.getY() + faceH * 0.5f;

    if (eqOnSwitch.getToggleState())
    {
        for (int i = 4; i >= 1; --i)
        {
            g.setColour(juce::Colours::white.withAlpha(0.05f * (float) (5 - i)));
            g.fillEllipse(lx - 3.0f - (float) i * 3.0f, ly - 3.0f - (float) i * 3.0f,
                          6.0f + (float) i * 6.0f, 6.0f + (float) i * 6.0f);
        }

        g.setColour(juce::Colours::white);
    }
    else
    {
        g.setColour(juce::Colour(0xff2a2c2e));
    }

    g.fillEllipse(lx - 3.5f, ly - 3.5f, 7.0f, 7.0f);
}

// -----------------------------------------------------------------------------
// RIG page: amp head + cabinet + pedalboard (live controls, drag-and-drop routing)
// -----------------------------------------------------------------------------
namespace
{
    const char* const kRigNotes[2][6] = {
        { "COMPRESSOR", "SOFT CLIPPER", "FUZZ BOX", "", "", "" },
        { "9-BAND EQ", "STEREO DOUBLE", "MODULATION", "ECHO", "ROOM / HALL", "AIR PAD" } };

    const char* const kRigOnIds[2][6] = {
        { "sustainOn", "overdriveOn", "fuzzOn", "", "", "" },
        { "eqOn", "doublerOn", "chorusOn", "delayOn", "reverbOn", "windOn" } };

    constexpr int kRigCount[2] = { 3, 6 };

    // pedal 0..2 = pre-amp, 3..8 = post-cabinet (group 1, module = pedal - 3)
    inline int rigPedalIndex(int group, int module) { return group == 0 ? module : 3 + module; }
    inline int rigGroupOf(int pedal)  { return pedal < 3 ? 0 : 1; }
    inline int rigModuleOf(int pedal) { return pedal < 3 ? pedal : pedal - 3; }

    // index of the matching stompbox of the PEDAL page (knob list), -1 = no knobs
    constexpr int kRigEditorPedal[9] = { 0, 1, 2, -1, -1, 3, 4, 5, 6 };

    struct RigSkin { const char* title; juce::uint32 top, bottom, led; bool darkText; };

    const RigSkin kRigSkins[9] = {
        { "Compressor", 0xffd9dce2, 0xff9296a0, 0xff3b8cff, true  },
        { "Overdrive",  0xff63d072, 0xff1f7d34, 0xff59ff74, true  },
        { "Fuzz",       0xffd85058, 0xff8d1f28, 0xffff6b78, false },
        { "Graphic EQ", 0xff4c525e, 0xff23262d, 0xffffd24a, false },
        { "Doubler",    0xff8566d8, 0xff40298a, 0xffd0b0ff, false },
        { "Chorus",     0xff6aa8ee, 0xff2a5fa8, 0xff6fb4ff, true  },
        { "Delay",      0xffe9ad43, 0xffa56a12, 0xffffb25a, true  },
        { "Reverb",     0xff4cc6b4, 0xff1c6d63, 0xff35e3c6, true  },
        { "Warm Wind",  0xffd48d4c, 0xff7d3f16, 0xffffc27a, false } };

    const char* const kAmpKnobIds[6]   = { "drive", "bass", "mid", "treble", "presence", "master" };
    const char* const kAmpKnobNames[6] = { "Gain", "Bass", "Middle", "Treble", "Presence", "Master" };

    juce::Font rigPlain(float size)
    {
       #if JUCE_MAJOR_VERSION >= 8
        return juce::Font(juce::FontOptions(size));
       #else
        return juce::Font(size);
       #endif
    }

    juce::Font rigItalic(float size)
    {
       #if JUCE_MAJOR_VERSION >= 8
        return juce::Font(juce::FontOptions(size, juce::Font::bold | juce::Font::italic));
       #else
        return juce::Font(size, juce::Font::bold | juce::Font::italic);
       #endif
    }

    constexpr float kHeadW = 724.0f;
    constexpr float kHeadH = 184.0f;
    constexpr float kChainH = 58.0f;
}

// Black knobs with a printed scale and a white pointer (amp + stompboxes).
class RoutingView::KnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                          float startA, float endA, juce::Slider& s) override
    {
        const bool big = (bool) s.getProperties().getWithDefault("big", false);
        const auto tick = juce::Colour::fromString(
            s.getProperties().getWithDefault("tick", "ff202226").toString());

        const auto area = juce::Rectangle<float>((float) x, (float) y, (float) w, (float) h).reduced(1.0f);
        const float R = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;
        const auto c = area.getCentre();
        const float angle = startA + pos * (endA - startA);

        auto polar = [c](float a, float r)
        {
            return juce::Point<float>(c.x + std::sin(a) * r, c.y - std::cos(a) * r);
        };

        const float tickIn = R - (big ? 6.0f : 4.0f);
        g.setColour(tick.withAlpha(0.85f));

        for (int i = 0; i <= 10; ++i)
        {
            const float a = startA + ((float) i / 10.0f) * (endA - startA);
            g.drawLine(juce::Line<float>(polar(a, tickIn), polar(a, R)), big ? 1.2f : 1.0f);
        }

        const float bodyR = tickIn - (big ? 3.0f : 2.0f);

        g.setColour(juce::Colours::black.withAlpha(0.45f));
        g.fillEllipse(c.x - bodyR + 1.5f, c.y - bodyR + 3.0f, bodyR * 2.0f, bodyR * 2.0f);

        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff55585f), c.x - bodyR * 0.5f, c.y - bodyR * 0.7f,
                                               juce::Colour(0xff0c0d0f), c.x + bodyR * 0.6f, c.y + bodyR, true));
        g.fillEllipse(c.x - bodyR, c.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);

        g.setColour(juce::Colour(0xff8a8e98).withAlpha(0.7f));
        g.drawEllipse(c.x - bodyR, c.y - bodyR, bodyR * 2.0f, bodyR * 2.0f, 1.0f);

        const float faceR = bodyR * 0.78f;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2d2f35), c.x, c.y - faceR,
                                               juce::Colour(0xff0f1012), c.x, c.y + faceR, false));
        g.fillEllipse(c.x - faceR, c.y - faceR, faceR * 2.0f, faceR * 2.0f);

        g.setColour(juce::Colour(0xfff4f5f7));
        g.drawLine(juce::Line<float>(polar(angle, bodyR * 0.30f), polar(angle, bodyR * 0.92f)),
                   big ? 2.6f : 2.0f);
    }
};

RoutingView::RoutingView(MEDUSAAudioProcessor& processor)
    : proc(processor)
{
    knobLnF = std::make_unique<KnobLookAndFeel>();

    auto setupKnob = [this](juce::Slider& s, bool big, juce::Colour tick)
    {
        s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setRotaryParameters(juce::degreesToRadians(225.0f), juce::degreesToRadians(495.0f), true);
        s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        s.setLookAndFeel(knobLnF.get());
        s.getProperties().set("big", big);
        s.getProperties().set("tick", tick.toString());
        s.setPopupDisplayEnabled(true, true, this);
        addAndMakeVisible(s);
    };

    // ---- amp knobs
    for (int i = 0; i < 6; ++i)
    {
        setupKnob(ampKnob[i], true, juce::Colour(0xff1b1c1f));
        ampKnobAtt[i] = std::make_unique<SliderAtt>(proc.parameters, kAmpKnobIds[i], ampKnob[i]);

        // printed scale 0-10 (position of the knob)
        auto* sl = &ampKnob[i];
        sl->textFromValueFunction = [sl](double v)
        {
            return juce::String(sl->valueToProportionOfLength(v) * 10.0, 1);
        };
        sl->updateText();
    }

    auto styleBox = [](juce::ComboBox& b)
    {
        b.setColour(juce::ComboBox::backgroundColourId, panelColour);
        b.setColour(juce::ComboBox::textColourId,       textColour);
        b.setColour(juce::ComboBox::outlineColourId,    lineColour.brighter(0.2f));
        b.setColour(juce::ComboBox::arrowColourId,      mutedColour);
        b.setJustificationType(juce::Justification::centredLeft);
    };

    // ---- amp model + preamp switch
    styleBox(ampModelBox);

    if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(proc.parameters.getParameter("ampModel")))
        ampModelBox.addItemList(c->choices, 1);

    addAndMakeVisible(ampModelBox);
    ampModelAtt = std::make_unique<ComboAtt>(proc.parameters, "ampModel", ampModelBox);

    addAndMakeVisible(preampSwitch);
    preampAtt = std::make_unique<ButtonAtt>(proc.parameters, "preampOn", preampSwitch);

    // ---- cabinet / mic (IR library, slot A)
    styleBox(cabBox);
    styleBox(micBox);
    addAndMakeVisible(cabBox);
    addAndMakeVisible(micBox);

    cabBox.onChange = [this]
    {
        const int id = cabBox.getSelectedId();

        if (id < 1 || id >= 1000)
            return;

        fillMicBox(id - 1, -1);

        if (! micItems.empty())
        {
            micBox.setSelectedId(1, juce::dontSendNotification);
            micBox.setEnabled(true);
            selectMic(micItems.front());
        }
    };

    micBox.onChange = [this]
    {
        const int id = micBox.getSelectedId();

        if (id >= 1 && id <= (int) micItems.size())
            selectMic(micItems[(size_t) (id - 1)]);
    };

    refreshCabinetBoxes();

    // ---- pedal knobs
    for (int i = 0; i < kNumPedalKnobs; ++i)
    {
        int owner = 0;

        for (int p = 0; p < 9; ++p)
            if (kRigEditorPedal[p] == pedalKnobs[i].module)
                owner = p;

        knobPedal[i] = owner;

        setupKnob(pedalKnob[i], false,
                  kRigSkins[owner].darkText ? juce::Colour(0xff1b1c1f) : juce::Colour(0xfff0f1f3));

        pedalKnobAtt[i] = std::make_unique<SliderAtt>(proc.parameters, pedalKnobs[i].id, pedalKnob[i]);

        const int unit = pedalKnobs[i].unit;

        pedalKnob[i].textFromValueFunction = [unit](double v)
        {
            if (unit == 0) return juce::String(juce::roundToInt(v * 100.0)) + " %";
            if (unit == 1) return juce::String(juce::roundToInt(v)) + " ms";
            if (unit == 3) return juce::String(v, 2) + " Hz";
            return juce::String(v >= 0.0 ? "+" : "") + juce::String(v, 1) + " dB";
        };
        pedalKnob[i].updateText();
    }

    proc.getRouteOrder(false, cachedOrder[0]);
    proc.getRouteOrder(true,  cachedOrder[1]);

    startTimerHz(20);
}

RoutingView::~RoutingView()
{
    for (auto& s : ampKnob)   s.setLookAndFeel(nullptr);
    for (auto& s : pedalKnob) s.setLookAndFeel(nullptr);
}

// ------------------------------------------------------------------ geometry
juce::Rectangle<float> RoutingView::boardRect() const
{
    const float y = kHeadH + 10.0f;
    const float h = (float) getHeight() - kChainH - 8.0f - y;
    return { 0.0f, y, (float) getWidth(), juce::jmax(150.0f, h) };
}

juce::Rectangle<float> RoutingView::chainRect() const
{
    return { 0.0f, (float) getHeight() - kChainH, (float) getWidth(), kChainH };
}

juce::Rectangle<float> RoutingView::pedalRect(int group, int slot) const
{
    const float W = (float) getWidth();
    const float gap = 10.0f, groupGap = 24.0f;
    const float pw = juce::jmin(104.0f, (W - 48.0f - groupGap - 7.0f * gap) / 9.0f);
    const float total = 9.0f * pw + 7.0f * gap + groupGap;
    const float x0 = (W - total) * 0.5f;

    const float x = group == 0 ? x0 + (float) slot * (pw + gap)
                               : x0 + 3.0f * pw + 2.0f * gap + groupGap + (float) slot * (pw + gap);

    const auto b = boardRect();
    const float ph = juce::jlimit(190.0f, 214.0f, b.getHeight() - 34.0f);

    return { x, b.getY() + 28.0f, pw, ph };
}

juce::Rectangle<float> RoutingView::chainIconRect(int group, int slot) const
{
    const float x = 124.0f + (group == 0 ? 62.0f + 42.0f * (float) slot
                                         : 296.0f + 42.0f * (float) slot);
    return { x, chainRect().getY() + 13.0f, 28.0f, 32.0f };
}

int RoutingView::targetSlotFor(int g, float x) const
{
    int best = 0;
    float bestDist = 1.0e9f;

    for (int s = 0; s < kRigCount[g]; ++s)
    {
        const float d = std::abs(pedalRect(g, s).getCentreX() - x);

        if (d < bestDist) { bestDist = d; best = s; }
    }

    return best;
}

void RoutingView::layoutPedalKnobs()
{
    for (auto& s : pedalKnob)
        s.setBounds(0, 0, 0, 0);

    constexpr int kd = 36;

    for (int grp = 0; grp < 2; ++grp)
    {
        int order[6];
        proc.getRouteOrder(grp == 1, order);

        for (int slot = 0; slot < kRigCount[grp]; ++slot)
        {
            const int p = rigPedalIndex(grp, order[slot]);
            const int ep = kRigEditorPedal[p];

            if (ep < 0)
                continue;

            int idx[4];
            int n = 0;

            for (int i = 0; i < kNumPedalKnobs; ++i)
                if (pedalKnobs[i].module == ep && n < 4)
                    idx[n++] = i;

            const auto r = pedalRect(grp, slot);
            const float cx = r.getCentreX();

            for (int j = 0; j < n; ++j)
            {
                float kx = cx, ky = r.getY() + 30.0f;

                if (n == 2)
                {
                    kx = cx + (j == 0 ? -24.0f : 24.0f);
                    ky = r.getY() + 60.0f;
                }
                else if (n == 3)
                {
                    kx = j == 2 ? cx : cx + (j == 0 ? -24.0f : 24.0f);
                    ky = r.getY() + (j == 2 ? 88.0f : 30.0f);
                }
                else
                {
                    kx = cx + ((j % 2) == 0 ? -24.0f : 24.0f);
                    ky = r.getY() + ((j / 2) == 0 ? 30.0f : 88.0f);
                }

                pedalKnob[idx[j]].setBounds(juce::Rectangle<int>(kd, kd).withCentre(
                    { juce::roundToInt(kx), juce::roundToInt(ky) }));
            }
        }
    }
}

void RoutingView::resized()
{
    // ---- amp head: six knobs on the faceplate, model + preamp switch in the dark pod
    for (int i = 0; i < 6; ++i)
        ampKnob[i].setBounds(juce::Rectangle<int>(58, 58).withCentre({ 214 + 72 * i, 49 }));

    ampModelBox.setBounds(620, 24, 80, 22);
    preampSwitch.setBounds(620, 54, 80, 50);

    // ---- cabinet column
    cabBox.setBounds(900, 28, 104, 24);
    micBox.setBounds(900, 86, 104, 24);
    meterBounds = { 1014, 8, 22, 150 };

    layoutPedalKnobs();
}

// ------------------------------------------------------------ cabinet / mic
void RoutingView::refreshCabinetBoxes()
{
    const auto& lib = proc.getIRLibrary();

    libSize = lib.size();
    shownMicKey = proc.getMicSelection(0);

    cabFolders.clear();

    for (const auto& it : lib)
        cabFolders.addIfNotAlreadyThere(it.folder);

    cabBox.clear(juce::dontSendNotification);
    micBox.clear(juce::dontSendNotification);
    micItems.clear();

    for (int i = 0; i < cabFolders.size(); ++i)
        cabBox.addItem(cabFolders[i], i + 1);

    int selFolder = -1, selItem = -1;

    for (size_t i = 0; i < lib.size(); ++i)
    {
        if (lib[i].key == shownMicKey)
        {
            selItem = (int) i;
            selFolder = cabFolders.indexOf(lib[i].folder);
            break;
        }
    }

    if (selFolder >= 0)
    {
        cabBox.setSelectedId(selFolder + 1, juce::dontSendNotification);
        fillMicBox(selFolder, selItem);
    }
    else if (shownMicKey.isNotEmpty())
    {
        cabBox.addItem("Custom IR file", 1000);
        cabBox.setSelectedId(1000, juce::dontSendNotification);
    }

    cabBox.setTextWhenNothingSelected(lib.empty() ? "No IR found" : "-");
    cabBox.setEnabled(! lib.empty());
    micBox.setEnabled(selFolder >= 0);
}

void RoutingView::fillMicBox(int folderIndex, int selectedLibraryIndex)
{
    micBox.clear(juce::dontSendNotification);
    micItems.clear();

    if (folderIndex < 0 || folderIndex >= cabFolders.size())
        return;

    const auto& lib = proc.getIRLibrary();
    int id = 0;

    for (size_t i = 0; i < lib.size(); ++i)
    {
        if (lib[i].folder != cabFolders[folderIndex])
            continue;

        micItems.push_back((int) i);
        micBox.addItem(lib[i].name, ++id);

        if ((int) i == selectedLibraryIndex)
            micBox.setSelectedId(id, juce::dontSendNotification);
    }
}

void RoutingView::selectMic(int libraryIndex)
{
    const auto& lib = proc.getIRLibrary();

    if (libraryIndex < 0 || libraryIndex >= (int) lib.size())
        return;

    shownMicKey = lib[(size_t) libraryIndex].key;
    proc.setMicSelection(0, shownMicKey);
}

// ------------------------------------------------------------------ drawing
bool RoutingView::isPedalOn(int pedal) const
{
    return proc.parameters.getRawParameterValue(
               kRigOnIds[rigGroupOf(pedal)][rigModuleOf(pedal)])->load() > 0.5f;
}

void RoutingView::drawAmpHead(juce::Graphics& g) const
{
    const juce::Rectangle<float> head(0.0f, 0.0f, kHeadW, kHeadH);

    // shadow + tolex body
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillRoundedRectangle(head.translated(0.0f, 5.0f).reduced(6.0f, 0.0f), 10.0f);

    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff25262a), 0.0f, head.getY(),
                                           juce::Colour(0xff09090b), 0.0f, head.getBottom(), false));
    g.fillRoundedRectangle(head, 10.0f);
    g.setColour(juce::Colour(0xff3a3c42));
    g.drawRoundedRectangle(head.reduced(0.5f), 10.0f, 1.2f);

    // chrome corner protectors
    for (const auto& p : { juce::Point<float>(0.0f, 0.0f), juce::Point<float>(kHeadW - 20.0f, 0.0f),
                           juce::Point<float>(0.0f, kHeadH - 20.0f), juce::Point<float>(kHeadW - 20.0f, kHeadH - 20.0f) })
    {
        const juce::Rectangle<float> c(p.x, p.y, 20.0f, 20.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff2f3f5), c.getX(), c.getY(),
                                               juce::Colour(0xff6c7078), c.getRight(), c.getBottom(), false));
        g.fillRoundedRectangle(c, 4.0f);
        g.setColour(juce::Colour(0xff2a2c30));
        g.drawRoundedRectangle(c, 4.0f, 1.0f);
    }

    // brushed-aluminium faceplate
    const juce::Rectangle<float> plate(12.0f, 12.0f, 700.0f, 100.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe9ebef), 0.0f, plate.getY(),
                                           juce::Colour(0xff9a9da6), 0.0f, plate.getBottom(), false));
    g.fillRoundedRectangle(plate, 4.0f);

    g.setColour(juce::Colours::white.withAlpha(0.10f));
    for (float yy = plate.getY() + 1.0f; yy < plate.getBottom(); yy += 2.0f)
        g.drawHorizontalLine((int) yy, plate.getX() + 2.0f, plate.getRight() - 2.0f);

    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(plate, 4.0f, 1.2f);

    // jewel lamp (lit while the preamp is on)
    {
        const bool on = proc.parameters.getRawParameterValue("preampOn")->load() > 0.5f;
        const juce::Rectangle<float> lamp(22.0f, 20.0f, 12.0f, 12.0f);

        if (on)
        {
            g.setColour(juce::Colour(0xffff2a35).withAlpha(0.25f));
            g.fillEllipse(lamp.expanded(5.0f));
        }

        g.setColour(on ? juce::Colour(0xffff3b30) : juce::Colour(0xff5a2a2a));
        g.fillEllipse(lamp);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawEllipse(lamp, 1.0f);
    }

    // logo
    g.setColour(juce::Colour(0xff1b1c1f));
    g.setFont(rigItalic(34.0f));
    g.drawText("MEDUSA", juce::Rectangle<float>(24.0f, 34.0f, 170.0f, 40.0f), juce::Justification::centredLeft);
    g.setFont(boldFont(11.0f));
    g.drawText("Modern High-Gain", juce::Rectangle<float>(28.0f, 76.0f, 160.0f, 16.0f), juce::Justification::centredLeft);

    // knob labels and the 0 / 10 end marks
    for (int i = 0; i < 6; ++i)
    {
        const auto b = ampKnob[i].getBounds().toFloat();

        g.setColour(juce::Colour(0xff1b1c1f));
        g.setFont(boldFont(11.5f));
        g.drawText(kAmpKnobNames[i], juce::Rectangle<float>(b.getCentreX() - 36.0f, b.getBottom() + 2.0f, 72.0f, 14.0f),
                   juce::Justification::centred);

        g.setFont(boldFont(8.0f));
        g.drawText("0",  juce::Rectangle<float>(b.getX() - 3.0f, b.getBottom() - 11.0f, 12.0f, 10.0f), juce::Justification::centred);
        g.drawText("10", juce::Rectangle<float>(b.getRight() - 9.0f, b.getBottom() - 11.0f, 16.0f, 10.0f), juce::Justification::centred);
    }

    // dark pod for the model selector + preamp switch
    const juce::Rectangle<float> pod(612.0f, 18.0f, 96.0f, 90.0f);
    g.setColour(juce::Colour(0xff101114));
    g.fillRoundedRectangle(pod, 6.0f);
    g.setColour(juce::Colour(0xff32353c));
    g.drawRoundedRectangle(pod.reduced(0.5f), 6.0f, 1.0f);

    // grille cloth
    const juce::Rectangle<float> grille(12.0f, 122.0f, 700.0f, 52.0f);
    g.setColour(juce::Colour(0xff111113));
    g.fillRoundedRectangle(grille, 3.0f);

    g.setColour(juce::Colours::white.withAlpha(0.06f));
    for (float xx = grille.getX() + 2.0f; xx < grille.getRight(); xx += 3.5f)
        g.drawVerticalLine((int) xx, grille.getY() + 2.0f, grille.getBottom() - 2.0f);
    for (float yy = grille.getY() + 2.0f; yy < grille.getBottom(); yy += 3.5f)
        g.drawHorizontalLine((int) yy, grille.getX() + 2.0f, grille.getRight() - 2.0f);

    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.07f), grille.getX(), grille.getY(),
                                           juce::Colours::transparentWhite, grille.getX(), grille.getBottom(), false));
    g.fillRoundedRectangle(grille, 3.0f);

    g.setColour(juce::Colour(0xff9a9da6));
    g.drawRoundedRectangle(grille, 3.0f, 1.6f);
}

void RoutingView::drawCabinet(juce::Graphics& g) const
{
    const juce::Rectangle<float> cab(736.0f, 4.0f, 150.0f, 176.0f);

    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillRoundedRectangle(cab.translated(0.0f, 5.0f).reduced(5.0f, 0.0f), 8.0f);

    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff222326), 0.0f, cab.getY(),
                                           juce::Colour(0xff0a0a0c), 0.0f, cab.getBottom(), false));
    g.fillRoundedRectangle(cab, 8.0f);
    g.setColour(juce::Colour(0xff373a40));
    g.drawRoundedRectangle(cab.reduced(0.5f), 8.0f, 1.2f);

    // speaker cloth
    const auto grille = cab.reduced(10.0f);
    g.setColour(juce::Colour(0xff0b0b0d));
    g.fillRoundedRectangle(grille, 4.0f);

    g.setColour(juce::Colours::white.withAlpha(0.05f));
    for (float xx = grille.getX() + 2.0f; xx < grille.getRight(); xx += 3.0f)
        g.drawVerticalLine((int) xx, grille.getY() + 2.0f, grille.getBottom() - 2.0f);
    for (float yy = grille.getY() + 2.0f; yy < grille.getBottom(); yy += 3.0f)
        g.drawHorizontalLine((int) yy, grille.getX() + 2.0f, grille.getRight() - 2.0f);

    const auto cc = grille.getCentre();

    for (float r : { 62.0f, 46.0f, 20.0f })
    {
        g.setColour(juce::Colours::white.withAlpha(0.06f));
        g.drawEllipse(cc.x - r, cc.y - r, r * 2.0f, r * 2.0f, 1.6f);
    }

    // microphone on a stand
    const float mx = cab.getCentreX() + 6.0f;
    const float my = cab.getCentreY() + 4.0f;

    g.setColour(juce::Colour(0xff17181b));
    g.fillRoundedRectangle(mx - 1.5f, my + 36.0f, 3.0f, cab.getBottom() - my - 36.0f, 1.0f);
    g.fillRoundedRectangle(mx - 26.0f, cab.getBottom() - 8.0f, 52.0f, 5.0f, 2.0f);

    {
        juce::Graphics::ScopedSaveState ss(g);
        g.addTransform(juce::AffineTransform::rotation(juce::degreesToRadians(-12.0f), mx, my));

        const juce::Rectangle<float> body(mx - 10.0f, my - 12.0f, 20.0f, 56.0f);
        juce::ColourGradient cyl(juce::Colour(0xff5f636a), body.getX(), 0.0f,
                                 juce::Colour(0xff5f636a), body.getRight(), 0.0f, false);
        cyl.addColour(0.45, juce::Colour(0xfff0f2f5));
        g.setGradientFill(cyl);
        g.fillRoundedRectangle(body, 6.0f);

        const juce::Rectangle<float> headR(mx - 12.0f, my - 36.0f, 24.0f, 28.0f);
        g.setColour(juce::Colour(0xff25272b));
        g.fillRoundedRectangle(headR, 11.0f);
        g.setColour(juce::Colour(0xffb9bcc4));
        g.drawRoundedRectangle(headR, 11.0f, 1.4f);

        g.setColour(juce::Colours::white.withAlpha(0.13f));
        for (float yy = headR.getY() + 4.0f; yy < headR.getBottom() - 3.0f; yy += 3.0f)
            g.drawHorizontalLine((int) yy, headR.getX() + 4.0f, headR.getRight() - 4.0f);

        g.setColour(juce::Colour(0xff17181b));
        g.fillRect(mx - 10.0f, my - 9.0f, 20.0f, 3.0f);
    }

    g.setColour(juce::Colour(0xff8d909a));
    g.setFont(boldFont(10.0f));
    g.drawText("Cabinet", juce::Rectangle<float>(900.0f, 10.0f, 104.0f, 14.0f), juce::Justification::centredLeft);
    g.drawText("Mic",     juce::Rectangle<float>(900.0f, 68.0f, 104.0f, 14.0f), juce::Justification::centredLeft);
}

void RoutingView::drawMeter(juce::Graphics& g) const
{
    const auto m = meterBounds.toFloat();
    constexpr int segs = 24;
    const float segH = m.getHeight() / (float) segs;
    const int lit = juce::roundToInt(meterLevel * (float) segs);

    g.setColour(juce::Colour(0xff0b0b0d));
    g.fillRoundedRectangle(m.expanded(3.0f), 3.0f);

    for (int i = 0; i < segs; ++i)
    {
        const float frac = (float) i / (float) segs;
        const auto col = frac > 0.88f ? juce::Colour(0xffff4a4a)
                       : frac > 0.70f ? juce::Colour(0xffffc83a)
                                      : juce::Colour(0xff55e86a);
        const bool on = i < lit;

        g.setColour(on ? col : col.withAlpha(0.10f));
        g.fillRect(m.getX() + 1.0f, m.getBottom() - (float) (i + 1) * segH + 1.0f, m.getWidth() - 2.0f, segH - 1.5f);
    }

    g.setColour(juce::Colour(0xff8d909a));
    g.setFont(boldFont(9.0f));
    g.drawText("OUT", m.withTop(m.getBottom() + 5.0f).withHeight(12.0f), juce::Justification::centred);
}

void RoutingView::drawPedal(juce::Graphics& g, juce::Rectangle<float> r, int p, bool ghost) const
{
    const auto& sk = kRigSkins[p];
    const int grp = rigGroupOf(p), mod = rigModuleOf(p);
    const auto textCol = sk.darkText ? juce::Colour(0xff15171a) : juce::Colour(0xfff2f3f5);

    // shadow + body
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.fillRoundedRectangle(r.translated(2.0f, 5.0f), 9.0f);

    g.setGradientFill(juce::ColourGradient(juce::Colour(sk.top), r.getX(), r.getY(),
                                           juce::Colour(sk.bottom), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 9.0f);

    g.setColour(juce::Colours::white.withAlpha(0.28f));
    g.drawRoundedRectangle(r.reduced(1.0f), 8.0f, 1.0f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(r, 9.0f, 1.3f);

    // screws
    for (const auto& s : { juce::Point<float>(r.getX() + 8.0f, r.getY() + 8.0f),
                           juce::Point<float>(r.getRight() - 8.0f, r.getY() + 8.0f) })
    {
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillEllipse(s.x - 3.0f, s.y - 3.0f, 6.0f, 6.0f);
        g.setColour(juce::Colours::white.withAlpha(0.35f));
        g.drawLine(s.x - 2.0f, s.y + 1.0f, s.x + 2.0f, s.y - 1.0f, 0.8f);
    }

    // graphic EQ: nine little faders instead of knobs
    if (p == 3 && ! ghost)
    {
        const float barW = 6.0f, barGap = 3.5f;
        const float total = 9.0f * barW + 8.0f * barGap;
        const float bx0 = r.getCentreX() - total * 0.5f;
        const float top = r.getY() + 20.0f;

        for (int b = 0; b < 9; ++b)
        {
            const float v = proc.parameters.getRawParameterValue("eqBand" + juce::String(b + 1))->load();
            const float bx = bx0 + (float) b * (barW + barGap);
            const float capY = top + 40.0f - juce::jlimit(-12.0f, 12.0f, v) / 12.0f * 36.0f;

            g.setColour(juce::Colours::black.withAlpha(0.55f));
            g.fillRoundedRectangle(bx, top, barW, 80.0f, 3.0f);
            g.setColour(juce::Colour(sk.led).withAlpha(0.8f));
            g.fillRect(bx + 1.5f, juce::jmin(capY, top + 40.0f), barW - 3.0f, std::abs(capY - (top + 40.0f)));
            g.setColour(juce::Colour(0xffe9ebee));
            g.fillRoundedRectangle(bx - 2.0f, capY - 3.0f, barW + 4.0f, 6.0f, 2.0f);
        }
    }

    // doubler: two slightly shifted waves
    if (p == 4 && ! ghost)
    {
        const float cy = r.getY() + 60.0f;

        for (int w = 0; w < 2; ++w)
        {
            juce::Path wave;

            for (float x = 0.0f; x <= 64.0f; x += 2.0f)
            {
                const float yy = cy + std::sin(x * 0.19f + (float) w * 0.9f) * (w == 0 ? 14.0f : 11.0f);

                if (x == 0.0f) wave.startNewSubPath(r.getCentreX() - 32.0f, yy);
                else           wave.lineTo(r.getCentreX() - 32.0f + x, yy);
            }

            g.setColour(w == 0 ? juce::Colour(sk.led) : juce::Colours::white.withAlpha(0.7f));
            g.strokePath(wave, juce::PathStrokeType(2.0f));
        }
    }

    // name plate
    g.setColour(textCol);
    g.setFont(rigItalic(juce::String(sk.title).length() > 9 ? 13.5f : 15.0f));
    g.drawText(sk.title, juce::Rectangle<float>(r.getX() + 2.0f, r.getY() + 120.0f, r.getWidth() - 4.0f, 20.0f),
               juce::Justification::centred);

    g.setColour(textCol.withAlpha(0.75f));
    g.setFont(boldFont(8.0f));
    g.drawText(kRigNotes[grp][mod], juce::Rectangle<float>(r.getX() + 2.0f, r.getY() + 140.0f, r.getWidth() - 4.0f, 12.0f),
               juce::Justification::centred);

    // LED + footswitch
    const bool on = isPedalOn(p);
    const juce::Point<float> led(r.getCentreX(), r.getBottom() - 52.0f);

    if (on)
    {
        g.setColour(juce::Colour(sk.led).withAlpha(0.30f));
        g.fillEllipse(led.x - 9.0f, led.y - 9.0f, 18.0f, 18.0f);
    }

    g.setColour(on ? juce::Colour(sk.led) : juce::Colours::black.withAlpha(0.55f));
    g.fillEllipse(led.x - 4.5f, led.y - 4.5f, 9.0f, 9.0f);
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawEllipse(led.x - 4.5f, led.y - 4.5f, 9.0f, 9.0f, 1.0f);

    const juce::Point<float> fc(r.getCentreX(), r.getBottom() - 30.0f);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillEllipse(fc.x - 15.0f, fc.y - 12.0f, 30.0f, 30.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xfff5f6f8), fc.x - 8.0f, fc.y - 12.0f,
                                           juce::Colour(0xff5f636b), fc.x + 10.0f, fc.y + 14.0f, true));
    g.fillEllipse(fc.x - 13.0f, fc.y - 13.0f, 26.0f, 26.0f);
    g.setColour(juce::Colour(0xff2b2d31));
    g.drawEllipse(fc.x - 13.0f, fc.y - 13.0f, 26.0f, 26.0f, 1.2f);
    g.setColour(juce::Colours::black.withAlpha(0.25f));
    g.drawEllipse(fc.x - 6.0f, fc.y - 6.0f, 12.0f, 12.0f, 1.0f);
}

void RoutingView::drawBoard(juce::Graphics& g) const
{
    const auto b = boardRect();

    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1d1e22), 0.0f, b.getY(),
                                           juce::Colour(0xff0d0d0f), 0.0f, b.getBottom(), false));
    g.fillRoundedRectangle(b, 10.0f);

    g.setColour(juce::Colours::white.withAlpha(0.025f));
    for (float yy = b.getY() + 3.0f; yy < b.getBottom(); yy += 4.0f)
        g.drawHorizontalLine((int) yy, b.getX() + 4.0f, b.getRight() - 4.0f);

    g.setColour(juce::Colour(0xff2c2e34));
    g.drawRoundedRectangle(b.reduced(0.5f), 10.0f, 1.2f);

    // group captions
    g.setColour(juce::Colour(0xff7d818b));
    g.setFont(boldFont(9.0f));

    const auto pre0 = pedalRect(0, 0), pre2 = pedalRect(0, 2);
    const auto post0 = pedalRect(1, 0), post5 = pedalRect(1, 5);

    g.drawText("INPUT  >  PRE-AMP PEDALS  >  AMP",
               juce::Rectangle<float>(pre0.getX(), b.getY() + 8.0f, pre2.getRight() - pre0.getX(), 14.0f),
               juce::Justification::centred);
    g.drawText("CABINET  >  POST-CABINET EFFECTS  >  OUTPUT",
               juce::Rectangle<float>(post0.getX(), b.getY() + 8.0f, post5.getRight() - post0.getX(), 14.0f),
               juce::Justification::centred);

    // patch cables between neighbouring pedals of a group
    for (int grp = 0; grp < 2; ++grp)
    {
        for (int sl = 0; sl < kRigCount[grp] - 1; ++sl)
        {
            const auto a = pedalRect(grp, sl), c = pedalRect(grp, sl + 1);
            const juce::Point<float> p1(a.getRight() - 12.0f, a.getY() - 3.0f);
            const juce::Point<float> p2(c.getX() + 12.0f, c.getY() - 3.0f);

            juce::Path cable;
            cable.startNewSubPath(p1);
            cable.cubicTo(p1.x, p1.y - 22.0f, p2.x, p2.y - 22.0f, p2.x, p2.y);

            g.setColour(juce::Colour(0xff08080a));
            g.strokePath(cable, juce::PathStrokeType(4.2f));
            g.setColour(juce::Colour(0xff40434a));
            g.strokePath(cable, juce::PathStrokeType(1.1f));

            for (const auto& jp : { p1, p2 })
            {
                g.setColour(juce::Colour(0xffb5b8c0));
                g.fillRoundedRectangle(jp.x - 5.0f, jp.y - 4.0f, 10.0f, 7.0f, 2.0f);
            }
        }
    }

    // the pedals, in signal order
    for (int grp = 0; grp < 2; ++grp)
    {
        int order[6];
        proc.getRouteOrder(grp == 1, order);

        for (int sl = 0; sl < kRigCount[grp]; ++sl)
        {
            const int p = rigPedalIndex(grp, order[sl]);
            drawPedal(g, pedalRect(grp, sl), p, false);

            // slot number
            g.setColour((kRigSkins[p].darkText ? juce::Colours::black : juce::Colours::white).withAlpha(0.45f));
            g.setFont(boldFont(8.5f));
            const auto r = pedalRect(grp, sl);
            g.drawText(juce::String(sl + 1), juce::Rectangle<float>(r.getRight() - 20.0f, r.getBottom() - 17.0f, 14.0f, 12.0f),
                       juce::Justification::centredRight);
        }
    }

    // knob captions
    for (int i = 0; i < kNumPedalKnobs; ++i)
    {
        const auto kb = pedalKnob[i].getBounds().toFloat();

        if (kb.isEmpty())
            continue;

        g.setColour(kRigSkins[knobPedal[i]].darkText ? juce::Colour(0xff15171a) : juce::Colour(0xfff2f3f5));
        g.setFont(boldFont(7.5f));
        g.drawText(pedalKnobs[i].name, juce::Rectangle<float>(kb.getCentreX() - 26.0f, kb.getBottom() + 1.0f, 52.0f, 11.0f),
                   juce::Justification::centred);
    }
}

void RoutingView::drawChain(juce::Graphics& g) const
{
    const auto c = chainRect();

    g.setColour(panelColour);
    g.fillRoundedRectangle(c, 8.0f);
    g.setColour(lineColour.brighter(0.2f));
    g.drawRoundedRectangle(c.reduced(0.5f), 8.0f, 1.0f);

    g.setColour(textColour);
    g.setFont(boldFont(12.0f));
    g.drawText("Signal Chain :", juce::Rectangle<float>(16.0f, c.getY(), 104.0f, c.getHeight()),
               juce::Justification::centredLeft);

    // ordered elements: INPUT, 3 pedals, AMP, CAB, 6 pedals, OUT
    struct Item { juce::Rectangle<float> r; int pedal; juce::String text; };
    std::vector<Item> items;

    const float y = c.getY() + 13.0f;
    items.push_back({ { 124.0f, y, 48.0f, 32.0f }, -1, "INPUT" });

    int order[2][6];
    proc.getRouteOrder(false, order[0]);
    proc.getRouteOrder(true,  order[1]);

    for (int s = 0; s < 3; ++s)
        items.push_back({ chainIconRect(0, s), rigPedalIndex(0, order[0][s]), {} });

    items.push_back({ { 312.0f, y, 40.0f, 32.0f }, -1, "AMP" });
    items.push_back({ { 366.0f, y, 40.0f, 32.0f }, -1, "CAB" });

    for (int s = 0; s < 6; ++s)
        items.push_back({ chainIconRect(1, s), rigPedalIndex(1, order[1][s]), {} });

    items.push_back({ { 672.0f, y, 44.0f, 32.0f }, -1, "OUT" });

    for (size_t k = 0; k + 1 < items.size(); ++k)
    {
        const float x1 = items[k].r.getRight() + 2.0f, x2 = items[k + 1].r.getX() - 2.0f;
        const float ay = y + 16.0f;

        g.setColour(juce::Colour(0xff6c717b));
        g.drawLine(x1, ay, x2, ay, 1.3f);
        juce::Path head;
        head.addTriangle(x2, ay, x2 - 4.5f, ay - 3.0f, x2 - 4.5f, ay + 3.0f);
        g.fillPath(head);
    }

    for (const auto& it : items)
    {
        if (it.pedal < 0)
        {
            g.setColour(juce::Colour(0xff0e0f11));
            g.fillRoundedRectangle(it.r, 5.0f);
            g.setColour(juce::Colour(0xff4a4e56));
            g.drawRoundedRectangle(it.r.reduced(0.5f), 5.0f, 1.0f);
            g.setColour(juce::Colour(0xffe6e6e6));
            g.setFont(boldFont(9.5f));
            g.drawText(it.text, it.r, juce::Justification::centred);
            continue;
        }

        const auto& sk = kRigSkins[it.pedal];
        const bool on = isPedalOn(it.pedal);

        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillRoundedRectangle(it.r.translated(1.0f, 2.0f), 4.0f);
        g.setGradientFill(juce::ColourGradient(juce::Colour(sk.top).withAlpha(on ? 1.0f : 0.35f), it.r.getX(), it.r.getY(),
                                               juce::Colour(sk.bottom).withAlpha(on ? 1.0f : 0.35f), it.r.getX(), it.r.getBottom(), false));
        g.fillRoundedRectangle(it.r, 4.0f);
        g.setColour(juce::Colours::black.withAlpha(0.6f));
        g.drawRoundedRectangle(it.r, 4.0f, 1.0f);

        g.setColour(on ? juce::Colour(sk.led) : juce::Colours::black.withAlpha(0.5f));
        g.fillEllipse(it.r.getCentreX() - 2.5f, it.r.getY() + 5.0f, 5.0f, 5.0f);

        g.setColour((sk.darkText ? juce::Colours::black : juce::Colours::white).withAlpha(on ? 0.8f : 0.4f));
        g.setFont(boldFont(6.5f));
        g.drawText(juce::String(sk.title).toUpperCase().substring(0, 5),
                   it.r.withTrimmedTop(14.0f), juce::Justification::centred);
    }

    g.setColour(juce::Colour(0xff6c717b));
    g.setFont(rigPlain(10.5f));
    g.drawText("drag a pedal sideways to change the order  |  click a footswitch (or a chain icon) to switch it on / off",
               juce::Rectangle<float>(734.0f, c.getY(), c.getWidth() - 750.0f, c.getHeight()),
               juce::Justification::centredLeft);
}

void RoutingView::paint(juce::Graphics& g)
{
    drawAmpHead(g);
    drawCabinet(g);
    drawMeter(g);
    drawBoard(g);
    drawChain(g);
}

void RoutingView::paintOverChildren(juce::Graphics& g)
{
    if (! dragging)
        return;

    const auto from = pedalRect(dragGroup, dragFrom);

    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(from, 9.0f);

    if (dragTarget != dragFrom)
    {
        const auto t = pedalRect(dragGroup, dragTarget);
        const float lx = dragTarget < dragFrom ? t.getX() - 5.0f : t.getRight() + 5.0f;

        g.setColour(juce::Colour(0xffffd24a));
        g.fillRoundedRectangle(lx - 1.5f, t.getY() - 8.0f, 3.0f, t.getHeight() + 16.0f, 1.5f);
    }

    g.beginTransparencyLayer(0.85f);
    drawPedal(g, from.withPosition(dragMouse - dragGrab), rigPedalIndex(dragGroup, dragModule), true);
    g.endTransparencyLayer();
}

// -------------------------------------------------------------------- mouse
RoutingView::Hit RoutingView::hitTest(juce::Point<float> pt) const
{
    Hit h;

    for (int grp = 0; grp < 2; ++grp)
    {
        for (int sl = 0; sl < kRigCount[grp]; ++sl)
        {
            if (pedalRect(grp, sl).contains(pt))
            {
                const auto r = pedalRect(grp, sl);
                h.group = grp;
                h.slot = sl;
                h.foot = pt.getDistanceFrom({ r.getCentreX(), r.getBottom() - 30.0f }) <= 20.0f;
                return h;
            }

            if (chainIconRect(grp, sl).contains(pt))
            {
                h.group = grp;
                h.slot = sl;
                h.chain = true;
                return h;
            }
        }
    }

    return h;
}

void RoutingView::togglePedal(int grp, int module)
{
    if (auto* p = proc.parameters.getParameter(kRigOnIds[grp][module]))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->getValue() > 0.5f ? 0.0f : 1.0f);
        p->endChangeGesture();
    }

    repaint();
}

void RoutingView::mouseDown(const juce::MouseEvent& e)
{
    press = hitTest(e.position);
    pressPos = e.position;
    dragging = false;
}

void RoutingView::mouseDrag(const juce::MouseEvent& e)
{
    if (press.group < 0 || press.chain)
        return;

    if (! dragging)
    {
        if (e.position.getDistanceFrom(pressPos) < 6.0f)
            return;

        int order[6];
        proc.getRouteOrder(press.group == 1, order);

        dragging   = true;
        dragGroup  = press.group;
        dragFrom   = press.slot;
        dragModule = order[press.slot];
        dragGrab   = pressPos - pedalRect(dragGroup, dragFrom).getPosition();
    }

    dragMouse  = e.position;
    dragTarget = targetSlotFor(dragGroup, e.position.x - dragGrab.x + pedalRect(dragGroup, 0).getWidth() * 0.5f);
    repaint();
}

void RoutingView::mouseUp(const juce::MouseEvent&)
{
    if (dragging)
    {
        const int grp = dragGroup;
        const int n = kRigCount[grp];

        if (dragTarget >= 0 && dragTarget != dragFrom)
        {
            int order[6];
            proc.getRouteOrder(grp == 1, order);

            std::vector<int> v(order, order + n);
            v.erase(v.begin() + dragFrom);
            v.insert(v.begin() + dragTarget, dragModule);

            for (int i = 0; i < n; ++i)
                order[i] = v[(size_t) i];

            proc.setRouteOrder(grp == 1, order);

            for (int i = 0; i < n; ++i)
                cachedOrder[grp][i] = order[i];

            layoutPedalKnobs();
        }

        dragging = false;
        dragGroup = dragModule = dragFrom = dragTarget = -1;
        repaint();
    }
    else if (press.group >= 0 && (press.foot || press.chain))
    {
        int order[6];
        proc.getRouteOrder(press.group == 1, order);
        togglePedal(press.group, order[press.slot]);
    }

    press = {};
}

void RoutingView::timerCallback()
{
    if (! isShowing())
        return;

    // routing changed from outside (preset / host recall)?
    bool changed = false;

    for (int grp = 0; grp < 2; ++grp)
    {
        int order[6] {};
        proc.getRouteOrder(grp == 1, order);

        for (int i = 0; i < kRigCount[grp]; ++i)
        {
            if (order[i] != cachedOrder[grp][i])
            {
                cachedOrder[grp][i] = order[i];
                changed = true;
            }
        }
    }

    if (changed)
        layoutPedalKnobs();

    // IR library / selection changed?
    if (proc.getIRLibrary().size() != libSize || proc.getMicSelection(0) != shownMicKey)
        refreshCabinetBoxes();

    // output meter
    {
        const float db = juce::Decibels::gainToDecibels(proc.getOutputPeak(), -60.0f);
        const float lvl = juce::jlimit(0.0f, 1.0f, juce::jmap(db, -60.0f, 0.0f, 0.0f, 1.0f));
        meterLevel = lvl > meterLevel ? lvl : meterLevel * 0.88f + lvl * 0.12f;
    }

    // anything that is drawn but not a child component (lamps, EQ faders)
    unsigned key = 17u;

    for (int p = 0; p < 9; ++p)
        key = key * 31u + (isPedalOn(p) ? 1u : 0u);

    key = key * 31u + (proc.parameters.getRawParameterValue("preampOn")->load() > 0.5f ? 1u : 0u);

    for (int b = 1; b <= 9; ++b)
        key = key * 31u + (unsigned) juce::roundToInt(
                  proc.parameters.getRawParameterValue("eqBand" + juce::String(b))->load() * 10.0f);

    if (changed || key != stateKey)
    {
        stateKey = key;
        repaint();
    }
    else
    {
        repaint(meterBounds.expanded(4, 24));
    }
}

void MEDUSAAudioProcessorEditor::showAudioSettings()
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned(new AudioSettingsContent(holder->deviceManager,
                                                    holder->shouldMuteInput,
                                                    audioProcessor.parameters));
        o.content->setSize(460, 680);
        o.dialogTitle = "Audio Settings";
        o.dialogBackgroundColour = juce::Colour(0xff15161b);
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = false;
        o.resizable = false;
        o.componentToCentreAround = this;

        if (auto* dw = o.create())
        {
            dw->setTitleBarHeight(0);   // the content draws its own header
            dw->centreAroundComponent(this, dw->getWidth(), dw->getHeight());
            dw->setVisible(true);
            dw->enterModalState(true, nullptr, true);
        }
    }
   #endif
}

void MEDUSAAudioProcessorEditor::mouseUp(const juce::MouseEvent& e)
{
    // Credit line -> author's Facebook page
    if (e.mouseWasClicked() && creditBounds.contains(e.getPosition()))
    {
        juce::URL(kCreditUrl).launchInDefaultBrowser();
        return;
    }

    // Pedal footswitches (page 2)
    if (e.mouseWasClicked() && currentPage == 2)
    {
        for (int m = 0; m < kNumPedals; ++m)
        {
            if (pedalSwitches[m] != nullptr && pedalFootBounds[m].contains(e.getPosition()))
            {
                pedalSwitches[m]->setToggleState(! pedalSwitches[m]->getToggleState(),
                                                 juce::sendNotificationSync);
                repaint();
                return;
            }
        }
    }

    // Preset selector in the top bar opens the preset list
    if (e.getDistanceFromDragStart() < 12
        && presetBounds.contains(e.getMouseDownPosition())
        && presetBounds.contains(e.getPosition()))
        showPresetMenu();
}

void MEDUSAAudioProcessorEditor::updateReadouts()
{
    for (auto& r : readouts)
    {
        const auto text = r.first->getTextFromValue(r.first->getValue());

        if (r.second->getText() != text)
            r.second->setText(text, juce::dontSendNotification);
    }
}

void MEDUSAAudioProcessorEditor::timerCallback()
{
    if (currentPage == 1)
    {
        irFileLabel.setText(audioProcessor.getCabinetStatus(), juce::dontSendNotification);

        repaint(cabinetViewBounds);
    }

    auto toLevel = [](float peak)
    {
        const float db = juce::Decibels::gainToDecibels(peak, -60.0f);
        return juce::jlimit(0.0f, 1.0f, juce::jmap(db, -60.0f, 0.0f, 0.0f, 1.0f));
    };

    const float newIn  = toLevel(audioProcessor.getInputPeak());
    const float newOut = toLevel(audioProcessor.getOutputPeak());

    inLevel  = newIn  > inLevel  ? newIn  : inLevel  * 0.88f + newIn  * 0.12f;
    outLevel = newOut > outLevel ? newOut : outLevel * 0.88f + newOut * 0.12f;

    updateReadouts();

    if (currentPage == 4)
        updateTuner();

    if (currentPage == 5)
        updateEqLabels();

    // credit hover is cleared when the mouse leaves the footer / window
    if (creditHover && ! (isMouseOver(true) && creditBounds.contains(getMouseXYRelative())))
    {
        creditHover = false;
        repaint(creditBounds.expanded(4));
    }

    // Tubes warm up slowly (~1 s) and cool down faster
    {
        const float target = preampOnSwitch.getToggleState() ? 1.0f : 0.0f;
        const float step = target > tubeGlow ? 0.035f : 0.08f;
        const float newGlow = tubeGlow + juce::jlimit(-step, step, target - tubeGlow);

        if (newGlow != tubeGlow)
        {
            tubeGlow = newGlow;

            if (currentPage == 0)
                repaint(artBounds);
        }
    }

    repaint(inMeterBounds.expanded(2));
    repaint(outMeterBounds.expanded(2));
}

// -----------------------------------------------------------------------------
// Tuner
// -----------------------------------------------------------------------------
namespace
{
    // YIN pitch detector. x must hold at least W + tauMax samples.
    // Returns the frequency in Hz, or -1 if no clear pitch was found.
    float detectPitchYin(const float* x, int W, int tauMax, float sampleRate)
    {
        std::vector<float> d((size_t) tauMax, 0.0f), cmnd((size_t) tauMax, 1.0f);

        for (int tau = 1; tau < tauMax; ++tau)
        {
            float sum = 0.0f;

            for (int j = 0; j < W; ++j)
            {
                const float diff = x[j] - x[j + tau];
                sum += diff * diff;
            }

            d[(size_t) tau] = sum;
        }

        float running = 0.0f;

        for (int tau = 1; tau < tauMax; ++tau)
        {
            running += d[(size_t) tau];
            cmnd[(size_t) tau] = running > 0.0f ? d[(size_t) tau] * (float) tau / running
                                                : 1.0f;
        }

        int best = -1;

        for (int tau = 2; tau < tauMax - 1; ++tau)
        {
            if (cmnd[(size_t) tau] < 0.15f)
            {
                while (tau + 1 < tauMax - 1 && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                    ++tau;

                best = tau;
                break;
            }
        }

        if (best < 0)
            return -1.0f;

        const float s0 = cmnd[(size_t) best - 1];
        const float s1 = cmnd[(size_t) best];
        const float s2 = cmnd[(size_t) best + 1];
        const float denom = s0 - 2.0f * s1 + s2;
        const float shift = std::abs(denom) > 1.0e-9f ? 0.5f * (s0 - s2) / denom : 0.0f;

        return sampleRate / ((float) best + shift);
    }
}

void MEDUSAAudioProcessorEditor::updateTuner()
{
    const double sr = audioProcessor.getSampleRate();

    if (sr <= 0.0)
        return;

    // Decimate to about 11 kHz so low 7/8-string notes fit in a short window.
    const int factor = juce::jmax(1, (int) std::lround(sr / 11025.0));
    const int decN = 2048;
    const int window = 1024;
    const size_t rawN = (size_t) (decN * factor);

    float chunk[2048];

    for (int guard = 0; guard < 16; ++guard)
    {
        const int n = audioProcessor.readTunerSamples(chunk, 2048);

        if (n <= 0)
            break;

        tunerBuffer.insert(tunerBuffer.end(), chunk, chunk + n);
    }

    if (tunerBuffer.size() > rawN)
        tunerBuffer.erase(tunerBuffer.begin(),
                          tunerBuffer.begin() + (std::ptrdiff_t) (tunerBuffer.size() - rawN));

    float freq = -1.0f;

    if (tunerBuffer.size() >= rawN)
    {
        std::vector<float> x((size_t) decN);
        float mean = 0.0f;

        for (int k = 0; k < decN; ++k)
        {
            float sum = 0.0f;

            for (int j = 0; j < factor; ++j)
                sum += tunerBuffer[(size_t) (k * factor + j)];

            x[(size_t) k] = sum / (float) factor;
            mean += x[(size_t) k];
        }

        mean /= (float) decN;

        float energy = 0.0f;

        for (auto& v : x)
        {
            v -= mean;
            energy += v * v;
        }

        const float rms = std::sqrt(energy / (float) decN);

        if (rms > 0.002f)
            freq = detectPitchYin(x.data(), window, decN - window,
                                  (float) (sr / (double) factor));

        if (freq < 15.0f || freq > 2000.0f)
            freq = -1.0f;
    }

    if (freq > 0.0f)
    {
        if (tunerFreq > 0.0f && std::abs(freq / tunerFreq - 1.0f) < 0.03f)
            tunerFreq = tunerFreq * 0.5f + freq * 0.5f;
        else
            tunerFreq = freq;

        tunerHold = 10;   // keep showing the note for ~0.3 s after the signal drops
    }
    else if (tunerHold > 0)
    {
        if (--tunerHold == 0)
            tunerFreq = 0.0f;
    }

    if (tunerHold > 0 && tunerFreq > 0.0f)
    {
        const float ref = audioProcessor.parameters.getRawParameterValue("tunerRef")->load();
        const float midi = 69.0f + 12.0f * std::log2(tunerFreq / ref);
        const int nearest = (int) std::lround(midi);

        tunerCents = (midi - (float) nearest) * 100.0f;
        tunerNote = juce::MidiMessage::getMidiNoteName(nearest, true, true, 4);
    }

    const float target = tunerHold > 0 ? juce::jlimit(-50.0f, 50.0f, tunerCents) : 0.0f;
    tunerNeedle += (target - tunerNeedle) * 0.35f;

    repaint(tunerBounds);
}

void MEDUSAAudioProcessorEditor::drawTuner(
    juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setColour(juce::Colour(0xff0b0c0f));
    g.fillRoundedRectangle(area, 8.0f);
    g.setColour(juce::Colour(0xff3a3e47));
    g.drawRoundedRectangle(area, 8.0f, 1.2f);

    const bool active = tunerHold > 0 && tunerFreq > 0.0f;
    const float absCents = std::abs(tunerCents);

    const juce::Colour okColour { 0xff3ecf6e };
    const juce::Colour warnColour { 0xffe7b83a };

    const juce::Colour mainColour = ! active          ? mutedColour.withAlpha(0.5f)
                                  : absCents < 5.0f   ? okColour
                                  : absCents < 20.0f  ? warnColour
                                                      : accentColour.brighter(0.25f);

    g.setColour(mainColour);
    g.setFont(boldFont(110.0f));
    g.drawText(active ? tunerNote : juce::String("--"),
               area.withTrimmedTop(24.0f).withHeight(130.0f),
               juce::Justification::centred, false);

    g.setColour(mutedColour);
    g.setFont(boldFont(14.0f));
    g.drawText(active ? juce::String(tunerFreq, 2) + " Hz   " +
                        (tunerCents >= 0.0f ? "+" : "") + juce::String(tunerCents, 1) + " cents"
                      : juce::String("PLAY A NOTE"),
               area.withTrimmedTop(160.0f).withHeight(22.0f),
               juce::Justification::centred, false);

    const float left = area.getX() + 44.0f;
    const float right = area.getRight() - 44.0f;
    const float midX = (left + right) * 0.5f;
    const float barY = area.getBottom() - 110.0f;
    const float halfW = (right - left) * 0.5f;

    g.setColour(juce::Colour(0xff15161a));
    g.fillRoundedRectangle(left - 10.0f, barY - 34.0f, right - left + 20.0f, 84.0f, 8.0f);

    g.setColour(okColour.withAlpha(0.20f));
    g.fillRect(midX - halfW * 0.1f, barY - 28.0f, halfW * 0.2f, 56.0f);

    for (int i = -5; i <= 5; ++i)
    {
        const float tx = midX + (float) i / 5.0f * halfW;
        const bool major = (i == 0 || std::abs(i) == 5);

        g.setColour(i == 0 ? okColour : printColour.withAlpha(major ? 0.9f : 0.5f));
        g.drawLine(tx, barY - (major ? 24.0f : 16.0f), tx, barY + (major ? 24.0f : 16.0f),
                   major ? 2.0f : 1.2f);
    }

    g.setColour(mutedColour);
    g.setFont(boldFont(10.0f));
    g.drawText("-50", juce::Rectangle<float>(left - 20.0f, barY + 28.0f, 40.0f, 12.0f),
               juce::Justification::centred, false);
    g.drawText("0", juce::Rectangle<float>(midX - 20.0f, barY + 28.0f, 40.0f, 12.0f),
               juce::Justification::centred, false);
    g.drawText("+50", juce::Rectangle<float>(right - 20.0f, barY + 28.0f, 40.0f, 12.0f),
               juce::Justification::centred, false);

    g.drawText("FLAT", juce::Rectangle<float>(left, barY - 32.0f, 60.0f, 12.0f),
               juce::Justification::centredLeft, false);
    g.drawText("SHARP", juce::Rectangle<float>(right - 60.0f, barY - 32.0f, 60.0f, 12.0f),
               juce::Justification::centredRight, false);

    if (active)
    {
        const float nx = midX + juce::jlimit(-50.0f, 50.0f, tunerNeedle) / 50.0f * halfW;

        g.setColour(mainColour.withAlpha(0.3f));
        g.drawLine(nx, barY - 26.0f, nx, barY + 26.0f, 7.0f);
        g.setColour(mainColour);
        g.drawLine(nx, barY - 26.0f, nx, barY + 26.0f, 3.0f);
    }
}

// Static part of the stompboxes (body, brushed metal, jacks, printed text,
// knob scale dots, footswitch housing). Rebuilt on resize.
void MEDUSAAudioProcessorEditor::renderPedalCache()
{
    for (int m = 0; m < kNumPedals; ++m)
    {
        const auto pb = pedalBounds[m];

        if (pb.isEmpty())
        {
            pedalBodyCache[m] = juce::Image();
            continue;
        }

        const float w = (float) pb.getWidth();
        const float h = (float) pb.getHeight();

        juce::Image img(juce::Image::ARGB, pb.getWidth() + pedalPad * 2,
                        pb.getHeight() + pedalPad * 2, true);
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::translation((float) pedalPad,
                                                          (float) pedalPad));

        const auto body = juce::Rectangle<float>(0.0f, 0.0f, w, h);
        const auto accent = pedalAccent[m];

        // soft shadow
        for (int i = 0; i < 6; ++i)
        {
            g.setColour(juce::Colours::black.withAlpha(0.10f));
            g.fillRoundedRectangle(body.expanded((float) i * 1.5f).translated(0.0f, 4.0f),
                                   16.0f + (float) i);
        }

        // side jacks (input left / output right)
        for (int side = 0; side < 2; ++side)
        {
            const float jx = side == 0 ? -10.0f : w - 4.0f;
            const juce::Rectangle<float> jack(jx, h * 0.40f, 14.0f, 32.0f);

            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xff9a9fa9), jack.getX(), jack.getY(),
                juce::Colour(0xff25282e), jack.getX(), jack.getBottom(), false));
            g.fillRoundedRectangle(jack, 3.0f);
            g.setColour(juce::Colours::black.withAlpha(0.65f));
            g.drawRoundedRectangle(jack, 3.0f, 1.0f);
        }

        // body
        g.setGradientFill(juce::ColourGradient(pedalTop[m], 0.0f, 0.0f,
                                               pedalBottom[m], 0.0f, h, false));
        g.fillRoundedRectangle(body, 14.0f);

        {
            juce::Graphics::ScopedSaveState state(g);

            juce::Path clip;
            clip.addRoundedRectangle(body, 14.0f);
            g.reduceClipRegion(clip, juce::AffineTransform());

            // brushed metal
            juce::Random rnd(1234 + m);

            for (float x = 1.0f; x < w; x += 1.5f)
            {
                const float a = rnd.nextFloat();
                g.setColour((a > 0.5f ? juce::Colours::white : juce::Colours::black)
                                .withAlpha(0.012f + a * 0.035f));
                g.fillRect(x, 0.0f, 1.0f, h);
            }

            // top sheen
            g.setGradientFill(juce::ColourGradient(
                juce::Colours::white.withAlpha(0.11f), 0.0f, 0.0f,
                juce::Colours::white.withAlpha(0.0f), 0.0f, 110.0f, false));
            g.fillRect(body);

            // left edge light
            g.setGradientFill(juce::ColourGradient(
                juce::Colours::white.withAlpha(0.08f), 0.0f, 0.0f,
                juce::Colours::white.withAlpha(0.0f), 22.0f, 0.0f, false));
            g.fillRect(body);
        }

        g.setColour(juce::Colours::black.withAlpha(0.75f));
        g.drawRoundedRectangle(body, 14.0f, 1.6f);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawRoundedRectangle(body.reduced(1.8f), 12.5f, 1.0f);

        // dotted scale around every knob of this pedal
        for (int i = 0; i < kNumPedalKnobs; ++i)
        {
            if (pedalKnobs[i].module != m)
                continue;

            const auto kc = pedalKnobCentre(i, juce::Rectangle<int>(0, 0, pb.getWidth(),
                                                                    pb.getHeight()));
            const float start = juce::degreesToRadians(225.0f);
            const float end   = juce::degreesToRadians(495.0f);

            g.setColour(juce::Colours::white.withAlpha(0.42f));

            for (int d = 0; d <= 10; ++d)
            {
                const float a = start + (end - start) * (float) d / 10.0f;
                const float dx = (float) kc.x + std::sin(a) * 41.0f;
                const float dy = (float) kc.y - std::cos(a) * 41.0f;
                g.fillEllipse(dx - 1.0f, dy - 1.0f, 2.0f, 2.0f);
            }
        }

        // delay: LCD frame
        if (m == pedalDelayModule)
        {
            const juce::Rectangle<float> lcd(w * 0.5f - 52.0f, 14.0f, 104.0f, 26.0f);

            g.setColour(juce::Colour(0xff08060f));
            g.fillRoundedRectangle(lcd, 4.0f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.drawRoundedRectangle(lcd, 4.0f, 1.0f);
        }

        // title + subtitle
        g.setColour(textColour);
        g.setFont(boldFont(30.0f));
        g.drawText(pedalTitles[m], juce::Rectangle<float>(0.0f, (float) pedalTitleY, w, 36.0f),
                   juce::Justification::centred, false);

        g.setColour(accent.withAlpha(0.65f));
        g.setFont(boldFont(8.5f));
        g.drawText(pedalSubtitles[m], juce::Rectangle<float>(0.0f, (float) pedalTitleY + 36.0f, w, 12.0f),
                   juce::Justification::centred, false);

        // signal-flow arrows
        g.setColour(juce::Colours::white.withAlpha(0.55f));
        {
            juce::Path a1, a2;
            const float ay = (float) pedalLedY + 4.0f;
            a1.addTriangle(14.0f, ay - 6.0f, 14.0f, ay + 6.0f, 25.0f, ay);
            a2.addTriangle(w - 25.0f, ay - 6.0f, w - 25.0f, ay + 6.0f, w - 14.0f, ay);
            g.fillPath(a1);
            g.fillPath(a2);
        }

        // 9V DC marking
        g.setColour(juce::Colours::white.withAlpha(0.45f));
        g.setFont(boldFont(6.5f));
        g.drawText("9VDC", juce::Rectangle<float>(w - 62.0f, h - 24.0f, 32.0f, 8.0f),
                   juce::Justification::centredRight, false);
        g.drawEllipse(w - 24.0f, h - 26.0f, 11.0f, 11.0f, 1.0f);
        g.fillEllipse(w - 20.0f, h - 22.0f, 3.0f, 3.0f);

        // footswitch housing
        {
            const float fx = w * 0.5f;
            const float fy = (float) pedalFootY;

            g.setColour(juce::Colours::black.withAlpha(0.45f));
            g.fillEllipse(fx - 38.0f, fy - 35.0f, 76.0f, 76.0f);

            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xff050506), fx, fy - 38.0f,
                juce::Colour(0xff2c2f35), fx, fy + 38.0f, false));
            g.fillEllipse(fx - 38.0f, fy - 38.0f, 76.0f, 76.0f);

            g.setColour(juce::Colours::white.withAlpha(0.18f));
            g.drawEllipse(fx - 38.0f, fy - 38.0f, 76.0f, 76.0f, 1.0f);
        }

        pedalBodyCache[m] = img;
    }
}

// Dynamic part: LCD value, LED and the stomp button (state of the switch).
void MEDUSAAudioProcessorEditor::drawPedals(juce::Graphics& g) const
{
    for (int m = 0; m < kNumPedals; ++m)
    {
        const auto pb = pedalBounds[m];

        if (pb.isEmpty())
            continue;

        if (pedalSwitches[m] == nullptr)
            continue;

        const bool on = pedalSwitches[m]->getToggleState();
        const auto accent = pedalAccent[m];

        if (pedalBodyCache[m].isValid())
            g.drawImageAt(pedalBodyCache[m], pb.getX() - pedalPad, pb.getY() - pedalPad);

        // delay time read-out on the LCD
        if (m == pedalDelayModule)
        {
            const juce::Rectangle<float> lcd((float) pb.getCentreX() - 52.0f,
                                             (float) pb.getY() + 14.0f, 104.0f, 26.0f);

            const auto ms = juce::roundToInt(pedalSliders[pedalDelayTimeKnob].getValue());

            g.setColour(accent.withAlpha(on ? 1.0f : 0.40f));
            g.setFont(boldFont(15.0f));
            g.drawText(juce::String(ms) + " MS", lcd, juce::Justification::centred, false);
        }

        // LED
        {
            const float lx = (float) pb.getCentreX();
            const float ly = (float) pb.getY() + (float) pedalLedY;

            if (on)
            {
                for (int i = 4; i >= 1; --i)
                {
                    const float r = 5.0f + (float) i * 3.2f;
                    g.setColour(accent.withAlpha(0.08f));
                    g.fillEllipse(lx - r, ly - r, r * 2.0f, r * 2.0f);
                }
            }

            g.setColour(juce::Colours::black);
            g.fillEllipse(lx - 7.0f, ly - 7.0f, 14.0f, 14.0f);

            g.setColour(on ? accent : juce::Colour(0xff25272c));
            g.fillEllipse(lx - 4.8f, ly - 4.8f, 9.6f, 9.6f);

            if (on)
            {
                g.setColour(juce::Colours::white.withAlpha(0.65f));
                g.fillEllipse(lx - 2.4f, ly - 2.9f, 3.4f, 3.4f);
            }
        }

        // stomp button
        {
            const float fx = (float) pb.getCentreX();
            const float fy = (float) pb.getY() + (float) pedalFootY + (on ? 1.5f : 0.0f);
            const float r = 27.0f;

            g.setColour(juce::Colours::black.withAlpha(0.5f));
            g.fillEllipse(fx - r, fy - r + 3.0f, r * 2.0f, r * 2.0f);

            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xfff3f5f9), fx - 10.0f, fy - 15.0f,
                juce::Colour(0xff3b3e46), fx + 16.0f, fy + 20.0f, true));
            g.fillEllipse(fx - r, fy - r, r * 2.0f, r * 2.0f);

            g.setColour(juce::Colours::black.withAlpha(0.6f));
            g.drawEllipse(fx - r, fy - r, r * 2.0f, r * 2.0f, 1.0f);

            const float ir = 18.0f;
            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xff2a2c31), fx, fy - ir,
                juce::Colour(0xffa4a8b2), fx, fy + ir, false));
            g.fillEllipse(fx - ir, fy - ir, ir * 2.0f, ir * 2.0f);

            g.setColour(juce::Colours::white.withAlpha(0.25f));
            g.drawEllipse(fx - ir, fy - ir, ir * 2.0f, ir * 2.0f, 1.0f);
        }
    }
}

void MEDUSAAudioProcessorEditor::drawMeter(
    juce::Graphics& g, juce::Rectangle<int> bounds, float level) const
{
    const bool vertical = bounds.getHeight() > bounds.getWidth();
    const int segments = vertical ? 18 : 26;
    const float gap = 2.0f;

    const float length = vertical ? (float) bounds.getHeight()
                                  : (float) bounds.getWidth();
    const float segLen = (length - gap * (float) (segments - 1)) / (float) segments;

    for (int i = 0; i < segments; ++i)
    {
        const float pos = (float) i / (float) segments;
        const bool lit = pos < level;

        const juce::Colour c = pos < 0.70f ? juce::Colour(0xff3ecf6e)
                             : pos < 0.90f ? juce::Colour(0xffe7b83a)
                                           : juce::Colour(0xffe0343f);

        g.setColour(lit ? c : juce::Colour(0xff22252c));

        if (vertical)
            g.fillRect((float) bounds.getX(),
                       (float) bounds.getBottom() - (float) (i + 1) * segLen
                           - (float) i * gap,
                       (float) bounds.getWidth(), segLen);
        else
            g.fillRect((float) bounds.getX() + (float) i * (segLen + gap),
                       (float) bounds.getY(), segLen, (float) bounds.getHeight());
    }
}

// -----------------------------------------------------------------------------
// Amp head: handle, tolex covering, corner protectors, art bezel, brushed
// faceplate and the speaker cabinet underneath. Rendered once per size so
// painting stays cheap.
// -----------------------------------------------------------------------------
void MEDUSAAudioProcessorEditor::renderChassisCache()
{
    if (chassisBounds.isEmpty())
    {
        chassisCache = juce::Image();
        return;
    }

    const int w = getWidth();
    const int h = getHeight();
    const int top = chassisBounds.getY() - 38;

    chassisCacheBounds = { 0, top, w, h - top };

    if (chassisCache.isValid()
        && chassisCache.getWidth() == chassisCacheBounds.getWidth()
        && chassisCache.getHeight() == chassisCacheBounds.getHeight())
        return;

    chassisCache = juce::Image(juce::Image::ARGB,
                               chassisCacheBounds.getWidth(),
                               chassisCacheBounds.getHeight(), true);

    juce::Graphics g(chassisCache);
    g.addTransform(juce::AffineTransform::translation(
        -(float) chassisCacheBounds.getX(), -(float) chassisCacheBounds.getY()));

    const auto chassis = chassisBounds.toFloat();
    const auto art = artBounds.toFloat();
    const auto plate = plateBounds.toFloat();
    const float W = (float) w;
    const float H = (float) h;
    const float midX = chassis.getCentreX();

    // ---- speaker cabinet strip under the head
    {
        const float cabTop = chassis.getBottom() + 8.0f;
        const auto cab = juce::Rectangle<float>(50.0f, cabTop, W - 100.0f,
                                                H - cabTop + 20.0f);

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff1a1b20), 0.0f, cabTop,
            juce::Colour(0xff070708), 0.0f, H, false));
        g.fillRoundedRectangle(cab, 12.0f);

        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(cab, 12.0f);
            g.reduceClipRegion(clip);

            g.setColour(juce::Colours::white.withAlpha(0.035f));
            for (float xx = cab.getX(); xx < cab.getRight(); xx += 4.0f)
                g.drawVerticalLine((int) xx, cab.getY(), cab.getBottom());

            g.setColour(juce::Colours::white.withAlpha(0.03f));
            for (float yy = cab.getY(); yy < cab.getBottom(); yy += 4.0f)
                g.drawHorizontalLine((int) yy, cab.getX(), cab.getRight());

            // shadow cast by the head
            g.setGradientFill(juce::ColourGradient(
                juce::Colours::black.withAlpha(0.65f), 0.0f, cabTop,
                juce::Colours::black.withAlpha(0.0f), 0.0f, cabTop + 28.0f, false));
            g.fillRect(cab.getX(), cabTop, cab.getWidth(), 28.0f);
        }

        g.setColour(juce::Colour(0xff34373f));
        g.drawRoundedRectangle(cab.reduced(0.5f), 12.0f, 1.0f);
    }

    // ---- rubber feet
    for (float fx : { chassis.getX() + 56.0f, chassis.getRight() - 56.0f - 84.0f })
    {
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff2a2c32), 0.0f, chassis.getBottom() - 2.0f,
            juce::Colour(0xff08080a), 0.0f, chassis.getBottom() + 8.0f, false));
        g.fillRoundedRectangle(fx, chassis.getBottom() - 2.0f, 84.0f, 10.0f, 3.0f);
    }

    // ---- carry handle (arch behind the head's top edge)
    {
        const auto outer = juce::Rectangle<float>(midX - 110.0f, chassis.getY() - 34.0f,
                                                  220.0f, 42.0f);

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff34363c), 0.0f, outer.getY(),
            juce::Colour(0xff121316), 0.0f, outer.getBottom(), false));
        g.fillRoundedRectangle(outer, 16.0f);

        g.setColour(juce::Colour(0xff555a64));
        g.drawRoundedRectangle(outer.reduced(0.5f), 16.0f, 1.2f);

        const auto hole = outer.reduced(14.0f, 10.0f).withTrimmedBottom(-10.0f);
        g.setColour(juce::Colour(0xff08090b));
        g.fillRoundedRectangle(hole, 10.0f);

        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawHorizontalLine((int) outer.getY() + 3, outer.getX() + 18.0f,
                             outer.getRight() - 18.0f);
    }

    // ---- tolex covering
    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff1d1e23), 0.0f, chassis.getY(),
        juce::Colour(0xff111215), 0.0f, chassis.getBottom(), false));
    g.fillRoundedRectangle(chassis, 8.0f);

    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path clip;
        clip.addRoundedRectangle(chassis, 8.0f);
        g.reduceClipRegion(clip);

        juce::Random rng(20240417);
        const int dots = (int) (chassis.getWidth() * chassis.getHeight() / 14.0f);

        for (int i = 0; i < dots; ++i)
        {
            const float px = chassis.getX() + rng.nextFloat() * chassis.getWidth();
            const float py = chassis.getY() + rng.nextFloat() * chassis.getHeight();

            if (rng.nextBool())
                g.setColour(juce::Colours::white.withAlpha(0.02f + rng.nextFloat() * 0.035f));
            else
                g.setColour(juce::Colours::black.withAlpha(0.10f + rng.nextFloat() * 0.15f));

            g.fillRect(px, py, 1.4f, 1.4f);
        }

        g.setGradientFill(juce::ColourGradient(
            juce::Colours::white.withAlpha(0.05f), 0.0f, chassis.getY(),
            juce::Colours::white.withAlpha(0.0f), 0.0f,
            chassis.getY() + chassis.getHeight() * 0.25f, false));
        g.fillRect(chassis);
    }

    g.setColour(juce::Colour(0xff4b505b));
    g.drawRoundedRectangle(chassis.reduced(0.5f), 8.0f, 1.4f);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawRoundedRectangle(chassis.reduced(2.5f), 6.0f, 1.0f);

    // ---- handle mounting posts
    for (float px : { midX - 106.0f, midX + 106.0f - 22.0f })
    {
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xffd0d4db), px, chassis.getY() - 10.0f,
            juce::Colour(0xff4a4e57), px + 22.0f, chassis.getY() + 4.0f, false));
        g.fillRoundedRectangle(px, chassis.getY() - 10.0f, 22.0f, 14.0f, 3.0f);
        g.setColour(juce::Colour(0xff15171b));
        g.drawRoundedRectangle(px, chassis.getY() - 10.0f, 22.0f, 14.0f, 3.0f, 1.0f);
    }

    // ---- chrome corner protectors
    {
        const float s = 24.0f;
        const juce::Point<float> corners[] = {
            { chassis.getX(), chassis.getY() },
            { chassis.getRight() - s, chassis.getY() },
            { chassis.getX(), chassis.getBottom() - s },
            { chassis.getRight() - s, chassis.getBottom() - s } };

        for (auto c : corners)
        {
            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xffc4c9d1), c.x, c.y,
                juce::Colour(0xff4d525c), c.x + s, c.y + s, false));
            g.fillRoundedRectangle(c.x, c.y, s, s, 5.0f);
            g.setColour(juce::Colour(0xff15171b));
            g.drawRoundedRectangle(c.x, c.y, s, s, 5.0f, 1.0f);

            g.setGradientFill(juce::ColourGradient(
                juce::Colour(0xff8b919b), c.x + s * 0.5f - 3.0f, c.y + s * 0.5f - 3.0f,
                juce::Colour(0xff20232a), c.x + s * 0.5f + 3.0f, c.y + s * 0.5f + 3.0f,
                false));
            g.fillEllipse(c.x + s * 0.5f - 3.5f, c.y + s * 0.5f - 3.5f, 7.0f, 7.0f);
        }
    }

    // ---- bezel around the artwork
    const auto bezel = art.expanded(5.0f);

    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff5d636e), 0.0f, bezel.getY(),
        juce::Colour(0xff22252b), 0.0f, bezel.getBottom(), false));
    g.fillRoundedRectangle(bezel, 8.0f);

    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.fillRoundedRectangle(art.expanded(1.5f), 7.0f);

    g.setColour(juce::Colour(0xff7a808b).withAlpha(0.5f));
    g.drawRoundedRectangle(bezel, 8.0f, 1.0f);

    // thin red accent line between art and faceplate
    g.setColour(accentColour.withAlpha(0.85f));
    g.fillRect(art.getX() + 14.0f, plate.getY() - 3.5f, art.getWidth() - 28.0f, 1.5f);

    // ---- brushed black anodised faceplate
    g.setGradientFill(juce::ColourGradient(
        juce::Colour(0xff26282e), 0.0f, plate.getY(),
        juce::Colour(0xff121316), 0.0f, plate.getBottom(), false));
    g.fillRoundedRectangle(plate, 5.0f);

    {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path clip;
        clip.addRoundedRectangle(plate, 5.0f);
        g.reduceClipRegion(clip);

        juce::Random rng(77);

        for (float py = plate.getY(); py < plate.getBottom(); py += 1.0f)
        {
            if (rng.nextBool())
                g.setColour(juce::Colours::white.withAlpha(0.012f + rng.nextFloat() * 0.03f));
            else
                g.setColour(juce::Colours::black.withAlpha(0.05f + rng.nextFloat() * 0.10f));

            g.drawHorizontalLine((int) py, plate.getX(), plate.getRight());
        }

        g.setColour(juce::Colours::white.withAlpha(0.10f));
        g.drawHorizontalLine((int) plate.getY() + 1, plate.getX(), plate.getRight());
    }

    g.setColour(juce::Colour(0xff3a3e47));
    g.drawRoundedRectangle(plate, 5.0f, 1.0f);

    drawScrew(g, plate.getX() + 6.0f,      plate.getY() + 6.0f,       0.3f);
    drawScrew(g, plate.getRight() - 15.0f, plate.getY() + 6.0f,       1.1f);
    drawScrew(g, plate.getX() + 6.0f,      plate.getBottom() - 15.0f, 0.8f);
    drawScrew(g, plate.getRight() - 15.0f, plate.getBottom() - 15.0f, 0.1f);

    // ---- engraved section dividers
    for (float dx : { (float) plateJackX + 55.0f,
                      (float) plateToggleX - 63.0f })
    {
        const float lx = plate.getX() + dx;
        g.setColour(juce::Colours::black.withAlpha(0.8f));
        g.drawVerticalLine((int) lx, plate.getY() + 14.0f, plate.getBottom() - 14.0f);
        g.setColour(juce::Colours::white.withAlpha(0.09f));
        g.drawVerticalLine((int) lx + 1, plate.getY() + 14.0f, plate.getBottom() - 14.0f);
    }

    // ---- engraved line between the preamp row and the EQ row
    {
        const float ly = plate.getY() + 8.0f + (float) plateRowPitch - 6.0f;
        const float lx0 = plate.getX() + (float) plateJackX + 70.0f;
        const float lx1 = plate.getX() + (float) plateToggleX - 80.0f;

        g.setColour(juce::Colours::black.withAlpha(0.7f));
        g.drawHorizontalLine((int) ly, lx0, lx1);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawHorizontalLine((int) ly + 1, lx0, lx1);
    }

    // ---- input jack
    {
        const float jx = plate.getX() + (float) plateJackX;
        const float jy = plate.getCentreY() + 10.0f;

        g.setColour(juce::Colours::black.withAlpha(0.55f));
        g.fillEllipse(jx - 18.0f, jy - 16.0f, 36.0f, 36.0f);

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xffdfe3ea), jx - 14.0f, jy - 16.0f,
            juce::Colour(0xff454a54), jx + 14.0f, jy + 17.0f, false));
        g.fillEllipse(jx - 17.0f, jy - 17.0f, 34.0f, 34.0f);

        g.setColour(juce::Colour(0xff15171b));
        g.drawEllipse(jx - 17.0f, jy - 17.0f, 34.0f, 34.0f, 1.0f);

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff3c4049), jx - 10.0f, jy - 12.0f,
            juce::Colour(0xff9aa0ab), jx + 10.0f, jy + 12.0f, false));
        g.fillEllipse(jx - 12.0f, jy - 12.0f, 24.0f, 24.0f);

        g.setColour(juce::Colour(0xff050506));
        g.fillEllipse(jx - 7.5f, jy - 7.5f, 15.0f, 15.0f);
    }
}

void MEDUSAAudioProcessorEditor::paint(juce::Graphics& g)
{
    const float w = (float) getWidth();
    const float h = (float) getHeight();

    if (medusaBackground.isValid())
    {
        g.drawImage(medusaBackground, getLocalBounds().toFloat(),
                    juce::RectanglePlacement::centred |
                    juce::RectanglePlacement::fillDestination);
    }
    else
    {
        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff0c0d10), 0.0f, 0.0f,
            juce::Colour(0xff030304), 0.0f, h, false));
        g.fillAll();
    }

    // ------------------------------------------------------------------ brand
    g.setColour(accentColour);
    g.fillRect(28.0f, 9.0f, 3.0f, 26.0f);

    g.setColour(textColour);
    g.setFont(boldFont(20.0f));
    g.drawText("MEDUSA", 40, 6, 180, 22, juce::Justification::centredLeft);

    g.setColour(accentColour);
    g.setFont(boldFont(8.0f));
    g.drawText("OREXYN STUDIO", 41, 26, 180, 12, juce::Justification::centredLeft);

    // ---------------------------------------------------------- level meters
    drawMeter(g, inMeterBounds, inLevel);
    drawMeter(g, outMeterBounds, outLevel);

    g.setColour(mutedColour);
    g.setFont(boldFont(8.0f));
    g.drawText("IN", inMeterBounds.getX() - 10, inMeterBounds.getBottom() + 4,
               inMeterBounds.getWidth() + 20, 10, juce::Justification::centred);
    g.drawText("OUT", outMeterBounds.getX() - 10, outMeterBounds.getBottom() + 4,
               outMeterBounds.getWidth() + 20, 10, juce::Justification::centred);

    // -------------------------------------------------------- preset selector
    g.setColour(panelColour);
    g.fillRoundedRectangle(presetBounds.toFloat(), 5.0f);
    g.setColour(lineColour.brighter(0.2f));
    g.drawRoundedRectangle(presetBounds.toFloat(), 5.0f, 1.0f);

    g.setColour(mutedColour);
    g.setFont(boldFont(8.0f));
    g.drawText("PRESET",
               presetBounds.withTrimmedLeft(14).withHeight(12).translated(0, 5),
               juce::Justification::centredLeft);

    g.setColour(textColour);
    g.setFont(boldFont(13.0f));
    g.drawText(currentPresetName.toUpperCase(),
               presetBounds.withTrimmedLeft(14).withTrimmedTop(14),
               juce::Justification::centredLeft);

    {   // dropdown chevron
        const float cx = (float) presetBounds.getRight() - 20.0f;
        const float cy = (float) presetBounds.getCentreY();

        juce::Path chevron;
        chevron.startNewSubPath(cx - 5.0f, cy - 2.0f);
        chevron.lineTo(cx, cy + 3.0f);
        chevron.lineTo(cx + 5.0f, cy - 2.0f);

        g.setColour(mutedColour);
        g.strokePath(chevron, juce::PathStrokeType(1.6f));
    }

    // ------------------------------------------------------------------ pages
    if (currentPage == 0)
    {
        // Amp head: pre-rendered handle, chassis, faceplate and cabinet
        if (chassisCache.isValid())
            g.drawImageAt(chassisCache, chassisCacheBounds.getX(),
                          chassisCacheBounds.getY());

        const auto art = artBounds.toFloat();
        const auto plate = plateBounds.toFloat();

        // Artwork in the centre of the head
        {
            juce::Graphics::ScopedSaveState state(g);
            juce::Path clip;
            clip.addRoundedRectangle(art, 6.0f);
            g.reduceClipRegion(clip);

            g.setColour(juce::Colour(0xff0a0b0e));
            g.fillRect(art);

            // The artwork stays as a faint backdrop behind the mesh and tubes.
            if (medusaBackground.isValid())
            {
                g.setOpacity(0.5f);
                g.drawImage(medusaBackground, art,
                            juce::RectanglePlacement::centred |
                            juce::RectanglePlacement::fillDestination);
                g.setOpacity(1.0f);
            }

            // Inner shadow so the art looks recessed in the bezel
            for (int i = 0; i < 5; ++i)
            {
                g.setColour(juce::Colours::black.withAlpha(0.32f - (float) i * 0.06f));
                g.drawRoundedRectangle(art.reduced((float) i + 0.5f), 6.0f, 1.0f);
            }
        }

        // Amp window: mesh, glowing tubes, transformers and logo plate
        {
            juce::Graphics::ScopedSaveState tubeState(g);
            juce::Path tubeClip;
            tubeClip.addRoundedRectangle(art, 6.0f);
            g.reduceClipRegion(tubeClip);

            drawValveWindow(g, art, tubeGlow);
        }

        g.setColour(juce::Colour(0xff3a3e47));
        g.drawRoundedRectangle(art, 6.0f, 1.0f);

        // Printed legend above the input jack
        g.setColour(printColour);
        g.setFont(boldFont(9.0f));

        g.drawText("INPUT",
                   (int) plate.getX() + plateJackX - 30, (int) plate.getY() + 6,
                   60, 14, juce::Justification::centred);
    }
    else
    {
        const auto panel = panelBounds.toFloat();

        g.setGradientFill(juce::ColourGradient(
            juce::Colour(0xff1b1d23), 0.0f, panel.getY(),
            juce::Colour(0xff121317), 0.0f, panel.getBottom(), false));
        g.fillRoundedRectangle(panel, 10.0f);
        g.setColour(lineColour.brighter(0.15f));
        g.drawRoundedRectangle(panel, 10.0f, 1.0f);

        if (currentPage == 1)
        {
            // Mic A / mic B control columns
            for (int m = 0; m < 2; ++m)
            {
                g.setColour(panelDark);
                g.fillRoundedRectangle(micColumnBounds[m].toFloat(), 8.0f);
                g.setColour(lineColour.brighter(0.15f));
                g.drawRoundedRectangle(micColumnBounds[m].toFloat(), 8.0f, 1.0f);
            }

            // Speaker cabinet illustration
            const auto cab = cabinetViewBounds.toFloat();

            g.setColour(juce::Colour(0xff0b0c0f));
            g.fillRoundedRectangle(cab, 8.0f);
            g.setColour(juce::Colour(0xff3a3e47));
            g.drawRoundedRectangle(cab, 8.0f, 1.2f);

            {
                juce::Graphics::ScopedSaveState state(g);
                juce::Path clip;
                clip.addRoundedRectangle(cab.reduced(6.0f), 5.0f);
                g.reduceClipRegion(clip);

                g.setColour(juce::Colours::white.withAlpha(0.035f));
                for (float xx = cab.getX(); xx < cab.getRight(); xx += 4.0f)
                    g.drawVerticalLine((int) xx, cab.getY(), cab.getBottom());
                for (float yy = cab.getY(); yy < cab.getBottom(); yy += 4.0f)
                    g.drawHorizontalLine((int) yy, cab.getX(), cab.getRight());
            }

            const auto c = cab.getCentre();
            const float maxR = juce::jmin(cab.getWidth(), cab.getHeight()) * 0.36f;

            for (int i = 0; i < 5; ++i)
            {
                const float r = maxR * (1.0f - (float) i * 0.17f);

                g.setColour(i == 4 ? juce::Colour(0xff050506)
                                   : juce::Colour(0xff1c1e24).brighter((float) i * 0.04f));
                g.fillEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
                g.setColour(juce::Colour(0xff32353d));
                g.drawEllipse(c.x - r, c.y - r, r * 2.0f, r * 2.0f, 1.0f);
            }

            // Microphone markers (A left, B right)
            {
                LedToggle* ons[2] = { &micAOnSwitch, &micBOnSwitch };

                for (int m = 0; m < 2; ++m)
                {
                    const bool on = ons[m]->getToggleState();
                    const float off = maxR * 0.45f;

                    const float mx = c.x + (m == 0 ? -off : off);
                    const float my = c.y;

                    const auto col = (m == 0 ? accentColour.brighter(0.35f)
                                             : juce::Colour(0xff35e3c6))
                                         .withAlpha(on ? 1.0f : 0.25f);

                    g.setColour(juce::Colours::black.withAlpha(on ? 0.75f : 0.4f));
                    g.fillEllipse(mx - 13.0f, my - 13.0f, 26.0f, 26.0f);
                    g.setColour(col);
                    g.drawEllipse(mx - 13.0f, my - 13.0f, 26.0f, 26.0f, 2.0f);
                    g.setFont(boldFont(12.0f));
                    g.drawText(m == 0 ? "A" : "B", (int) mx - 13, (int) my - 13, 26, 26,
                               juce::Justification::centred);
                }
            }

            drawScrew(g, cab.getX() + 12.0f,     cab.getY() + 12.0f);
            drawScrew(g, cab.getRight() - 21.0f, cab.getY() + 12.0f);
            drawScrew(g, cab.getX() + 12.0f,     cab.getBottom() - 21.0f);
            drawScrew(g, cab.getRight() - 21.0f, cab.getBottom() - 21.0f);
        }
        else if (currentPage == 2)
        {
            drawPedals(g);
        }
        else if (currentPage == 4)
        {
            drawTuner(g, tunerBounds.toFloat());
        }
        else if (currentPage == 5)
        {
            drawEqPanel(g);
        }
        else
        {
            g.setColour(panelDark);
            g.fillRoundedRectangle(panel.reduced(24.0f, 52.0f), 8.0f);
        }
    }

    // ----------------------------------------------------------------- footer
    g.setColour(mutedColour.withAlpha(0.6f));
    g.setFont(boldFont(9.0f));
    g.drawText("OREXYN STUDIO", 32, getHeight() - 26, 200, 14,
               juce::Justification::centredLeft);
    g.drawText("MEDUSA", getWidth() - 232, getHeight() - 26, 200, 14,
               juce::Justification::centredRight);

    // Fixed credit line: click opens the author's Facebook page
    g.setColour(creditHover ? textColour : mutedColour.withAlpha(0.75f));
    g.setFont(boldFont(9.0f));
    g.drawText(kCreditText, creditBounds, juce::Justification::centred);

    if (creditHover)
        g.fillRect(creditBounds.getCentreX() - 62, creditBounds.getBottom() - 1, 124, 1);

    juce::ignoreUnused(w);
}

void MEDUSAAudioProcessorEditor::resized()
{
    const int w = getWidth();
    const int h = getHeight();

    titleLabel.setBounds(0, 0, 0, 0);

    // ---------------------------------------------------------------- header
    const int tabW = 90;
    const int tabGap = 8;
    const int tabsX = (w - (tabW * 6 + tabGap * 5)) / 2;

    ampTab.setBounds(tabsX, 8, tabW, 30);
    cabinetTab.setBounds(tabsX + tabW + tabGap, 8, tabW, 30);
    effectsTab.setBounds(tabsX + (tabW + tabGap) * 2, 8, tabW, 30);
    eqTab.setBounds(tabsX + (tabW + tabGap) * 3, 8, tabW, 30);
    rigTab.setBounds(tabsX + (tabW + tabGap) * 4, 8, tabW, 30);
    tunerTab.setBounds(tabsX + (tabW + tabGap) * 5, 8, tabW, 30);

    subtitleLabel.setBounds(w - 28 - 340, 12, 340, 20);

    audioSettingsButton.setBounds(16, h - 33, 26, 26);

    // ----------------------------------------------------- top control row
    const int rowY = 80;   // vertical centre of the knobs

    auto placeTopKnob = [rowY](juce::Slider& s, juce::Label& name,
                               juce::Label& value, int cx, int size)
    {
        s.setBounds(cx - size / 2, rowY - size / 2, size, size);
        name.setBounds(cx - 50, 119, 100, 12);
        value.setBounds(cx - 50, 132, 100, 12);
    };

    placeTopKnob(inputSlider,   inputLabel,   valueLabels[0], 116, 72);
    placeTopKnob(gateSlider,    gateLabel,    valueLabels[1], 285, 60);
    placeTopKnob(tuningSlider,  tuningLabel,  valueLabels[3], 371, 52);
    placeTopKnob(doublerSlider, doublerLabel, valueLabels[4], 446, 52);
    placeTopKnob(outputSlider,  outputLabel,  valueLabels[2], w - 144, 72);

    inputOnSwitch.setBounds(158, rowY - 25, 84, 50);

    inputSourceCombo.setBounds(164, 107, 86, 22);
    inputSourceLabel.setBounds(164, 131, 86, 12);

    ampModelCombo.setBounds(660, 110, 160, 22);
    ampModelLabel.setBounds(660, 134, 160, 12);

    doublerSwitch.setBounds(492, rowY - 25, 84, 50);

    presetBounds = { 590, rowY - 24, 300, 48 };

    inMeterBounds  = { 26, 46, 9, 90 };
    outMeterBounds = { w - 35, 46, 9, 90 };

    // ------------------------------------------------------------ amp page
    const int headX = 80;
    const int headW = w - 2 * headX;

    chassisBounds = { headX, 186, headW, 278 + plateHeight };   // art 240 + plate + margins
    artBounds     = { headX + 26, 200, headW - 52, 240 };
    plateBounds   = { headX + 26, 450, headW - 52, plateHeight };

    // mesh grille for the amp window
    renderWindowMesh();

    renderChassisCache();

    for (int i = 0; i < kNumPlateKnobs; ++i)
    {
        const int row = i / 6;
        const int col = i % 6;
        const int cx = plateBounds.getX() + plateKnobFirst + col * plateKnobSpacing;
        const int ly = plateBounds.getY() + 8 + row * plateRowPitch;

        plateLabel(i)->setBounds(cx - 50, ly, 100, 12);
        plateSlider(i)->setBounds(cx - plateKnobSize / 2, ly + 14, plateKnobSize, plateKnobSize);
    }

    preampOnSwitch.setBounds(plateBounds.getX() + plateToggleX - 52,
                             plateBounds.getY() + (plateHeight - 62) / 2, 104, 62);

    // ------------------------------------------------------ pages 2, 3, 4
    panelBounds = { 20, 156, w - 40, h - 156 - 38 };
    sectionLabel.setBounds(panelBounds.getX() + 22, panelBounds.getY() + 10, 300, 22);

    // cabinet page
    cabinetArtBounds = { panelBounds.getX() + 40, panelBounds.getY() + 56,
                         panelBounds.getWidth() * 55 / 100,
                         panelBounds.getHeight() - 56 - 40 };

    const int rightX = cabinetArtBounds.getRight() + 30;
    const int rightW = panelBounds.getRight() - 40 - rightX;
    const int rcx = rightX + rightW / 2;
    const int top = cabinetArtBounds.getY() + 30;

    // cabinet page: MIC A column | speaker cabinet | MIC B column
    {
        const int colW  = 290;
        const int colH  = 300;
        const int top0  = panelBounds.getY() + 52;

        micColumnBounds[0] = { panelBounds.getX() + 24, top0, colW, colH };
        micColumnBounds[1] = { panelBounds.getRight() - 24 - colW, top0, colW, colH };

        const int viewX = micColumnBounds[0].getRight() + 20;
        cabinetViewBounds = { viewX, top0, micColumnBounds[1].getX() - 20 - viewX, colH };

        LedToggle* ons[2] = { &micAOnSwitch, &micBOnSwitch };

        for (int m = 0; m < 2; ++m)
        {
            const auto col = micColumnBounds[m];

            // folder list on top, IR list of that folder below it
            micFolderCombo[m].setBounds(col.getX() + 12, col.getY() + 10, colW - 24 - 92, 30);
            micIRCombo[m].setBounds(col.getX() + 12, col.getY() + 46, colW - 24 - 92, 30);
            ons[m]->setBounds(col.getRight() - 12 - 84, col.getY() + 14, 84, 50);

            juce::Slider* sliders[2] = { &micLevelSlider[m], &micPanSlider[m] };
            juce::Label*  names[2]   = { &micLevelName[m],   &micPanName[m]   };
            juce::Label*  values[2]  = { &micLevelValue[m],  &micPanValue[m]  };

            const int kw = (colW - 24) / 2;
            const int ky = col.getY() + 104;

            for (int k = 0; k < 2; ++k)
            {
                const int kcx = col.getX() + 12 + kw * k + kw / 2;

                sliders[k]->setBounds(kcx - 36, ky, 72, 72);
                names[k]->setBounds(kcx - 46, ky + 80, 92, 12);
                values[k]->setBounds(kcx - 46, ky + 93, 92, 12);
            }

            micPhaseButton[m].setBounds(col.getCentreX() - 70, col.getY() + 240, 140, 32);
        }

        // below the cabinet: cabinet mix, custom IR, status line
        const int y0 = top0 + colH + 16;
        const int cx = cabinetViewBounds.getCentreX();

        cabinetMixSlider.setBounds(cx - 190 - 28, y0, 56, 56);
        cabinetMixLabel.setBounds(cx - 190 - 60, y0 + 60, 120, 12);
        valueLabels[5].setBounds(cx - 190 - 60, y0 + 73, 120, 12);

        loadIRButton.setBounds(cx - 80, y0 + 12, 160, 32);
        setResourcesButton.setBounds(cx - 80, y0 + 50, 160, 28);

        irFileLabel.setBounds(cabinetViewBounds.getX() - 20, y0 + 96,
                              cabinetViewBounds.getWidth() + 40, 22);
    }

    // graphic EQ page
    {
        const int ew = juce::jmin(panelBounds.getWidth() - 40, 960);
        const int eh = 330;

        eqPanelBounds = { panelBounds.getCentreX() - ew / 2, panelBounds.getY() + 70, ew, eh };

        const int faceH = eh - 28;
        const int x0 = eqPanelBounds.getX() + 200;
        const int x1 = eqPanelBounds.getRight() - 150;
        const int colW = (x1 - x0) / 9;

        for (int i = 0; i < 9; ++i)
        {
            const int cx = x0 + colW * i + colW / 2;

            eqValueLabel[i].setBounds(cx - 40, eqPanelBounds.getY() + 26, 80, 14);
            eqSlider[i].setBounds(cx - 18, eqPanelBounds.getY() + 48, 36, 190);
            eqFreqLabel[i].setBounds(cx - 40, eqPanelBounds.getY() + 246, 80, 14);
        }

        eqOnSwitch.setBounds(eqPanelBounds.getX() + 54, eqPanelBounds.getY() + faceH / 2 - 31, 104, 62);
        renderEqCache();
    }

    creditBounds = { w / 2 - 110, h - 26, 220, 14 };
    rigView.setBounds(panelBounds.reduced(8));

    // tuner page (same layout as the cabinet page)
    tunerBounds = cabinetArtBounds;
    tunerRefSlider.setBounds(rcx - 42, top, 84, 84);
    tunerRefLabel.setBounds(rcx - 100, top + 90, 200, 14);
    valueLabels[6].setBounds(rcx - 100, top + 106, 200, 14);
    tunerMuteSwitch.setBounds(rcx - 52, top + 150, 104, 62);
    tunerCloseButton.setBounds(rcx - 90, top + 236, 180, 34);

    // pedal page: three stompboxes side by side
    {
        const int count = pedalsOnPage(pedalPage);
        const int gap = count == 3 ? 48 : 24;
        const int total = pedalW * count + gap * (count - 1);
        const int startX = panelBounds.getCentreX() - total / 2;
        const int py = panelBounds.getY() + 44;
        const int ph = juce::jmin(440, panelBounds.getHeight() - 44 - 6);

        // sub-page tabs, top right of the panel
        pedalPreTab.setBounds(panelBounds.getRight() - 22 - 130 - 8 - 130, panelBounds.getY() + 8, 130, 26);
        pedalPostTab.setBounds(panelBounds.getRight() - 22 - 130, panelBounds.getY() + 8, 130, 26);

        for (int m = 0; m < kNumPedals; ++m)
        {
            if (pedalSwitches[m] != nullptr)           // resized() is first called from setSize()
                pedalSwitches[m]->setBounds(0, 0, 0, 0);   // hidden, footswitch is drawn

            if (pedalPageOf(m) == pedalPage)
            {
                pedalBounds[m] = { startX + pedalSlotOf(m) * (pedalW + gap), py, pedalW, ph };
                pedalFootBounds[m] = juce::Rectangle<int>(76, 76).withCentre(
                    { pedalBounds[m].getCentreX(), pedalBounds[m].getY() + pedalFootY });
            }
            else
            {
                pedalBounds[m] = {};
                pedalFootBounds[m] = {};
            }
        }

        for (int i = 0; i < kNumPedalKnobs; ++i)
        {
            const int m = pedalKnobs[i].module;

            if (pedalBounds[m].isEmpty())
            {
                pedalSliders[i].setBounds(0, 0, 0, 0);
                pedalNames[i].setBounds(0, 0, 0, 0);
                pedalValues[i].setBounds(0, 0, 0, 0);
                continue;
            }

            const auto kc = pedalKnobCentre(i, pedalBounds[m]);
            const int top = kc.y - pedalKnobSize / 2;

            pedalSliders[i].setBounds(kc.x - pedalKnobSize / 2, top,
                                      pedalKnobSize, pedalKnobSize);
            pedalNames[i].setBounds(kc.x - 50, top - 23, 100, 12);
            pedalValues[i].setBounds(kc.x - 50, top + pedalKnobSize + 3, 100, 12);
        }

        renderPedalCache();
    }

    // effects / presets
    const auto info = panelBounds.reduced(60, 0).withSizeKeepingCentre(
        panelBounds.getWidth() - 120, 120);

    effectsInfoLabel.setBounds(info);
    presetsInfoLabel.setBounds(info);
}