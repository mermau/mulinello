#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

// Grafica chiara a rilievo, come l'originale.
namespace ui
{
namespace colour
{
    inline const juce::Colour page { 0xffe7e7e7 }, panel { 0xffefefef }, inset { 0xffdedede }, ink { 0xff2a2a2a },
        soft { 0xff555555 }, faint { 0xff9a9a9a }, line { 0xff777777 }, red { 0xffb04333 }, green { 0xff6fae57 };
    inline const juce::Colour heads[] { juce::Colour (0xff5f5d65), juce::Colour (0xff4f7a5c), juce::Colour (0xff4a6d94), juce::Colour (0xff93576a) };
}

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}
inline juce::Font mono (float height)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height, juce::Font::bold));
}

// Le ombre sfocate costano: ogni pannello si disegna una volta sola in un'immagine, poi si copia.
template <typename Painter>
inline void cachedPanel (juce::Graphics& g, juce::Rectangle<float> r, float margin, const juce::String& style, Painter paint)
{
    if (r.isEmpty()) return;
    const float scale = juce::jlimit (0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto area = r.expanded (margin).getSmallestIntegerContainer();
    const auto local = r - area.getPosition().toFloat();
    const auto key = (style + " " + local.toString() + " " + juce::String (area.getWidth()) + "x" + juce::String (area.getHeight())
                      + " " + juce::String (scale, 3)).hashCode64();
    auto image = juce::ImageCache::getFromHashCode (key);
    if (image.isNull())
    {
        image = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) area.getWidth() * scale)),
                             juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale)), true);
        juce::Graphics ig (image);
        ig.addTransform (juce::AffineTransform::scale (scale));
        paint (ig, local);
        juce::ImageCache::addImageToCache (image, key);
    }
    juce::Graphics::ScopedSaveState state (g);
    g.setOpacity (1.0f);
    g.drawImage (image, area.toFloat());
}

// pannello che sporge: ombra sotto a destra, luce sopra a sinistra
inline void raised (juce::Graphics& g, juce::Rectangle<float> r, float radius, float depth = 5.0f, juce::Colour fill = colour::panel)
{
    cachedPanel (g, r, depth * 3.0f, "up " + juce::String (radius) + " " + juce::String (depth) + " " + fill.toString(),
                 [=] (juce::Graphics& ig, juce::Rectangle<float> box)
    {
        juce::Path p;
        p.addRoundedRectangle (box, radius);
        juce::DropShadow (juce::Colours::black.withAlpha (0.24f), juce::roundToInt (depth * 2), { juce::roundToInt (depth * 0.5f), juce::roundToInt (depth * 0.8f) }).drawForPath (ig, p);
        juce::DropShadow (juce::Colours::white.withAlpha (0.9f), juce::roundToInt (depth), { -juce::roundToInt (depth * 0.4f), -juce::roundToInt (depth * 0.4f) }).drawForPath (ig, p);
        ig.setColour (fill);
        ig.fillPath (p);
        ig.setColour (juce::Colours::white.withAlpha (0.85f));
        ig.drawRoundedRectangle (box.reduced (0.7f), radius, 1.2f);
    });
}

// incavo
inline void sunken (juce::Graphics& g, juce::Rectangle<float> r, float radius)
{
    cachedPanel (g, r, 2.0f, "down " + juce::String (radius), [=] (juce::Graphics& ig, juce::Rectangle<float> box)
    {
        ig.setColour (colour::inset);
        ig.fillRoundedRectangle (box, radius);
        {
            juce::Graphics::ScopedSaveState state (ig);
            juce::Path clip;
            clip.addRoundedRectangle (box, radius);
            ig.reduceClipRegion (clip);
            juce::Path frame;
            frame.addRectangle (box.expanded (20));
            frame.addRoundedRectangle (box.translated (1.5f, 2.0f), radius);
            frame.setUsingNonZeroWinding (false);
            juce::DropShadow (juce::Colours::black.withAlpha (0.3f), 6, { 1, 2 }).drawForPath (ig, frame);
        }
        ig.setColour (juce::Colours::white.withAlpha (0.8f));
        ig.drawRoundedRectangle (box.reduced (0.5f).translated (0, 0.6f), radius, 1.0f);
    });
}

// icone dell'originale (tracciati SVG su 24x24, solo contorno)
namespace icon
{
    inline const char* const importFile = "M12 15V3m-4 4 4-4 4 4M4 14v5a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-5";
    inline const char* const save = "M12 3v12m-4-4 4 4 4-4M4 14v5a1 1 0 0 0 1 1h14a1 1 0 0 0 1-1v-5";
    inline const char* const samples = "M3 10v4m4-7v10m5-14v18m5-14v10m4-7v4";
    inline const char* const clear = "M3 6h18M9 6V3h6v3m4 0-1 14H6L5 6m5 4v6m4-6v6";
    inline const char* const reset = "M20 11a8 8 0 1 0-2 6m2-12v6h-6";
    inline const char* const reverse = "M20 12H4m6-6-6 6 6 6";
    inline const char* const forward = "M4 12h16m-6-6 6 6-6 6";
    inline const char* const pingPong = "M4 8h16m-4-4 4 4-4 4m4 4H4m4-4-4 4 4 4";
    inline const char* const speaker = "M11 5 6 9H3v6h3l5 4V5zm4 4a4 4 0 0 1 0 6m3-9a8 8 0 0 1 0 12";
    inline const char* const muted = "M11 5 6 9H3v6h3l5 4V5zm5 4 6 6m0-6-6 6";
    inline const char* const reverb = "M5 16a3 3 0 0 1 6 0m-8 0a5 5 0 0 1 10 0M1 16a7 7 0 0 1 14 0m3-8a10 10 0 0 1 4 8";
    inline const char* const shimmer = "M11 3l1.9 5.1L18 10l-5.1 1.9L11 17l-1.9-5.1L4 10l5.1-1.9L11 3zm8 11v6m-3-3h6";
    inline const char* const delay = "M12 12a5 5 0 1 1-10 0a5 5 0 1 1 10 0M11.5 5.6a7 7 0 0 1 0 12.8M16.5 4a9 9 0 0 1 0 16";
    inline const char* const glitch = "M2 13h5V6h4v12h4v-7h7M3 6h1m16 12h2";
    inline const char* const cards = "M8 19l-5-2a1 1 0 0 1-.6-1.3l3.8-11a1 1 0 0 1 1.3-.6L10 5M9 4h12v16H9zM15 8l2.5 4-2.5 4-2.5-4z";
    inline const char* const undo = "M9 4 3 10l6 6M3 10h11c4.6 0 6.9 2 6.9 5.4S18.5 21 14.5 21H12";
    inline const char* const freeze = "M12 2v20M9.5 3.5 12 6l2.5-2.5M9.5 20.5 12 18l2.5 2.5M3.3 7l17.4 10M3.6 10 7 9l-1-3.4M20.4 14 17 15l1 3.4M3.3 17 20.7 7M6 18.4 7 15l-3.4-1M18 5.600 17 9l3.400 1";
    inline const char* const drift = "M2 8q5-5 10 0t10 0M2 12.5q5-5 10 0t10 0M2 17q5-5 10 0t10 0";
    inline const char* const headphones = "M4 14v-2a8 8 0 0 1 16 0v2M4 14h3v6H5a1 1 0 0 1-1-1zM20 14h-3v6h2a1 1 0 0 0 1-1z";
    inline const char* const dice = "M6 3h12a3 3 0 0 1 3 3v12a3 3 0 0 1-3 3H6a3 3 0 0 1-3-3V6a3 3 0 0 1 3-3zM8 8h.1M16 8h.1M12 12h.1M8 16h.1M16 16h.1";
    inline const char* const play = "M7 4l13 8-13 8z";
    inline const char* const stop = "M6 6h12v12H6z";
    inline const char* const record = "M19 12a7 7 0 1 1-14 0a7 7 0 1 1 14 0z";
    inline const char* const memory = "M20.600 12.500a9 9 0 1 0-4.800 7.100M20 15v6m-2.700-2.700L20 21l2.700-2.700";
    inline const char* const gear = "M12 15.5a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7zM19 12l2.5-1-1-3-2.7.3-1.5-1.900.700-2.600-3-1-1.300 2.400h-2.400L9 2.800l-3 1 .700 2.600-1.500 1.900-2.700-.300-1 3L4 12l-2.500 1 1 3 2.700-.300 1.500 1.900-.700 2.600 3 1 1.300-2.400h2.400l1.300 2.400 3-1-.700-2.600 1.500-1.900 2.700.300 1-3z";
}

// disegna un'icona dentro "area"; piena per play, stop e registrazione
inline void drawIcon (juce::Graphics& g, const char* svg, juce::Rectangle<float> area, juce::Colour c, bool filled = false, float stroke = 1.8f)
{
    const float size = juce::jmin (area.getWidth(), area.getHeight());
    auto p = juce::Drawable::parseSVGPath (svg);
    const auto t = juce::AffineTransform::scale (size / 24.0f)
                       .translated (area.getCentreX() - size * 0.5f, area.getCentreY() - size * 0.5f);
    g.setColour (c);
    if (filled) g.fillPath (p, t);
    else g.strokePath (p, juce::PathStrokeType (stroke * size / 24.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), t);
}

class Look : public juce::LookAndFeel_V4
{
public:
    Look()
    {
        setColour (juce::PopupMenu::backgroundColourId, colour::panel);
        setColour (juce::PopupMenu::textColourId, colour::ink);
        setColour (juce::PopupMenu::headerTextColourId, colour::soft);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colour::inset);
        setColour (juce::PopupMenu::highlightedTextColourId, colour::ink);
        setColour (juce::ComboBox::backgroundColourId, colour::panel);
        setColour (juce::ComboBox::textColourId, colour::ink);
        setColour (juce::ComboBox::outlineColourId, colour::faint.withAlpha (0.5f));
        setColour (juce::ComboBox::arrowColourId, colour::soft);
        setColour (juce::TooltipWindow::backgroundColourId, colour::panel);
        setColour (juce::TooltipWindow::textColourId, colour::ink);
        setColour (juce::TooltipWindow::outlineColourId, colour::faint);
        setColour (juce::BubbleComponent::backgroundColourId, colour::panel);   // fumetto del valore
        setColour (juce::BubbleComponent::outlineColourId, colour::line);
        setColour (juce::AlertWindow::backgroundColourId, colour::panel);
        setColour (juce::AlertWindow::textColourId, colour::ink);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle, juce::Slider&) override
    {
        const auto track = juce::Rectangle<float> ((float) x, (float) y + (float) h * 0.5f - 2.0f, (float) w, 4.0f);
        g.setColour (colour::line);
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (juce::Colours::white);
        g.fillRect (track.withY (track.getBottom()).withHeight (1.2f));
        const auto thumb = juce::Rectangle<float> (11.0f, juce::jmin (18.0f, (float) h)).withCentre ({ pos, track.getCentreY() });
        raised (g, thumb, 3.0f, 2.5f);
        g.setColour (colour::faint);
        g.drawRoundedRectangle (thumb, 3.0f, 1.0f);
    }
    int getSliderThumbRadius (juce::Slider&) override { return 6; }

    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override
    {
        auto r = juce::Rectangle<int> (x, y, w, h).toFloat();
        const float size = juce::jmin (r.getWidth(), r.getHeight());
        const auto c = r.getCentre();
        for (int i = 0; i <= 20; ++i)
        {
            const float a = start + (end - start) * (float) i / 20.0f;
            g.setColour ((float) i / 20.0f <= pos && pos > 0 ? colour::ink : colour::faint);
            g.drawLine ({ c.getPointOnCircumference (size * 0.44f, a), c.getPointOnCircumference (size * 0.5f, a) }, i % 5 == 0 ? 1.6f : 1.0f);
        }
        const auto knob = juce::Rectangle<float> (size * 0.74f, size * 0.74f).withCentre (c);
        raised (g, knob, knob.getWidth() * 0.5f, 3.5f);
        const float a = start + (end - start) * pos;
        g.setColour (colour::ink);
        g.drawLine ({ c.getPointOnCircumference (knob.getWidth() * 0.31f, a), c.getPointOnCircumference (knob.getWidth() * 0.46f, a) }, 2.5f);
        drawIcon (g, icon::drift, knob.reduced (knob.getWidth() * 0.27f), colour::soft);
    }

    juce::Font getPopupMenuFont() override { return font (15.0f); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return font (13.0f); }
};
} // namespace ui
