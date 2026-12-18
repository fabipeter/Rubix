#import "rubix/metal_renderer.hpp"
#include <cmath>

namespace rubix {

void appendAvatarRenderBoxes(std::vector<RenderBox>& out,
                             const Vec3& pos,
                             float yawRad,
                             float animPhase,
                             const AvatarAppearance& av) {
    float yawDeg = yawRad * 180.0f / 3.14159265f;
    float swing = std::sin(animPhase) * 28.0f;
    float s = std::sin(yawRad);
    float c = std::cos(yawRad);
    auto localToWorld = [&](float lx, float ly, float lz) -> Vec3 {
        return {pos.x + lx * c + lz * s, pos.y + ly, pos.z - lx * s + lz * c};
    };

    // Torso
    out.push_back({localToWorld(0.0f, 0.2f, 0.0f), {2.0f, 2.0f, 1.0f}, {0, yawDeg, 0}, av.torsoColor});
    // Head
    out.push_back({localToWorld(0.0f, 1.8f, 0.0f), {1.25f, 1.25f, 1.25f}, {0, yawDeg, 0}, av.headColor});
    // Left & Right Arms
    out.push_back({localToWorld(-1.5f, 0.2f, 0.0f), {0.9f, 2.0f, 0.9f}, {swing, yawDeg, 0}, av.leftArmColor});
    out.push_back({localToWorld(1.5f, 0.2f, 0.0f), {0.9f, 2.0f, 0.9f}, {-swing, yawDeg, 0}, av.rightArmColor});
    // Left & Right Legs
    out.push_back({localToWorld(-0.52f, -1.75f, 0.0f), {0.95f, 2.0f, 0.95f}, {-swing, yawDeg, 0}, av.leftLegColor});
    out.push_back({localToWorld(0.52f, -1.75f, 0.0f), {0.95f, 2.0f, 0.95f}, {swing, yawDeg, 0}, av.rightLegColor});

    // Hats / Accessories
    if (av.hatType == "top_hat") {
        out.push_back({localToWorld(0.0f, 2.55f, 0.0f), {1.8f, 0.2f, 1.8f}, {0, yawDeg, 0}, av.hatColor});
        out.push_back({localToWorld(0.0f, 3.1f, 0.0f), {1.1f, 1.0f, 1.1f}, {0, yawDeg, 0}, av.hatColor});
    } else if (av.hatType == "crown") {
        out.push_back({localToWorld(0.0f, 2.65f, 0.0f), {1.35f, 0.55f, 1.35f}, {0, yawDeg, 0}, Color3::fromRGB(255, 210, 45), 0.0f, false, true});
    } else if (av.hatType == "visor") {
        out.push_back({localToWorld(0.0f, 2.15f, 0.72f), {1.35f, 0.35f, 0.45f}, {0, yawDeg, 0}, av.hatColor, 0.0f, false, true});
    } else if (av.hatType == "halo") {
        out.push_back({localToWorld(0.0f, 3.05f, 0.0f), {1.6f, 0.2f, 1.6f}, {0, yawDeg, 0}, Color3::fromRGB(255, 245, 130), 0.0f, false, true});
    }
}

} // namespace rubix

namespace {

struct Vertex {
    float pos[3];
    float normal[3];
};

struct Uniforms {
    float mvp[16];
    float model[16];
    float color[4];
    float lightDir[4];
    float flags[4]; // x=emissive, y=selected
};

static const char* kMetalShaderSrc = R"(
#include <metal_stdlib>
using namespace metal;

struct VertexIn {
    float3 pos [[attribute(0)]];
    float3 normal [[attribute(1)]];
};

struct Uniforms {
    float4x4 mvp;
    float4x4 model;
    float4 color;
    float4 lightDir;
    float4 flags;
};

struct VertexOut {
    float4 pos [[position]];
    float3 worldNormal;
};

vertex VertexOut vs_main(VertexIn in [[stage_in]], constant Uniforms& u [[buffer(1)]]) {
    VertexOut out;
    out.pos = u.mvp * float4(in.pos, 1.0);
    out.worldNormal = normalize((u.model * float4(in.normal, 0.0)).xyz);
    return out;
}

fragment float4 fs_main(VertexOut in [[stage_in]], constant Uniforms& u [[buffer(1)]]) {
    float3 n = normalize(in.worldNormal);
    float3 l = normalize(u.lightDir.xyz);
    float diff = max(dot(n, l), 0.0);
    float hemi = 0.35 + 0.15 * n.y;
    float3 base = u.color.rgb;
    float3 lit = (u.flags.x > 0.5) ? base * 1.25 : base * (hemi + diff * 0.75);
    if (u.flags.y > 0.5) {
        lit = mix(lit, float3(0.15, 0.75, 1.0), 0.35);
    }
    return float4(clamp(lit, 0.0, 1.0), u.color.a);
}
)";

static const Vertex kCubeVertices[36] = {
    // Front (+Z)
    {{-0.5f,-0.5f, 0.5f},{0,0,1}}, {{ 0.5f,-0.5f, 0.5f},{0,0,1}}, {{ 0.5f, 0.5f, 0.5f},{0,0,1}},
    {{-0.5f,-0.5f, 0.5f},{0,0,1}}, {{ 0.5f, 0.5f, 0.5f},{0,0,1}}, {{-0.5f, 0.5f, 0.5f},{0,0,1}},
    // Back (-Z)
    {{ 0.5f,-0.5f,-0.5f},{0,0,-1}}, {{-0.5f,-0.5f,-0.5f},{0,0,-1}}, {{-0.5f, 0.5f,-0.5f},{0,0,-1}},
    {{ 0.5f,-0.5f,-0.5f},{0,0,-1}}, {{-0.5f, 0.5f,-0.5f},{0,0,-1}}, {{ 0.5f, 0.5f,-0.5f},{0,0,-1}},
    // Left (-X)
    {{-0.5f,-0.5f,-0.5f},{-1,0,0}}, {{-0.5f,-0.5f, 0.5f},{-1,0,0}}, {{-0.5f, 0.5f, 0.5f},{-1,0,0}},
    {{-0.5f,-0.5f,-0.5f},{-1,0,0}}, {{-0.5f, 0.5f, 0.5f},{-1,0,0}}, {{-0.5f, 0.5f,-0.5f},{-1,0,0}},
    // Right (+X)
    {{ 0.5f,-0.5f, 0.5f},{1,0,0}}, {{ 0.5f,-0.5f,-0.5f},{1,0,0}}, {{ 0.5f, 0.5f,-0.5f},{1,0,0}},
    {{ 0.5f,-0.5f, 0.5f},{1,0,0}}, {{ 0.5f, 0.5f,-0.5f},{1,0,0}}, {{ 0.5f, 0.5f, 0.5f},{1,0,0}},
    // Top (+Y)
    {{-0.5f, 0.5f, 0.5f},{0,1,0}}, {{ 0.5f, 0.5f, 0.5f},{0,1,0}}, {{ 0.5f, 0.5f,-0.5f},{0,1,0}},
    {{-0.5f, 0.5f, 0.5f},{0,1,0}}, {{ 0.5f, 0.5f,-0.5f},{0,1,0}}, {{-0.5f, 0.5f,-0.5f},{0,1,0}},
    // Bottom (-Y)
    {{-0.5f,-0.5f,-0.5f},{0,-1,0}}, {{ 0.5f,-0.5f,-0.5f},{0,-1,0}}, {{ 0.5f,-0.5f, 0.5f},{0,-1,0}},
    {{-0.5f,-0.5f,-0.5f},{0,-1,0}}, {{ 0.5f,-0.5f, 0.5f},{0,-1,0}}, {{-0.5f,-0.5f, 0.5f},{0,-1,0}},
};

} // namespace

@implementation RubixMetalRenderer {
    id<MTLDevice> _device;
    id<MTLCommandQueue> _queue;
    id<MTLRenderPipelineState> _pipeline;
    id<MTLDepthStencilState> _depthState;
    id<MTLBuffer> _cubeVBO;
}

- (instancetype)initWithDevice:(id<MTLDevice>)device
                   pixelFormat:(MTLPixelFormat)colorFormat
                   depthFormat:(MTLPixelFormat)depthFormat {
    self = [super init];
    if (!self) return nil;
    _device = device;
    _queue = [device newCommandQueue];

    NSError* err = nil;
    id<MTLLibrary> lib = [device newLibraryWithSource:[NSString stringWithUTF8String:kMetalShaderSrc]
                                              options:nil
                                                error:&err];
    if (!lib) {
        NSLog(@"Metal shader compile error: %@", err);
        return nil;
    }

    MTLVertexDescriptor* vd = [[MTLVertexDescriptor alloc] init];
    vd.attributes[0].format = MTLVertexFormatFloat3;
    vd.attributes[0].offset = 0;
    vd.attributes[0].bufferIndex = 0;
    vd.attributes[1].format = MTLVertexFormatFloat3;
    vd.attributes[1].offset = sizeof(float) * 3;
    vd.attributes[1].bufferIndex = 0;
    vd.layouts[0].stride = sizeof(Vertex);

    MTLRenderPipelineDescriptor* pdesc = [[MTLRenderPipelineDescriptor alloc] init];
    pdesc.vertexFunction = [lib newFunctionWithName:@"vs_main"];
    pdesc.fragmentFunction = [lib newFunctionWithName:@"fs_main"];
    pdesc.vertexDescriptor = vd;
    pdesc.colorAttachments[0].pixelFormat = colorFormat;
    pdesc.colorAttachments[0].blendingEnabled = YES;
    pdesc.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    pdesc.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    pdesc.depthAttachmentPixelFormat = depthFormat;

    _pipeline = [device newRenderPipelineStateWithDescriptor:pdesc error:&err];
    if (!_pipeline) {
        NSLog(@"Metal pipeline error: %@", err);
        return nil;
    }

    MTLDepthStencilDescriptor* ddesc = [[MTLDepthStencilDescriptor alloc] init];
    ddesc.depthCompareFunction = MTLCompareFunctionLess;
    ddesc.depthWriteEnabled = YES;
    _depthState = [device newDepthStencilStateWithDescriptor:ddesc];

    _cubeVBO = [device newBufferWithBytes:kCubeVertices length:sizeof(kCubeVertices) options:MTLResourceStorageModeShared];
    return self;
}

- (void)renderBoxes:(const std::vector<rubix::RenderBox>&)boxes
             camera:(const rubix::CameraState&)camera
          clockTime:(float)clockTime
             inView:(MTKView*)view {
    MTLRenderPassDescriptor* rpd = view.currentRenderPassDescriptor;
    if (!rpd || !view.currentDrawable || !_pipeline) return;

    // Sky color from clockTime (0..24)
    float dayFactor = std::clamp(std::sin((clockTime - 6.0f) / 12.0f * 3.14159265f), 0.0f, 1.0f);
    double skyR = 0.08 + 0.36 * dayFactor;
    double skyG = 0.10 + 0.58 * dayFactor;
    double skyB = 0.18 + 0.76 * dayFactor;
    rpd.colorAttachments[0].clearColor = MTLClearColorMake(skyR, skyG, skyB, 1.0);

    id<MTLCommandBuffer> cmd = [_queue commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rpd];
    [enc setRenderPipelineState:_pipeline];
    [enc setDepthStencilState:_depthState];
    [enc setVertexBuffer:_cubeVBO offset:0 atIndex:0];

    CGSize sz = view.drawableSize;
    float aspect = sz.height > 1.0 ? static_cast<float>(sz.width / sz.height) : 1.0f;
    rubix::Mat4 proj = rubix::Mat4::perspective(camera.fovDeg * 3.14159265f / 180.0f, aspect, 0.2f, 600.0f);
    rubix::Vec3 fwd = camera.forward();
    rubix::Mat4 viewMat = rubix::Mat4::lookAt(camera.position, camera.position + fwd, {0.0f, 1.0f, 0.0f});
    rubix::Mat4 vp = proj * viewMat;

    float sunAngle = (clockTime - 6.0f) / 12.0f * 3.14159265f;
    rubix::Vec3 lightDir = rubix::Vec3{std::cos(sunAngle) * 0.6f, std::max(0.25f, std::sin(sunAngle)), 0.45f}.normalized();

    for (const auto& box : boxes) {
        if (box.transparency >= 0.99f) continue;
        float rx = box.rotation.x * 3.14159265f / 180.0f;
        float ry = box.rotation.y * 3.14159265f / 180.0f;
        float rz = box.rotation.z * 3.14159265f / 180.0f;
        rubix::Mat4 model = rubix::Mat4::translation(box.position)
                          * rubix::Mat4::rotationY(ry)
                          * rubix::Mat4::rotationX(rx)
                          * rubix::Mat4::rotationZ(rz)
                          * rubix::Mat4::scale(box.size);
        rubix::Mat4 mvp = vp * model;

        Uniforms u{};
        memcpy(u.mvp, mvp.m.data(), sizeof(u.mvp));
        memcpy(u.model, model.m.data(), sizeof(u.model));
        u.color[0] = box.color.r;
        u.color[1] = box.color.g;
        u.color[2] = box.color.b;
        u.color[3] = 1.0f - std::clamp(box.transparency, 0.0f, 1.0f);
        u.lightDir[0] = lightDir.x;
        u.lightDir[1] = lightDir.y;
        u.lightDir[2] = lightDir.z;
        u.lightDir[3] = 0.0f;
        u.flags[0] = box.emissive ? 1.0f : 0.0f;
        u.flags[1] = box.selected ? 1.0f : 0.0f;

        [enc setVertexBytes:&u length:sizeof(u) atIndex:1];
        [enc setFragmentBytes:&u length:sizeof(u) atIndex:1];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:36];
    }

    [enc endEncoding];
    [cmd presentDrawable:view.currentDrawable];
    [cmd commit];
}

@end
