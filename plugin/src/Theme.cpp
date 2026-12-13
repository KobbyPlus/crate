#include "Theme.h"
#include "BinaryData.h"

namespace crate::theme
{

namespace
{
juce::Typeface::Ptr makeFace (Weight w)
{
    switch (w)
    {
        case Weight::display:     return juce::Typeface::createSystemTypefaceFor (CrateAssets::BarlowCondensedSemiBold_ttf, (size_t) CrateAssets::BarlowCondensedSemiBold_ttfSize);
        case Weight::displayBold: return juce::Typeface::createSystemTypefaceFor (CrateAssets::BarlowCondensedBold_ttf, (size_t) CrateAssets::BarlowCondensedBold_ttfSize);
        case Weight::semibold:    return juce::Typeface::createSystemTypefaceFor (CrateAssets::InterSemiBold_ttf, (size_t) CrateAssets::InterSemiBold_ttfSize);
        case Weight::extrabold:   return juce::Typeface::createSystemTypefaceFor (CrateAssets::InterExtraBold_ttf, (size_t) CrateAssets::InterExtraBold_ttfSize);
        case Weight::regular:     break;
    }
    return juce::Typeface::createSystemTypefaceFor (CrateAssets::InterRegular_ttf, (size_t) CrateAssets::InterRegular_ttfSize);
}

juce::Typeface::Ptr typeface (Weight w)
{
    if (Assets::current != nullptr)
        return Assets::current->faces[(size_t) w];
    return makeFace (w);   // no window open (tests): a one-off, freed with the Font that uses it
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

Assets* Assets::current = nullptr;

Assets::Assets()
{
    for (int w = 0; w < (int) faces.size(); ++w)
        faces[(size_t) w] = makeFace ((Weight) w);
    logo = juce::ImageFileFormat::loadFrom (CrateAssets::logo_png, (size_t) CrateAssets::logo_pngSize);
    current = this;
}

Assets::~Assets()
{
    if (current == this) current = nullptr;
}

juce::Image logo()
{
    if (Assets::current != nullptr)
        return Assets::current->logo;
    return juce::ImageFileFormat::loadFrom (CrateAssets::logo_png, (size_t) CrateAssets::logo_pngSize);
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
