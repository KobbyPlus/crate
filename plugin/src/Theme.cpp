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

    switch (w)
    {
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

    setColour (juce::PopupMenu::backgroundColourId, ink2);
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

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& ed)
{
    g.setColour (ed.findColour (juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, (float) w, (float) h), 10.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& ed)
{
    const bool focused = ed.hasKeyboardFocus (true) && ! ed.isReadOnly();
    g.setColour (focused ? red.withAlpha (0.65f) : line2);
    g.drawRoundedRectangle (juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f), 10.0f, focused ? 1.5f : 1.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (ink2);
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
