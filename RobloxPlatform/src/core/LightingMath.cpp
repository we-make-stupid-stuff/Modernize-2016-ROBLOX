// ================================
// 	ROBLOX ENGINE REWRITE
//
//	LightingMath.cpp - shared old two-lamp Lighting math (sun/moon solution + Lamp0/Lamp1/Ambient packing).
//
//	TODOS: per-material specular (R5); reconcile table vs Gus GL in agents/vera.md CLAIM #107
// ================================
#include "RobloxPlatform/core/LightingMath.h"

#include <cmath>

namespace RobloxPlatform::Core {
namespace {

constexpr double kDay = 86400.0; // DAY (G3DGameUnits.h:29)
constexpr double kHour = 3600.0; // HOUR
constexpr double kSunrise = 21600.0; // SUNRISE = DAY/4
constexpr double kSunset = 64800.0; // SUNSET = DAY*3/4
constexpr double kRiseSet = 1800.0; // sunRiseAndSetTime = HOUR/2
constexpr double kPi = 3.14159265358979323846;
constexpr double kEarthTilt = 0.4101523745696317853; // 23.5 degrees in radians (old toRadians(23.5))
constexpr double kMoonTilt = 0.08726646259971647825; // 5 degrees in radians (old toRadians(5))
constexpr double kSolarYearSec = 365.2564 * 86400.0; // solarYear, seconds
constexpr double kHalfSolarYearDays = 182.6282; // halfSolarYear, days as written in old cpp (no *DAY, copied verbatim)
constexpr double kMoonPhaseIntervalSec = 29.53 * 86400.0; // moonPhaseInterval, seconds

void evalSpline(double t, const double* times, const float (*colors)[3], int count, float out[3]) { // linearSpline with endpoint clamping (old spline semantics)
    if (t <= times[0]) { for (int c = 0; c < 3; ++c) out[c] = colors[0][c]; return; }
    if (t >= times[count - 1]) { for (int c = 0; c < 3; ++c) out[c] = colors[count - 1][c]; return; }
    for (int i = 0; i + 1 < count; ++i) {
        if (t >= times[i] && t <= times[i + 1]) {
            const double span = times[i + 1] - times[i];
            const double f = span > 0.0 ? (t - times[i]) / span : 0.0;
            for (int c = 0; c < 3; ++c) out[c] = static_cast<float>(colors[i][c] + (colors[i + 1][c] - colors[i][c]) * f);
            return;
        }
    }
    for (int c = 0; c < 3; ++c) out[c] = colors[count - 1][c]; // unreachable for ascending tables, kept loud-free
}

void rotateAxisAngle(const float v[3], const float axis[3], double angleRad, float out[3]) { // Rodrigues rotation (old Matrix3::fromAxisAngle(fast))
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    const double kx = axis[0];
    const double ky = axis[1];
    const double kz = axis[2];
    const double cx = ky * v[2] - kz * v[1];
    const double cy = kz * v[0] - kx * v[2];
    const double cz = kx * v[1] - ky * v[0];
    const double d = kx * v[0] + ky * v[1] + kz * v[2];
    out[0] = static_cast<float>(v[0] * c + cx * s + kx * d * (1.0 - c));
    out[1] = static_cast<float>(v[1] * c + cy * s + ky * d * (1.0 - c));
    out[2] = static_cast<float>(v[2] * c + cz * s + kz * d * (1.0 - c));
}

void axisFromZCross(const float v[3], float axis[3]) { // normalize(unitZ x v); v is in the XY plane (unit), length is 1 before normalize
    axis[0] = -v[1]; axis[1] = v[0]; axis[2] = 0.0f; // (0,0,1) x (x,y,z) = (-y, x, 0)
    const double len = std::sqrt(static_cast<double>(axis[0]) * axis[0] + static_cast<double>(axis[1]) * axis[1] + static_cast<double>(axis[2]) * axis[2]);
    if (len > 1e-9) { axis[0] = static_cast<float>(axis[0] / len); axis[1] = static_cast<float>(axis[1] / len); axis[2] = static_cast<float>(axis[2] / len); }
    else { axis[0] = 1.0f; axis[1] = 0.0f; axis[2] = 0.0f; }
}

float colorLength(const float c[3]) { return std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]); } // Color3::length() (Euclidean, old presetLighting)

float minWhite(float v) { return v < 1.0f ? v : 1.0f; } // Color3::min(white) per channel, no lower clamp (old setLighting call)

} // namespace

SunSolution computeSunSolution(const LightingProps& props) { // old setTime(t=ClockTime seconds) sun/moon + 5 splines (LightingParameters.cpp:67-175)
    SunSolution out{};
    double clock = std::fmod(static_cast<double>(props.clockHours), 24.0); // ClockTime wraps to 24h (old setTimeFloat/setTime)
    if (clock < 0.0) clock += 24.0;
    const double t = clock * kHour; // GameTime seconds-of-day: old Lighting::getGameTime() returns timeOfDay seconds only, so t < DAY always here
    const double sourceAngle = 2.0 * kPi * t / kDay; // 0 at midnight (old :80)
    out.fakeSunDir[0] = static_cast<float>(std::sin(sourceAngle)); out.fakeSunDir[1] = static_cast<float>(-std::cos(sourceAngle)); out.fakeSunDir[2] = 0.0f; // fake sun (old :83-85)
    const double latRad = static_cast<double>(props.latitudeDeg) * kPi / 180.0;
    const double dayOfYearOffset = (t - t * std::floor(t / kSolarYearSec)) / kDay; // days into year; t<DAY makes this t/DAY (<=1) exactly as old time-of-day-only calls did
    const double moonPhase = std::floor(t / kMoonPhaseIntervalSec) + 0.75; // initialMoonPhase 0.75 (old :100, :29-40)
    const double sunOffset = -kEarthTilt * std::cos(kPi * (dayOfYearOffset - kHalfSolarYearDays) / kHalfSolarYearDays) - latRad; // old :105
    const double moonOffset = (-kEarthTilt + kMoonTilt) * std::sin(moonPhase * 4.0) - latRad; // old :106
    float sunAxis[3]{}; axisFromZCross(out.fakeSunDir, sunAxis);
    rotateAxisAngle(out.fakeSunDir, sunAxis, sunOffset, out.trueSunDir); // old :109-110
    const double moonAngle = moonPhase * 2.0 * kPi + sourceAngle;
    const float trueMoonRaw[3] = {static_cast<float>(std::sin(moonAngle)), static_cast<float>(-std::cos(moonAngle)), 0.0f}; // old :112-114
    float moonAxis[3]{}; axisFromZCross(trueMoonRaw, moonAxis);
    rotateAxisAngle(trueMoonRaw, moonAxis, moonOffset, out.moonDir); // old :115-116 (fromAxisAngleFast is the same Rodrigues form)
    if (props.physicallyCorrect) { // old :131-140: SUN unless trueSun.y <= -0.3, then MOON is the active source
        out.isMoon = !(out.trueSunDir[1] > -0.3f);
        const float* active = out.isMoon ? out.moonDir : out.trueSunDir;
        for (int c = 0; c < 3; ++c) out.sunDir[c] = active[c];
    } else { // old :120-130: fake arc, MOON (+pi) when sourceAngle < pi/2 or > 3pi/2
        double activeAngle = sourceAngle;
        out.isMoon = (activeAngle < kPi / 2.0) || (activeAngle > 3.0 * kPi / 2.0);
        if (out.isMoon) activeAngle += kPi;
        out.sunDir[0] = static_cast<float>(std::sin(activeAngle)); out.sunDir[1] = static_cast<float>(-std::cos(activeAngle)); out.sunDir[2] = 0.0f;
    }
    { // lightColor spline, dayDiffuse = white*0.75 (old :146-149)
        static const double times[] = {0.0, kSunrise - kHour, kSunrise, kSunrise + kRiseSet / 4.0, kSunrise + kRiseSet, kSunset - kRiseSet, kSunset - kRiseSet / 2.0, kSunset, kSunset + kHour / 2.0, kDay};
        static const float colors[][3] = {{0.2f, 0.2f, 0.2f}, {0.1f, 0.1f, 0.1f}, {0.0f, 0.0f, 0.0f}, {0.6f, 0.6f, 0.0f}, {0.75f, 0.75f, 0.75f}, {0.75f, 0.75f, 0.75f}, {0.1f, 0.1f, 0.075f}, {0.1f, 0.05f, 0.05f}, {0.1f, 0.1f, 0.1f}, {0.2f, 0.2f, 0.2f}};
        evalSpline(t, times, colors, 10, out.lightColor);
    }
    { // ambient spline, dayAmbient = white*0.40 (old :152-155)
        static const double times[] = {0.0, kSunrise - kHour, kSunrise, kSunrise + kRiseSet / 4.0, kSunrise + kRiseSet, kSunset - kRiseSet, kSunset - kRiseSet / 2.0, kSunset, kSunset + kHour / 2.0, kDay};
        static const float colors[][3] = {{0.0f, 0.1f, 0.3f}, {0.0f, 0.0f, 0.1f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.40f, 0.40f, 0.40f}, {0.40f, 0.40f, 0.40f}, {0.5f, 0.2f, 0.2f}, {0.05f, 0.05f, 0.1f}, {0.0f, 0.0f, 0.1f}, {0.0f, 0.1f, 0.3f}};
        evalSpline(t, times, colors, 10, out.ambient);
    }
    { // diffuseAmbient spline (old :158-161)
        static const double times[] = {0.0, kSunrise - kHour, kSunrise, kSunrise + kRiseSet / 2.0, kSunrise + kRiseSet, kSunset - kRiseSet, kSunset - kRiseSet / 2.0, kSunset, kSunset + kHour / 2.0, kDay};
        static const float colors[][3] = {{0.1f, 0.1f, 0.17f}, {0.05f, 0.06f, 0.07f}, {0.08f, 0.08f, 0.01f}, {0.75f, 0.75f, 0.75f}, {0.75f, 0.75f, 0.75f}, {0.35f, 0.35f, 0.35f}, {0.5f, 0.2f, 0.2f}, {0.05f, 0.05f, 0.1f}, {0.06f, 0.06f, 0.07f}, {0.1f, 0.1f, 0.17f}};
        evalSpline(t, times, colors, 10, out.diffuseAmbient);
    }
    { // skyAmbient spline (old :164-167)
        static const double times[] = {0.0, kSunrise - 2.0 * kHour, kSunrise - kHour, kSunrise - kHour / 2.0, kSunrise, kSunrise + kRiseSet, kSunset - kRiseSet, kSunset, kSunset + kHour / 3.0, kDay};
        static const float colors[][3] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.07f, 0.07f, 0.1f}, {0.2f, 0.15f, 0.01f}, {0.2f, 0.15f, 0.01f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {0.4f, 0.2f, 0.05f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
        evalSpline(t, times, colors, 10, out.skyAmbient);
    }
    { // skyAmbient2 spline (old :170-173; 0.7* entries pre-multiplied)
        static const double times[] = {0.0, kSunrise - 3.0 * kHour, kSunrise - 2.0 * kHour, kSunrise - kHour / 2.0, kSunrise, kSunrise + kRiseSet, kSunset - kRiseSet, kSunset, kSunset + kHour / 3.0, kSunset + 2.0 * kHour, kSunset + 3.0 * kHour, kDay};
        static const float colors[][3] = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.21f, 0.21f, 0.28f}, {0.4f, 0.3f, 0.3f}, {0.3f, 0.2f, 0.3f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {0.4f, 0.3f, 0.2f}, {0.3f, 0.2f, 0.3f}, {0.3f, 0.2f, 0.3f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
        evalSpline(t, times, colors, 12, out.skyAmbient2);
    }
    double brightness = static_cast<double>(props.brightness); // globalBrightness = clamp(Brightness, 0.05, 5.0) (old :1657)
    if (brightness < 0.05) brightness = 0.05;
    if (brightness > 5.0) brightness = 5.0;
    float topBase = 0.3333f * (props.colorShiftTop[0] + props.colorShiftTop[1] + props.colorShiftTop[2]); // literal 0.3333f as old :1654
    float bottomBase = 0.3333f * (props.colorShiftBottom[0] + props.colorShiftBottom[1] + props.colorShiftBottom[2]); // literal 0.3333f as old :1651
    float key[3]{}; float fill[3]{}; // skylightFactor = 1 (old default RenderView.h:103), so the *= skylightFactor steps are identity
    for (int c = 0; c < 3; ++c) {
        key[c] = static_cast<float>(out.lightColor[c] * 0.9 * brightness); // sunColor = lightColor*0.9, key = sunColor*GB (old :1660, :1664)
        fill[c] = static_cast<float>(out.lightColor[c] * 0.9 * brightness * 0.4); // fill = sunColor*GB*0.4, independent of topAdj (old :1668)
    }
    const float keyLen = colorLength(key);
    const float fillLen = colorLength(fill);
    for (int c = 0; c < 3; ++c) {
        key[c] += (props.colorShiftTop[c] - topBase) * keyLen; // topAdjustment = top - grey(mean*0.3333), key += topAdj*length(key) (old :1654-1655, :1665)
        fill[c] += (props.colorShiftBottom[c] - bottomBase) * fillLen; // bottomAdjustment likewise (old :1651-1652, :1669)
        out.keyColor[c] = minWhite(key[c]); // setLighting min(key, white) (old :1672)
        out.fillColor[c] = minWhite(fill[c]); // setLighting min(fill, white) (old :1672)
        out.ambientColor[c] = out.ambient[c]; // unified AmbientColor value = ambient spline (Gus #105 model; old prop term rejected, see vera.md #107)
    }
    return out;
}

FogPack packFog(const LightingProps& props) { // old SceneManager::setFog pack verbatim (SceneManager.cpp:1194-1198)
    FogPack out{};
    for (int c = 0; c < 3; ++c) out.color[c] = props.fogColor[c];
    out.params[0] = 0.0f;
    out.params[1] = props.fogBegin;
    out.params[2] = props.fogEnd;
    out.params[3] = (props.fogBegin != props.fogEnd) ? 1.0f / (props.fogEnd - props.fogBegin) : 0.0f; // equal range => w=0 => fog factor 0 (old ternary, verbatim)
    return out;
}

} // namespace RobloxPlatform::Core
