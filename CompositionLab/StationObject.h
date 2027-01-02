#pragma once

#include "guerrero/geometry/Station3D.h"

namespace compositionlab {

// Keep the preview, direct transfer and saved object on the same routing.
inline guerrero::station::StationModel stationObject (
    const std::vector<guerrero::geometry::Point3>& points,
    const std::vector<guerrero::VoiceId>& voices,
    const std::vector<guerrero::MaterialId>& materials)
{
    auto model = guerrero::station::modelFromPoints (points);
    if (voices.size() == points.size())
        for (size_t i = 0; i < voices.size(); ++i)
            model.points[i].voiceId = voices[i];
    if (materials.size() == points.size())
        for (size_t i = 0; i < materials.size(); ++i)
            model.points[i].materialId = materials[i];
    return model;
}

} // namespace compositionlab
