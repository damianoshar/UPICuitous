#pragma once

// Lab-side image decoding: PNG/JPEG/BMP files become a small greyscale PGM
// that the engine's image-pgm generator can read. JUCE supplies the PNG/JPEG
// codecs; the engine supplies the BMP parser.

#include <JuceHeader.h>

namespace compositionlab {

// Downsample to at most maxWidth pixels wide (aspect preserved) and write a
// binary PGM (P5). BMP goes through the engine parser; anything else through
// JUCE's ImageFileFormat.
bool decodeImageToPgm (const juce::File& imageFile, const juce::File& pgmFile,
                       juce::String& error, int maxWidth = 128);

} // namespace compositionlab
