#include "../ExactValue.h"
#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../Knob.h"
#include "../UpicButtonIcons.h"
#include "../UpicLookAndFeel.h"

//==============================================================================
// R5.22 (the review's R055): the look and feel.
//
// The app's LookAndFeel is nested inside MainComponent: the window's shell
// carries the app's widget styling with it - the fonts, the button icons,
// the status line and the knob's fallback track. Nothing outside the shell
// can name the class, and nothing can tell it apart from JUCE's default look
// and feel except by looking at what it does.
//
// This suite is the look and feel's contract. It reads the look and feel
// through the one door there is - the one the window has installed - and it
// pins:
//
//   - that the window's look and feel is the app's own and not JUCE's
//     default: the button's font does not follow the button's height;
//   - the fonts: the button's, the combo box's and the label's;
//   - that the fonts follow the layout's scale;
//   - the knob's fallback: the slider's area is the knob's own track;
//   - the button's icon: it is drawn, and it is drawn beside the caption.
//
// The move adds the check that pins the edge against the app: the window's
// look and feel is the app's own class and not a copy of it.
//
// A note on the pixels: an image is read after the Graphics that drew into
// it has gone, and the images here are ARGB, so a translucent stroke keeps
// its own colour.
//==============================================================================

namespace
{
    /** The pixels of one colour in an image, and where they are. */
    struct Pixels
    {
        int count = 0;
        int left = 0;
        int right = -1;

        bool empty() const { return count == 0; }
    };

    /** Every pixel of an image that matches, and the span they cover. */
    template <typename Matcher>
    Pixels pixelsNear (const juce::Image& img, Matcher matches)
    {
        Pixels out;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                if (! matches (img.getPixelAt (x, y)))
                    continue;

                if (out.count == 0)
                {
                    out.left = x;
                    out.right = x;
                }
                else
                {
                    out.left = juce::jmin (out.left, x);
                    out.right = juce::jmax (out.right, x);
                }
                ++out.count;
            }
        return out;
    }

    /** The icon's own colour: the SVG's stroke is a pale grey-white. */
    bool isIconColour (const juce::Colour& c)
    {
        return c.getRed() > 20 && c.getGreen() > 20 && c.getBlue() > 20;
    }

    /** The caption's own colour: the button's text colour, set by the test. */
    bool isCaptionColour (const juce::Colour& c)
    {
        return c.getGreen() > 60 && c.getRed() < 60 && c.getBlue() < 60;
    }

    /** The design size of the app's fonts, and the layout's scale.
        P6: the ordinary control wears the interactive step - the primary
        step belongs to the row that holds a primary action.
    */
    float designFontHeight (float layoutScale)
    {
        const float design = upic::type_theme::look().interactive.size;
        return juce::jlimit (8.0f, design, design * layoutScale);
    }
}

void upic::runLookAndFeelChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the look and feel the window installs --------------------------------

    auto mcHolder = std::make_unique<MainComponent>();
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    auto& laf = mc.getLookAndFeel();

    // The window's look and feel is the app's own class and not a copy of
    // it: the class the window installs is the one the app owns.
    check (dynamic_cast<upic::UpicLookAndFeel*> (&laf) != nullptr,
           "R5.22 the window's look and feel is the app's look and feel");

    // The app's button font does not follow the button's height: every
    // button in the toolbar is one size, and JUCE's default would shrink a
    // short button's text to fit it.
    juce::TextButton shortButton;
    shortButton.setBounds (0, 0, 120, 20);
    juce::TextButton tallButton;
    tallButton.setBounds (0, 0, 120, 40);

    juce::LookAndFeel_V4 stock;

    const auto shortFont = laf.getTextButtonFont (shortButton, 20);
    const auto tallFont  = laf.getTextButtonFont (tallButton, 40);
    const auto stockShort = stock.getTextButtonFont (shortButton, 20);
    const auto stockTall  = stock.getTextButtonFont (tallButton, 40);

    check (upic::exactlyEqual (shortFont.getHeight(), tallFont.getHeight())
           && ! upic::exactlyEqual (stockShort.getHeight(), stockTall.getHeight()),
           "R5.22 the window installs a look and feel of its own",
           juce::String (shortFont.getHeight(), 2) + " px / "
             + juce::String (tallFont.getHeight(), 2) + " px, JUCE's "
             + juce::String (stockShort.getHeight(), 2) + " px / "
             + juce::String (stockTall.getHeight(), 2) + " px");

    // --- the fonts ------------------------------------------------------------

    const auto scale = SelfTestAccess::layoutScale (mc);
    check (upic::exactlyEqual (shortFont.getHeight(), designFontHeight (scale)),
           "R5.22 the button's font is the design size",
           juce::String (shortFont.getHeight(), 2) + " px at scale "
             + juce::String (scale, 3));

    juce::ComboBox box;
    box.setBounds (0, 0, 120, 20);
    const auto boxFont = laf.getComboBoxFont (box);
    check (upic::exactlyEqual (boxFont.getHeight(), shortFont.getHeight()),
           "R5.22 the combo box's font is the button's font",
           juce::String (boxFont.getHeight(), 2) + " px");

    {
        juce::Label label;
        label.setFont (juce::Font (juce::FontOptions (12.0f)));
        const auto labelFont = laf.getLabelFont (label);
        check (upic::exactlyEqual (labelFont.getHeight(), label.getFont().getHeight() * scale),
               "R5.22 the label's font follows the layout's scale",
               juce::String (labelFont.getHeight(), 2) + " px at scale "
                 + juce::String (scale, 3));
    }

    // The toolbar no longer fits in a short window, so the layout shrinks and
    // the fonts shrink with it.
    {
        bool followed = true;
        bool shrank = false;
        float smallest = 1.0f;
        juce::String detail;

        for (const int h : { 800, 700, 600, 500, 420, 360, 300 })
        {
            mc.setSize (1280, h);
            const auto s = SelfTestAccess::layoutScale (mc);
            const auto expected = designFontHeight (s);
            const auto actual = laf.getTextButtonFont (shortButton, 20).getHeight();

            if (! upic::exactlyEqual (actual, expected))
            {
                followed = false;
                detail = juce::String (actual, 2) + " px, expected "
                       + juce::String (expected, 2) + " px at scale "
                       + juce::String (s, 3);
            }

            if (s < smallest)
            {
                smallest = s;
                detail = juce::String (actual, 2) + " px at scale "
                       + juce::String (s, 3);
            }

            if (s < 0.999f)
                shrank = true;
        }

        check (followed && shrank,
               "R5.22 the fonts follow the layout's scale",
               detail);
    }

    // --- the knob's fallback --------------------------------------------------
    // The fallback draws its own track and its own value text, so the
    // slider's area has to be the track's area - the drag and the drawing
    // then agree.
    {
        upic::Knob knob;
        knob.setBounds (0, 0, 120, 24);
        knob.setFallback (true);

        const auto knobLayout = laf.getSliderLayout (knob);
        const auto track = knob.fallbackTrackArea().reduced (upic::Knob::kTrackInset, 0);

        check (knobLayout.sliderBounds == track,
               "R5.22 the knob's fallback track is the slider's area",
               knobLayout.sliderBounds.toString() + " / " + track.toString());

        check (knobLayout.textBoxBounds.isEmpty(),
               "R5.22 the knob's fallback has no text box",
               knobLayout.textBoxBounds.toString());
    }

    // An ordinary slider is none of the app's business: it keeps JUCE's
    // layout.
    {
        juce::Slider plain;
        plain.setBounds (0, 0, 100, 20);

        const auto appLayout = laf.getSliderLayout (plain);
        const auto stockLayout = stock.getSliderLayout (plain);
        check (appLayout.sliderBounds == stockLayout.sliderBounds
               && appLayout.textBoxBounds == stockLayout.textBoxBounds,
               "R5.22 an ordinary slider keeps JUCE's layout",
               appLayout.sliderBounds.toString());
    }

    // --- the button's icon ----------------------------------------------------
    // The icon is an addition to the original visible label, never a
    // replacement: the caption is still there, and the icon is beside it.
    {
        juce::TextButton iconButton ("Play");
        iconButton.setName ("Play");
        iconButton.setBounds (0, 0, 120, 30);
        iconButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff00ff00));

        juce::Image iconImage (juce::Image::ARGB, 120, 30, true);
        {
            juce::Graphics g (iconImage);
            laf.drawButtonText (g, iconButton, false, false);
        }

        const auto iconPixels = pixelsNear (iconImage, isIconColour);
        check (iconPixels.count >= 8,
               "R5.22 a button draws its icon",
               juce::String (iconPixels.count) + " px");

        const auto captionPixels = pixelsNear (iconImage, isCaptionColour);
        check (captionPixels.count >= 8,
               "R5.22 the button's caption is drawn beside the icon",
               juce::String (captionPixels.count) + " px");

        check (! iconPixels.empty() && ! captionPixels.empty()
               && iconPixels.right < captionPixels.left,
               "R5.22 the icon sits to the left of the caption",
               juce::String (iconPixels.left) + ".." + juce::String (iconPixels.right)
                 + " / " + juce::String (captionPixels.left) + ".."
                 + juce::String (captionPixels.right));
    }

    // A button with no icon of its own draws none.
    {
        juce::TextButton plainButton ("Plain");
        plainButton.setName ("plainBtn");
        plainButton.setBounds (0, 0, 120, 30);
        plainButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff00ff00));

        juce::Image plainImage (juce::Image::ARGB, 120, 30, true);
        {
            juce::Graphics g (plainImage);
            laf.drawButtonText (g, plainButton, false, false);
        }

        const auto iconPixels = pixelsNear (plainImage, isIconColour);
        check (iconPixels.count == 0,
               "R5.22 a button without an icon draws none",
               juce::String (iconPixels.count) + " px");
    }
}
