// What GEOS's C API doesn't show: whether a union works in floating point, or needs the snapping that
// OverlayNGRobust falls back on. For `oracle compare-repair`.
#include <geos/geom/Geometry.h>
#include <geos/geom/PrecisionModel.h>
#include <geos/operation/overlayng/OverlayNG.h>
#include <stdexcept>

extern "C" bool floating_union_fails(const void *a, const void *b) {
    using geos::operation::overlayng::OverlayNG;
    geos::geom::PrecisionModel floating;
    try {
        OverlayNG::overlay(static_cast<const geos::geom::Geometry *>(a), static_cast<const geos::geom::Geometry *>(b),
                           OverlayNG::UNION, &floating);
        return false;
    } catch (const std::runtime_error &) {
        return true;
    }
}
