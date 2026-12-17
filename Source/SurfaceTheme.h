#pragma once

//==============================================================================
// R5.21 (the review's R055 and R056), P10: the app's surfaces, by role.
//
// A surface names its role the way a control does (Source/UpicButtonIcons.h
// carries the role in the component's own property set), and the role's
// whole style - its colour, its type step and its spacing - lives in the
// theme registry's SurfaceLook: the card, the section, the plot, the table
// and the header.
//
// This header is the door into the active theme's surface roles. It holds no
// widget and no document, and it is free of JUCE: the colour is an ARGB value,
// the type is a plain step and the spacing is a number, so a role's style can
// be checked without a window.
//==============================================================================

#include <cstring>
#include "ThemeRegistry.h"
#include "UiMetrics.h"

namespace upic::surface_theme
{
    /** The surfaces' look: the active theme's surface roles. */
    using Look = SurfaceLook;

    /** One surface role's whole style. */
    using Style = SurfaceRoleStyle;

    /** The surfaces' look, as the active theme holds it.
        The roles are the members of `Look`: `card`, `section`, `plot`,
        `table` and `header`. */
    inline const Look& look()
    {
        return theme_registry::active().surfaces;
    }

    /** The style of one named surface role. An unknown or empty role names
        the card, the plain surface. */
    inline const Style& styleFor (const char* role)
    {
        const auto& surfaces = look();
        if (role != nullptr)
        {
            if (std::strcmp (role, ui_metrics::surface_roles::section) == 0)
                return surfaces.section;
            if (std::strcmp (role, ui_metrics::surface_roles::plot) == 0)
                return surfaces.plot;
            if (std::strcmp (role, ui_metrics::surface_roles::table) == 0)
                return surfaces.table;
            if (std::strcmp (role, ui_metrics::surface_roles::header) == 0)
                return surfaces.header;
        }
        return surfaces.card;
    }
}
