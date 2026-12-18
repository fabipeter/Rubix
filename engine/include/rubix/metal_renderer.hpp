#pragma once

#include "rubix/datamodel.hpp"
#include "rubix/net.hpp"
#include <cstdint>
#include <vector>

#ifdef __OBJC__
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>
#endif

namespace rubix {

struct RenderBox {
    Vec3 position;
    Vec3 size;
    Vec3 rotation; // degrees
    Color3 color;
    float transparency = 0.0f;
    bool selected = false;
    bool emissive = false;
};

struct CameraState {
    Vec3 position{0.0f, 12.0f, 24.0f};
    float yaw = 0.0f;   // radians
    float pitch = -0.3f; // radians
    float fovDeg = 65.0f;

    Vec3 forward() const {
        return {
            -std::sin(yaw) * std::cos(pitch),
            std::sin(pitch),
            -std::cos(yaw) * std::cos(pitch)
        };
    }
    Vec3 right() const {
        return {std::cos(yaw), 0.0f, -std::sin(yaw)};
    }
};

// Build R6 blocky avatar boxes for rendering
void appendAvatarRenderBoxes(std::vector<RenderBox>& out,
                             const Vec3& pos,
                             float yawRad,
                             float animPhase,
                             const AvatarAppearance& av);

} // namespace rubix

#ifdef __OBJC__
@interface RubixMetalRenderer : NSObject
- (instancetype)initWithDevice:(id<MTLDevice>)device pixelFormat:(MTLPixelFormat)colorFormat depthFormat:(MTLPixelFormat)depthFormat;
- (void)renderBoxes:(const std::vector<rubix::RenderBox>&)boxes
             camera:(const rubix::CameraState&)camera
          clockTime:(float)clockTime
             inView:(MTKView*)view;
@end
#endif
