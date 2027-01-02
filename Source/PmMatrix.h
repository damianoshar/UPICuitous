#pragma once
#include <array>
#include <cstddef>

namespace upic::phase_modulation
{
    constexpr std::size_t kMatrixOperators = 5;

    struct Matrix
    {
        // Rows are sources; columns are destinations. Depth is in radians.
        std::array<std::array<float, kMatrixOperators>, kMatrixOperators> depth {};
        std::array<float, kMatrixOperators> output { 1, 0, 0, 0, 0 };
        std::array<float, kMatrixOperators> ratio { 1, 2, 2, 3, 5 };

        bool operator== (const Matrix& other) const noexcept
        {
            return depth == other.depth && output == other.output && ratio == other.ratio;
        }
    };
}
