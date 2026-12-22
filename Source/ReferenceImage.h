#pragma once

#include <JuceHeader.h>
#include <cstdint>
#include <cstring>

#include "PickedFile.h"

namespace upic::reference_image
{
    constexpr juce::int64 maxFileBytes = 32 * 1024 * 1024;
    constexpr int maxSide = 8192;
    constexpr int maxPixels = 16 * 1024 * 1024;

    inline bool allowedSize (int64_t width, int64_t height)
    {
        return width > 0 && height > 0 && width <= maxSide && height <= maxSide && width * height <= maxPixels;
    }

    // Inspect the dimensions before passing compressed data to an image decoder.
    inline juce::Point<int> jpegSize (const uint8_t* bytes, size_t size)
    {
        size_t pos = 2;
        while (pos + 4 <= size && bytes[pos++] == 0xff)
        {
            while (pos < size && bytes[pos] == 0xff) ++pos;
            if (pos + 2 >= size) break;
            const auto marker = bytes[pos++];
            if (marker == 0xda || marker == 0xd9) break;
            if (marker == 1 || (marker >= 0xd0 && marker <= 0xd7)) continue;
            const size_t segment = juce::ByteOrder::bigEndianShort (bytes + pos);
            if (segment < 2 || segment > size - pos) break;
            if (marker >= 0xc0 && marker <= 0xcf && marker != 0xc4 && marker != 0xc8 && marker != 0xcc)
            {
                if (segment < 8) break;
                return { juce::ByteOrder::bigEndianShort (bytes + pos + 5),
                         juce::ByteOrder::bigEndianShort (bytes + pos + 3) };
            }
            pos += segment;
        }
        return {};
    }

    inline juce::Image decodeBitmap (const uint8_t* bytes, size_t size, juce::String& error)
    {
        using juce::ByteOrder;
        if (size < 54) return {};
        const auto offset = ByteOrder::littleEndianInt (bytes + 10);
        const auto header = ByteOrder::littleEndianInt (bytes + 14);
        if (header < 40 || header > size - 14 || offset > size || offset < 14 + header) return {};
        const int64_t width = (int32_t) ByteOrder::littleEndianInt (bytes + 18);
        const int64_t signedHeight = (int32_t) ByteOrder::littleEndianInt (bytes + 22);
        const auto height = std::abs (signedHeight);
        if (! allowedSize (width, height))
        {
            error = "Reference image dimensions exceed the limit";
            return {};
        }

        const auto bits = ByteOrder::littleEndianShort (bytes + 28);
        if (ByteOrder::littleEndianShort (bytes + 26) != 1
            || ByteOrder::littleEndianInt (bytes + 30) != 0 || (bits != 8 && bits != 24 && bits != 32))
        {
            error = "Use an uncompressed 8-, 24- or 32-bit BMP";
            return {};
        }

        const auto stride = (size_t) ((width * bits + 31) / 32 * 4);
        if (stride * (size_t) height > size - offset) return {};
        const auto entries = ByteOrder::littleEndianInt (bytes + 46);
        const auto paletteSize = entries == 0 ? 256u : entries;
        if (bits == 8 && (paletteSize > 256u || paletteSize * 4u > offset - (14u + header))) return {};
        const auto* palette = bytes + 14 + header;

        juce::Image image (juce::Image::RGB, (int) width, (int) height, false, juce::SoftwareImageType());
        juce::Image::BitmapData pixels (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < (int) height; ++y)
        {
            const auto row = signedHeight < 0 ? y : (int) height - 1 - y;
            const auto* source = bytes + offset + (size_t) row * stride;
            for (int x = 0; x < (int) width; ++x)
            {
                const auto* colour = source + (size_t) x * (bits / 8);
                if (bits == 8)
                {
                    if (*colour >= paletteSize) return {};
                    colour = palette + (size_t) *colour * 4;
                }
                pixels.setPixelColour (x, y, juce::Colour (colour[2], colour[1], colour[0]));
            }
        }
        return image;
    }

    inline juce::Image load (const juce::String& path, juce::String& error)
    {
        using juce::ByteOrder;
        error.clear();
        juce::URL source;
        if (juce::File::isAbsolutePath (path))
            source = juce::URL (juce::File (path));
       #if JUCE_ANDROID
        else if (path.startsWith ("content://"))
            source = juce::URL (path);
       #endif
        else
        {
            error = "Reference image path is unavailable";
            return {};
        }

        PickedFile picked;
        if (! readPickedFile (source, picked, maxFileBytes, error)) return {};
        auto stream = picked.file.createInputStream();
        if (stream == nullptr)
        {
            error = "Reference image could not be opened";
            return {};
        }
        juce::MemoryBlock data;
        stream->readIntoMemoryBlock (data, (juce::ssize_t) maxFileBytes + 1);
        const auto size = data.getSize();
        if (size > (size_t) maxFileBytes)
        {
            error = "Reference images must be 32 MiB or smaller";
            return {};
        }

        const auto* bytes = static_cast<const uint8_t*> (data.getData());
        const uint8_t png[] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        const bool isPng = size >= 24 && std::memcmp (bytes, png, sizeof png) == 0
                          && std::memcmp (bytes + 12, "IHDR", 4) == 0;
        const bool isJpeg = size >= 4 && bytes[0] == 0xff && bytes[1] == 0xd8;
        juce::Image image;
        if (isPng || isJpeg)
        {
            const auto jpeg = isJpeg ? jpegSize (bytes, size) : juce::Point<int>();
            const auto width = isPng ? (int64_t) ByteOrder::bigEndianInt (bytes + 16) : jpeg.x;
            const auto height = isPng ? (int64_t) ByteOrder::bigEndianInt (bytes + 20) : jpeg.y;
            if (! allowedSize (width, height))
            {
                error = "Reference image dimensions are invalid or exceed 8192 pixels per side or 16 megapixels";
                return {};
            }
            image = juce::ImageFileFormat::loadFrom (bytes, size);
        }
        else if (size >= 2 && bytes[0] == 'B' && bytes[1] == 'M')
        {
            image = decodeBitmap (bytes, size, error);
        }

        if (! image.isValid() && error.isEmpty()) error = "The reference image is corrupt or is not PNG, JPEG or BMP";
        return image;
    }

    struct Cache
    {
        juce::String path;
        juce::Time modified;
        juce::int64 bytes = -1;
        juce::Image image;
        juce::String error;

        // Only local files have inexpensive modification metadata. Provider
        // documents are retried when their reference is replaced or rebound.
        bool refresh (const juce::String& source, bool rebind)
        {
            const auto local = juce::File::isAbsolutePath (source) ? juce::File (source) : juce::File();
            const auto stamp = local != juce::File() ? local.getLastModificationTime() : juce::Time();
            const auto size = local.existsAsFile() ? local.getSize() : -1;
            if (path == source && modified == stamp && bytes == size
                && ! (rebind && source.startsWith ("content://"))) return false;
            path = source;
            modified = stamp;
            bytes = size;
            error.clear();
            image = path.isNotEmpty() ? load (path, error) : juce::Image();
            return true;
        }
    };
}
