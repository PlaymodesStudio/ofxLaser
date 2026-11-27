#include "ofxLaserZoneTransformPlanar.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ofxLaser {

namespace {
constexpr float kEpsilon = 1e-6f;
}

ZoneTransformPlanar::ZoneTransformPlanar() {
    transformParams.setName("ZoneTransformPlanarParams");
    srcRect.set(0, 0, 100, 100);
    setDstCorners({0, 0}, {100, 0}, {0, 100}, {100, 100});
}

bool ZoneTransformPlanar::update() {
    if (!getIsDirty()) return false;
    rebuildPlaneMapping();
    setDirty(false);
    return true;
}

void ZoneTransformPlanar::updateSrc(const ofRectangle& rect) {
    if (srcRect == rect) return;
    srcRect = rect;
    rebuildPlaneMapping();
    setDirty(true);
}

void ZoneTransformPlanar::setDstCorners(glm::vec2 topLeft,
                                         glm::vec2 topRight,
                                         glm::vec2 bottomLeft,
                                         glm::vec2 bottomRight) {
    const std::array<glm::vec2, 4> points = {
        topLeft, topRight, bottomLeft, bottomRight
    };
    if (dstPoints == points) return;
    dstPoints = points;
    rebuildPlaneMapping();
    setDirty(true);
}

void ZoneTransformPlanar::setDefault() {
    setDstCorners({192, 192}, {608, 192}, {192, 416}, {608, 416});
}

void ZoneTransformPlanar::setFov(float xDegrees, float yDegrees) {
    xDegrees = std::max(0.01f, xDegrees);
    yDegrees = std::max(0.01f, yDegrees);
    if (fovX == xDegrees && fovY == yDegrees) return;
    fovX = xDegrees;
    fovY = yDegrees;
    rebuildPlaneMapping();
    setDirty(true);
}

void ZoneTransformPlanar::setAutoFitX(bool enabled) {
    if (autoFitX == enabled) return;
    autoFitX = enabled;
    rebuildPlaneMapping();
    setDirty(true);
}

glm::vec2 ZoneTransformPlanar::angleToPlaneSlope(float angleX, float angleY) const {
    // Astres' two-axis galvo model, in the laser coordinate system:
    // d = (sin(x), sin(y) cos(x), -cos(x) cos(y)).
    const glm::vec3 direction(
        std::sin(angleX),
        std::sin(angleY) * std::cos(angleX),
        -std::cos(angleX) * std::cos(angleY));
    if (std::abs(direction.z) < kEpsilon) return {};
    return {direction.x / -direction.z, direction.y / -direction.z};
}

glm::vec2 ZoneTransformPlanar::sourceToUnitPlane(const glm::vec2& point) const {
    if (std::abs(srcRect.width) < kEpsilon || std::abs(srcRect.height) < kEpsilon) return {};
    return {(point.x - srcRect.x) / srcRect.width,
            (point.y - srcRect.y) / srcRect.height};
}

glm::vec2 ZoneTransformPlanar::unitPlaneToSource(const glm::vec2& point) const {
    return {srcRect.x + point.x * srcRect.width,
            srcRect.y + point.y * srcRect.height};
}

void ZoneTransformPlanar::rebuildPlaneMapping() {
    planeMappingValid = false;
    if (std::abs(srcRect.width) < kEpsilon || std::abs(srcRect.height) < kEpsilon
        || fovX <= 0.0f || fovY <= 0.0f) {
        return;
    }

    const float halfFovX = ofDegToRad(fovX) * 0.5f;
    const float halfFovY = ofDegToRad(fovY) * 0.5f;
    const glm::vec2 sourceCorners[] = {{0, 0}, {1, 0}, {0, 1}, {1, 1}};
    std::array<glm::vec2, 4> planeSlopes{};
    for (size_t i = 0; i < planeSlopes.size(); ++i) {
        const float targetX = dstPoints[i].x;
        const float targetY = dstPoints[i].y;
        // Destination handles are local to the projector output; source zone
        // rectangles may be tiled at non-zero X positions in the canvas.
        const float targetNormX = 2.0f * targetX / srcRect.width - 1.0f;
        const float targetNormY = 2.0f * targetY / srcRect.height - 1.0f;
        const float angleX = targetNormX * halfFovX;
        const float angleY = targetNormY * halfFovY;
        planeSlopes[i] = angleToPlaneSlope(angleX, angleY);
    }

    planeToSlopeWarper.updateHomography(sourceCorners[0], sourceCorners[1],
                                        sourceCorners[2], sourceCorners[3],
                                        planeSlopes[0], planeSlopes[1],
                                        planeSlopes[2], planeSlopes[3]);
    if (!planeToSlopeWarper.homographyValid) return;

    // Decompose H = [r1 r2 t] for a calibrated pinhole projection. The
    // destination handles have already been converted from galvo angles to
    // ray slopes, so the resulting axes and origin describe one 3D plane.
    const glm::mat3& h = planeToSlopeWarper.homography;
    glm::vec3 h1(h[0][0], h[0][1], h[0][2]);
    glm::vec3 h2(h[1][0], h[1][1], h[1][2]);
    glm::vec3 h3(h[2][0], h[2][1], h[2][2]);
    const float denominator = glm::length(h1) + glm::length(h2);
    if (denominator < kEpsilon) return;

    float scale = 2.0f / denominator;
    if (h3.z * scale < 0.0f) scale = -scale;
    glm::vec3 axisX = h1 * scale;
    glm::vec3 axisY = h2 * scale;
    glm::vec3 origin = h3 * scale;

    if (glm::length(axisX) < kEpsilon || glm::length(axisY) < kEpsilon
        || origin.z <= kEpsilon) {
        return;
    }

    const glm::vec3 normal = glm::normalize(glm::cross(axisX, axisY));
    const float normalDistance = glm::dot(normal, origin);
    if (!std::isfinite(normalDistance) || std::abs(normalDistance) < kEpsilon) return;

    // Absolute distance is indeterminate from projected corners alone. Use a
    // unit perpendicular distance; uniform scale leaves the scan angles intact.
    const float distanceScale = 1.0f / std::abs(normalDistance);
    planeAxisX = axisX * distanceScale;
    planeAxisY = axisY * distanceScale;
    planeOrigin = origin * distanceScale;
    planeMappingValid = true;

    if (autoFitX) {
        autoFitScaleX = calculateAutoFitScaleXForResetCorners();
    } else {
        autoFitScaleX = 1.0f;
    }
}

float ZoneTransformPlanar::calculateAutoFitScaleXForResetCorners() const {
    // The safety fit is a projector/zone calibration. Derive it from the
    // unwarped full-zone corners, so moving the user's four handles does not
    // change the amount of compensation.
    ZoneTransformPlanar reference;
    reference.srcRect = srcRect;
    reference.fovX = fovX;
    reference.fovY = fovY;
    reference.dstPoints = {{
        {0.0f, 0.0f},
        {srcRect.width, 0.0f},
        {0.0f, srcRect.height},
        {srcRect.width, srcRect.height}
    }};
    reference.rebuildPlaneMapping();

    const float maxAbsAngleX = reference.calculateMaxAbsAngleX();
    const float halfFovX = ofDegToRad(fovX) * 0.5f;
    if (maxAbsAngleX <= halfFovX || maxAbsAngleX <= kEpsilon) return 1.0f;
    return std::max(kEpsilon, halfFovX / maxAbsAngleX);
}

float ZoneTransformPlanar::calculateMaxAbsAngleX() const {
    const std::array<glm::vec3, 4> corners = {
        planeOrigin,
        planeOrigin + planeAxisX,
        planeOrigin + planeAxisX + planeAxisY,
        planeOrigin + planeAxisY
    };

    float maxRatio = 0.0f;
    auto considerPoint = [&maxRatio](const glm::vec3& p) {
        const float yzLength = std::sqrt(p.y * p.y + p.z * p.z);
        if (yzLength < kEpsilon) {
            maxRatio = std::numeric_limits<float>::infinity();
            return;
        }
        maxRatio = std::max(maxRatio, std::abs(p.x) / yzLength);
    };

    // The horizontal galvo angle is atan(x / sqrt(y^2 + z^2)). Along a
    // straight plane edge, the derivative of its absolute tangent has at
    // most one non-trivial root, so endpoints plus that root give the exact
    // maximum without sampling or iterative fitting.
    for (size_t edge = 0; edge < corners.size(); ++edge) {
        const glm::vec3 p0 = corners[edge];
        const glm::vec3 delta = corners[(edge + 1) % corners.size()] - p0;
        considerPoint(p0);
        considerPoint(p0 + delta);

        const float yz0Squared = p0.y * p0.y + p0.z * p0.z;
        const float yzDotDelta = p0.y * delta.y + p0.z * delta.z;
        const float deltaYzSquared = delta.y * delta.y + delta.z * delta.z;
        const float constant = delta.x * yz0Squared - p0.x * yzDotDelta;
        const float slope = delta.x * yzDotDelta - p0.x * deltaYzSquared;
        if (std::abs(slope) > kEpsilon) {
            const float t = -constant / slope;
            if (t > 0.0f && t < 1.0f) considerPoint(p0 + delta * t);
        }
    }

    // A stationary point in the interior would require the plane patch to
    // contain a ray on the laser's X axis. That cannot occur for a valid
    // forward-facing plane (whose points all have positive Z here).
    return std::atan(maxRatio);
}

glm::vec2 ZoneTransformPlanar::pointToScanPosition(const glm::vec3& point) const {
    if (!planeMappingValid || std::abs(point.z) < kEpsilon) return {};
    const float slopeX = point.x / point.z;
    const float slopeY = point.y / point.z;
    const float angleY = std::atan(slopeY);
    const float angleX = std::atan(slopeX * std::cos(angleY));
    const float normalizedX = 0.5f + autoFitScaleX * angleX / ofDegToRad(fovX);
    const float normalizedY = 0.5f + angleY / ofDegToRad(fovY);
    return {normalizedX * srcRect.width,
            normalizedY * srcRect.height};
}

Point ZoneTransformPlanar::getWarpedPoint(const Point& point) {
    if (!planeMappingValid) return point;
    const glm::vec2 uv = sourceToUnitPlane({point.x, point.y});
    const glm::vec3 planePoint = planeOrigin + planeAxisX * uv.x + planeAxisY * uv.y;
    const glm::vec2 scanPosition = pointToScanPosition(planePoint);
    Point result = point;
    result.x = scanPosition.x;
    result.y = scanPosition.y;
    return result;
}

ofPoint ZoneTransformPlanar::getWarpedPoint(const ofPoint& point) {
    if (!planeMappingValid) return point;
    const glm::vec2 uv = sourceToUnitPlane({point.x, point.y});
    const glm::vec3 planePoint = planeOrigin + planeAxisX * uv.x + planeAxisY * uv.y;
    const glm::vec2 scanPosition = pointToScanPosition(planePoint);
    return {scanPosition.x, scanPosition.y, point.z};
}

ofPoint ZoneTransformPlanar::getUnWarpedPoint(const ofPoint& point) {
    if (!planeMappingValid || autoFitScaleX < kEpsilon) return point;
    const float normalizedX = 2.0f * point.x / srcRect.width - 1.0f;
    const float normalizedY = 2.0f * point.y / srcRect.height - 1.0f;
    const float angleX = normalizedX * ofDegToRad(fovX) * 0.5f / autoFitScaleX;
    const float angleY = normalizedY * ofDegToRad(fovY) * 0.5f;
    const glm::vec2 slope = angleToPlaneSlope(angleX, angleY);
    const glm::vec3 uvh = planeToSlopeWarper.inverseHomography * glm::vec3(slope, 1.0f);
    if (std::abs(uvh.z) < kEpsilon) return point;
    const glm::vec2 source = unitPlaneToSource({uvh.x / uvh.z, uvh.y / uvh.z});
    return {source.x, source.y, point.z};
}

glm::vec2 ZoneTransformPlanar::getCentre() {
    const ofPoint centre = getWarpedPoint(srcRect.getCenter());
    return {centre.x, centre.y};
}

void ZoneTransformPlanar::getPerimeterPoints(vector<glm::vec2>& points) {
    points.assign({dstPoints[0], dstPoints[1], dstPoints[3], dstPoints[2]});
}

void ZoneTransformPlanar::serialize(ofJson& json) const {
    json["handles"] = ofJson::array();
    for (const auto& point : dstPoints) json["handles"].push_back({point.x, point.y});
    json["fovX"] = fovX;
    json["fovY"] = fovY;
}

bool ZoneTransformPlanar::deserialize(ofJson& json) {
    if (json.contains("fovX")) fovX = json["fovX"].get<float>();
    if (json.contains("fovY")) fovY = json["fovY"].get<float>();
    if (!json.contains("handles") || !json["handles"].is_array()
        || json["handles"].size() < dstPoints.size()) {
        rebuildPlaneMapping();
        return false;
    }

    for (size_t i = 0; i < dstPoints.size(); ++i) {
        if (!json["handles"][i].is_array() || json["handles"][i].size() < 2) return false;
        dstPoints[i] = {json["handles"][i][0].get<float>(),
                        json["handles"][i][1].get<float>()};
    }
    rebuildPlaneMapping();
    setDirty(true);
    return true;
}

}
