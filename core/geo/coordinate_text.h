// Coordinates from whatever a map app gives when a pin is copied (phase 7 ruling 192): the wall's manual field and the phone page take
// the same text, and both parsers are held to one set of vectors (tests/data/coordinate_text_vectors.json).
//
// Accepted (offline: nothing is looked up):
//   - two numbers: "25.36, 49.58", "25.36 49.58", "25.36;49.58", in Latin or Arabic-Indic digits (U+0660..U+0669, U+06F0..U+06F9),
//     with «٫» (U+066B) or '.' for the decimals and «،» (U+060C), «٬» (U+066C) or ',' between them; latitude first, unless hemisphere
//     letters say otherwise ("25.36° N, 49.58° E", "49.58E 25.36N"; S and W are negative);
//   - degrees, minutes, seconds: 25°21'52.8"N 49°35'15.5"E;
//   - geo: links (RFC 5870): geo:25.36,49.58 , geo:25.36,49.58;u=10 , geo:0,0?q=25.36,49.58(label);
//   - map links holding coordinates, in this order of preference: Google's exact pin "!3d<lat>!4d<lng>", a query value that is a pair
//     (q, query, ll, sll, coordinate, daddr, destination, center, saddr), OpenStreetMap's mlat/mlon, a "@<lat>,<lng>" path segment
//     (Google's view centre), "/search/<lat>,<lng>" or "/place/<lat>,<lng>", OpenStreetMap's "#map=<zoom>/<lat>/<lng>";
//   - full plus codes (Open Location Code, eight digits before '+'), with or without a place name after them: 7HQV8HQ8+QC.
// Refused, each with its own code (core/errors/messages_ar.cpp says it plainly to the operator):
//   - short links that need the internet to resolve (maps.app.goo.gl, goo.gl, g.co, bit.ly, osm.org/go, maps.apple, ...): short_link;
//   - short plus codes (fewer than eight digits before '+'; they need a reference place): short_plus_code;
//   - text or a link with no coordinates in it, or a minus sign beside a hemisphere letter ("-40.7 N"): no_coordinates;
//   - numbers outside latitude/longitude range, or DMS minutes or seconds of 60 or more: out_of_range;
//   - more than 512 characters after trimming: too_long.
#pragma once

#include <QString>

#include "common/result.h"

namespace mithnah::geo {

namespace errors {
constexpr const char* kEmpty = "geo.empty";
constexpr const char* kShortLink = "geo.short_link";
constexpr const char* kShortPlusCode = "geo.short_plus_code";
constexpr const char* kNoCoordinates = "geo.no_coordinates";
constexpr const char* kOutOfRange = "geo.out_of_range";
constexpr const char* kTooLong = "geo.too_long";
}  // namespace errors

struct LatLng {
    double lat = 0;
    double lng = 0;
};

/// The coordinates in `text` (see the file comment), or one of the errors above. Total: never throws, any input gives an answer.
common::Result<LatLng> parseCoordinateText(const QString& text);

/// Decodes a full Open Location Code (no locality) to the centre of its area; nothing for a short or malformed code. Exposed for tests.
common::Result<LatLng> decodePlusCode(const QString& code);

}  // namespace mithnah::geo
