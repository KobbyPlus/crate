#include "Theme.h"
#include "BinaryData.h"

namespace crate::theme
{

namespace
{
juce::Typeface::Ptr typeface (Weight w)
{
    static juce::Typeface::Ptr regular  = juce::Typeface::createSystemTypefaceFor (CrateAssets::InterRegular_ttf,  (size_t) CrateAssets::InterRegular_ttfSize);
    static juce::Typeface::Ptr semibold = juce::Typeface::createSystemTypefaceFor (CrateAssets::InterSemiBold_ttf, (size_t) CrateAssets::InterSemiBold_ttfSize);
    static juce::Typeface::Ptr heavy    = juce::Typeface::createSystemTypefaceFor (CrateAssets::InterExtraBold_ttf, (size_t) CrateAssets::InterExtraBold_ttfSize);
    static juce::Typeface::Ptr display  = juce::Typeface::createSystemTypefaceFor (CrateAssets::BarlowCondensedSemiBold_ttf, (size_t) CrateAssets::BarlowCondensedSemiBold_ttfSize);
    static juce::Typeface::Ptr displayB = juce::Typeface::createSystemTypefaceFor (CrateAssets::BarlowCondensedBold_ttf, (size_t) CrateAssets::BarlowCondensedBold_ttfSize);

    switch (w)
    {
        case Weight::display:     return display;
        case Weight::displayBold: return displayB;
        case Weight::semibold:  return semibold;
        case Weight::extrabold: return heavy;
        case Weight::regular:   break;
    }
    return regular;
}
} // namespace

juce::Font font (float height, Weight weight)
{
    return juce::Font (juce::FontOptions (typeface (weight)).withHeight (height));
}

void drawRaised (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour base, bool pressed)
{
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRoundedRectangle (r.translated (0.0f, pressed ? 0.5f : 1.5f), radius);
    g.setGradientFill (juce::ColourGradient (base.brighter (pressed ? 0.02f : 0.12f), 0.0f, r.getY(),
                                             base.darker (pressed ? 0.05f : 0.18f), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);
    g.setColour (light.withAlpha (pressed ? 0.03f : 0.09f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    if (! pressed)
    {
        g.setColour (light.withAlpha (0.10f));
        g.fillRect (r.reduced (radius, 0.0f).withHeight (1.0f).translated (0.0f, 1.0f));
    }
}

void drawRecessed (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour fill)
{
    g.setColour (light.withAlpha (0.05f));               // the lit lower lip
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);
    juce::ColourGradient shade (juce::Colours::black.withAlpha (0.55f), 0.0f, r.getY(),
                                juce::Colours::transparentBlack, 0.0f, r.getY() + juce::jmin (10.0f, r.getHeight() * 0.5f), false);
    g.setGradientFill (shade);
    g.fillRoundedRectangle (r, radius);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

juce::Image logo()
{
    static juce::Image img = juce::ImageCache::getFromMemory (CrateAssets::logo_png, CrateAssets::logo_pngSize);
    return img;
}

LookAndFeel::LookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, ink);
    setColour (juce::TextEditor::backgroundColourId, ink2);
    setColour (juce::TextEditor::textColourId, light);
    setColour (juce::TextEditor::highlightColourId, purple2);
    setColour (juce::TextEditor::highlightedTextColourId, light);
    setColour (juce::TextEditor::outlineColourId, line2);
    setColour (juce::TextEditor::focusedOutlineColourId, red.withAlpha (0.7f));
    setColour (juce::CaretComponent::caretColourId, red2);

    setColour (juce::PopupMenu::backgroundColourId, plate2);
    setColour (juce::PopupMenu::textColourId, light);
    setColour (juce::PopupMenu::headerTextColourId, mute);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, purple);
    setColour (juce::PopupMenu::highlightedTextColourId, light);

    setColour (juce::TooltipWindow::backgroundColourId, ink3);
    setColour (juce::TooltipWindow::textColourId, light);
    setColour (juce::TooltipWindow::outlineColourId, line2);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    return typeface (f.isBold() ? Weight::semibold : Weight::regular);
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor&)
{
    drawRecessed (g, juce::Rectangle<float> (0, 0, (float) w, (float) h - 1.0f), 7.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed)
{
    if (ed.hasKeyboardFocus (true) && ! ed.isReadOnly())
    {
        g.setColour (red.withAlpha (0.7f));
        g.drawRoundedRectangle (juce::Rectangle<float> (0, 0, (float) w, (float) h - 1.0f).reduced (0.5f), 7.0f, 1.2f);
    }
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (plate2);
    g.setColour (line2);
    g.drawRect (0, 0, w, h);
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (14.0f);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& tip, int w, int h)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h);
    g.setColour (ink3);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (line2);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
    g.setColour (light);
    g.setFont (font (12.5f));
    g.drawFittedText (tip, r.reduced (10, 6).toNearestInt(), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> area)
{
    juce::GlyphArrangement ga;
    ga.addFittedText (font (12.5f), tip, 0, 0, 260, 200, juce::Justification::topLeft, 4);
    const auto bb = ga.getBoundingBox (0, -1, true);
    const int w = juce::jmin (280, (int) bb.getWidth() + 22), h = (int) bb.getHeight() + 14;
    return juce::Rectangle<int> (pos.x > area.getCentreX() ? pos.x - (w + 12) : pos.x + 12,
                                 pos.y > area.getCentreY() ? pos.y - (h + 8) : pos.y + 20, w, h)
        .constrainedWithin (area);
}

} // namespace crate::theme
