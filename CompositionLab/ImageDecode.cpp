#include "ImageDecode.h"

#include "guerrero/image/Bmp.h"

#include <algorithm>
#include <cmath>

namespace compositionlab {
namespace {

bool writePgm (const juce::File& file, int width, int height,
               const std::vector<std::uint8_t>& grey, juce::String& error)
{
    juce::MemoryOutputStream out;
    out.write ("P5\n", 3);
    out.write (juce::String (width).toRawUTF8(),
               (size_t) juce::String (width).length());
    out.write (" ", 1);
    out.write (juce::String (height).toRawUTF8(),
               (size_t) juce::String (height).length());
    out.write ("\n255\n", 5);
    out.write (grey.data(), grey.size());
    if (! file.replaceWithData (out.getData(), out.getDataSize()))
    {
        error = "could not write the decoded image";
        return false;
    }
    return true;
}

} // anonymous namespace

bool decodeImageToPgm (const juce::File& imageFile, const juce::File& pgmFile,
                       juce::String& error, int maxWidth)
{
    error.clear();
    if (! imageFile.existsAsFile())
    {
        error = "the image file does not exist";
        return false;
    }
    maxWidth = juce::jlimit (4, 1024, maxWidth);

    int width = 0, height = 0;
    std::vector<std::uint8_t> grey;

    if (imageFile.hasFileExtension ("bmp"))
    {
        juce::MemoryBlock bytes;
        if (! imageFile.loadFileAsData (bytes))
        {
            error = "could not read the BMP file";
            return false;
        }
        guerrero::image::BmpImage bmp;
        std::string bmpError;
        if (! guerrero::image::parseBmp (
                static_cast<const std::uint8_t*> (bytes.getData()),
                bytes.getSize(), bmp, bmpError))
        {
            error = juce::String (bmpError);
            return false;
        }
        width = std::min (maxWidth, bmp.width);
        height = std::clamp (
            (int) std::lround ((double) bmp.height * width / bmp.width),
            1, maxWidth);
        grey.resize ((size_t) width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const int sx = x * bmp.width / width;
                const int sy = y * bmp.height / height;
                const size_t at = ((size_t) sy * bmp.width + sx) * 3;
                const int value = (int) std::lround (
                    0.299 * bmp.rgb[at] + 0.587 * bmp.rgb[at + 1]
                    + 0.114 * bmp.rgb[at + 2]);
                grey[(size_t) y * width + x] =
                    (std::uint8_t) juce::jlimit (0, 255, value);
            }
    }
    else
    {
        const auto image = juce::ImageFileFormat::loadFrom (imageFile);
        if (! image.isValid())
        {
            error = "JUCE could not decode the image (PNG/JPEG)";
            return false;
        }
        width = std::min (maxWidth, image.getWidth());
        height = std::clamp (
            (int) std::lround ((double) image.getHeight() * width
                               / image.getWidth()),
            1, maxWidth);
        const auto scaled = image.rescaled (
            width, height, juce::Graphics::mediumResamplingQuality);
        grey.resize ((size_t) width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                grey[(size_t) y * width + x] = (std::uint8_t) juce::jlimit (
                    0, 255, (int) std::lround (
                                 scaled.getPixelAt (x, y)
                                     .getPerceivedBrightness()
                                 * 255.0));
    }

    if (width < 1 || height < 1 || grey.empty())
    {
        error = "the decoded image has no pixels";
        return false;
    }
    return writePgm (pgmFile, width, height, grey, error);
}

} // namespace compositionlab
