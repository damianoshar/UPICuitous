#pragma once
#include <functional>

namespace upic
{
    // Stored values, sentinels and deterministic render tests require exact
    // equality. An epsilon here would hide small edits and break undo or cache
    // invalidation. Keep IEEE behavior for signed zero and NaN.
    template <typename A, typename B>
    constexpr bool exactlyEqual (const A& a, const B& b) noexcept
    {
        return std::equal_to<> {} (a, b);
    }
}
