#pragma once

#include <array>

#include <juce_gui_basics/juce_gui_basics.h>

namespace crate::theme
{
// Same palette as the Crate browser extension (panel.css).
inline const juce::Colour ink     { 0xff0C082B };
inline const juce::Colour ink2    { 0xff120C38 };
inline const juce::Colour ink3    { 0xff1A1145 };
inline const juce::Colour purple  { 0xff3C1361 };
inline const juce::Colour purple2 { 0xff4E1C7D };
inline const juce::Colour red     { 0xffBB182E };
inline const juce::Colour red2    { 0xffD42640 };
inline const juce::Colour light    { 0xffF2ECFF };
inline const juce::Colour mute    { 0xffA99BC9 };
inline const juce::Colour dim     { 0xff6F6294 };
inline const juce::Colour line    = light.withAlpha (0.08f);
inline const juce::Colour line2   = light.withAlpha (0.14f);

// The faceplate: a machined panel with one glass screen in it.
inline const juce::Colour plate   { 0xff110B34 };   // the panel itself
inline const juce::Colour plate2  { 0xff17104A };   // raised parts (knob caps, keys)
inline const juce::Colour groove  { 0xff07041A };   // recessed seams between sections
inline const juce::Colour glass   { 0xff070519 };   // the screen
inline const juce::Colour keyText { 0xffC79BFF };   // the key letter
inline const juce::Colour midBand { 0xff9B5CF0 };   // waveform mids (lows are red2, highs light)

enum class Weight { regular, semibold, extrabold, display, displayBold };

juce::Font font (float height, Weight weight = Weight::regular);

// Raised key-cap fill, recessed screen fill.
void drawRaised (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour base, bool pressed = false);
void drawRecessed (juce::Graphics&, juce::Rectangle<float>, float radius, juce::Colour fill = glass);
juce::Image logo();

// Flat, dark controls that match the extension's panel.
// Crate's fonts and logo. On Windows each one holds on to Direct2D / DirectWrite, so they must never
// outlive the window: kept in a global, they'd be released when the DAW unloads Crate's DLL, where
// shutting down Direct2D deadlocks and freezes the DAW. Each LookAndFeel shares one set, freed with the last window.
struct Assets
{
    Assets();
    ~Assets();
    std::array<juce::Typeface::Ptr, 5> faces;
    juce::Image logo;
    static Assets* current;   // the live set, or nullptr when no Crate window is open
};

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

private:
    juce::SharedResourcePointer<Assets> assets;
public:

    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    juce::Font getPopupMenuFont() override;

    void drawTooltip (juce::Graphics&, const juce::String& light, int width, int height) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
};
} // namespace crate::theme
