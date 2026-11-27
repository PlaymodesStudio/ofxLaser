#pragma once

#include "ofxLaserZoneTransformBase.h"
#include "ofxLaserWarper.h"
#include <array>

namespace ofxLaser {

// Maps points onto a calibrated flat plane using the laser's two-axis galvo
// model. The four destination handles describe the plane in scan space.
class ZoneTransformPlanar : public ZoneTransformBase {
public:
    ZoneTransformPlanar();

    bool update() override;
    void updateSrc(const ofRectangle& rect) override;

    void serialize(ofJson& json) const override;
    bool deserialize(ofJson& json) override;

    void setDstCorners(glm::vec2 topLeft,
                       glm::vec2 topRight,
                       glm::vec2 bottomLeft,
                       glm::vec2 bottomRight);
    void setDefault();
    void setFov(float xDegrees, float yDegrees);
    void setAutoFitX(bool enabled);
    bool getAutoFitX() const { return autoFitX; }
    float getFovX() const { return fovX; }
    float getFovY() const { return fovY; }

    void getPerimeterPoints(vector<glm::vec2>& points) override;
    Point getWarpedPoint(const Point& point) override;
    ofPoint getWarpedPoint(const ofPoint& point) override;
    ofPoint getUnWarpedPoint(const ofPoint& point) override;
    glm::vec2 getCentre() override;

private:
    void rebuildPlaneMapping();
    float calculateMaxAbsAngleX() const;
    float calculateAutoFitScaleXForResetCorners() const;
    glm::vec2 angleToPlaneSlope(float angleX, float angleY) const;
    glm::vec2 pointToScanPosition(const glm::vec3& point) const;
    glm::vec2 sourceToUnitPlane(const glm::vec2& point) const;
    glm::vec2 unitPlaneToSource(const glm::vec2& point) const;

    std::array<glm::vec2, 4> dstPoints{};
    Warper planeToSlopeWarper;
    glm::vec3 planeAxisX{1.0f, 0.0f, 0.0f};
    glm::vec3 planeAxisY{0.0f, 1.0f, 0.0f};
    glm::vec3 planeOrigin{0.0f, 0.0f, 1.0f};
    bool planeMappingValid = false;
    float fovX = 60.0f;
    float fovY = 60.0f;
    bool autoFitX = false;
    float autoFitScaleX = 1.0f;
};

}
