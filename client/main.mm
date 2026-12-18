#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include "rubix/datamodel.hpp"
#include "rubix/metal_renderer.hpp"
#include "rubix/net.hpp"
#include "rubix/serializer.hpp"

#include <cmath>
#include <set>
#include <string>
#include <vector>

using namespace rubix;

@interface PlayerViewport : MTKView
@property (nonatomic, copy) void (^onKeyChange)(uint16_t keyCode, BOOL down);
@property (nonatomic, copy) void (^onMouseDrag)(CGFloat dx, CGFloat dy);
@end

@implementation PlayerViewport {
    NSPoint _lastDrag;
    BOOL _rightDown;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent*)e { if (self.onKeyChange) self.onKeyChange(e.keyCode, YES); }
- (void)keyUp:(NSEvent*)e { if (self.onKeyChange) self.onKeyChange(e.keyCode, NO); }
- (void)mouseDown:(NSEvent*)e { (void)e; [self.window makeFirstResponder:self]; }
- (void)rightMouseDown:(NSEvent*)e { _rightDown = YES; _lastDrag = [self convertPoint:e.locationInWindow fromView:nil]; }
- (void)rightMouseDragged:(NSEvent*)e {
    if (!_rightDown) return;
    NSPoint pt = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.onMouseDrag) self.onMouseDrag(pt.x - _lastDrag.x, pt.y - _lastDrag.y);
    _lastDrag = pt;
}
- (void)rightMouseUp:(NSEvent*)e { (void)e; _rightDown = NO; }
@end

@interface RubixPlayerApp : NSObject <NSApplicationDelegate, MTKViewDelegate, NSTextFieldDelegate>
@end

@implementation RubixPlayerApp {
    NSWindow* _window;
    PlayerViewport* _viewport;
    RubixMetalRenderer* _renderer;
    NSTextView* _chatLog;
    NSTextField* _chatInput;
    NSTextField* _hudLabel;

    UdpSocket _sock;
    std::string _host;
    uint16_t _port;
    uint64_t _userId;
    std::string _username;
    AvatarAppearance _avatar;

    WorldSnapshotData _snapshot;
    CameraState _cam;
    std::set<uint16_t> _keys;
    bool _connected;
    uint64_t _frameCount;
}

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    _host = "127.0.0.1";
    _port = 53640;
    _userId = 1001;
    _username = "Builder";
    _connected = false;
    _frameCount = 0;

    NSArray<NSString*>* args = [[NSProcessInfo processInfo] arguments];
    for (NSUInteger i = 1; i + 1 < args.count; ++i) {
        NSString* a = args[i];
        if ([a isEqualToString:@"--host"]) _host = [args[++i] UTF8String];
        else if ([a isEqualToString:@"--port"]) _port = static_cast<uint16_t>([args[++i] intValue]);
        else if ([a isEqualToString:@"--user-id"]) _userId = static_cast<uint64_t>([args[++i] longLongValue]);
        else if ([a isEqualToString:@"--username"]) _username = [args[++i] UTF8String];
        else if ([a isEqualToString:@"--avatar"]) _avatar = PlaceSerializer::deserializeAvatarJson([args[++i] UTF8String]);
    }

    _sock.openClient();
    _sock.sendToHost(_host, _port, PacketType::JoinRequest, encodeJoinRequest(_userId, _username, _avatar));

    [self buildUI];
    [self appendChat:[NSString stringWithFormat:@"[System] Connecting to %s:%d as %s...", _host.c_str(), _port, _username.c_str()]];
}

- (void)buildUI {
    NSRect frame = NSMakeRect(120, 100, 1200, 760);
    _window = [[NSWindow alloc] initWithContentRect:frame
                                          styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    [_window setTitle:[NSString stringWithFormat:@"Rubix Player — %s (%s:%d)", _username.c_str(), _host.c_str(), _port]];
    [_window setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]];

    NSView* root = _window.contentView;
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    _viewport = [[PlayerViewport alloc] initWithFrame:NSMakeRect(0, 0, 1200, 760) device:dev];
    _viewport.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _viewport.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    _viewport.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
    _viewport.preferredFramesPerSecond = 60;
    _viewport.delegate = self;
    _renderer = [[RubixMetalRenderer alloc] initWithDevice:dev
                                               pixelFormat:_viewport.colorPixelFormat
                                               depthFormat:_viewport.depthStencilPixelFormat];

    __weak RubixPlayerApp* weakSelf = self;
    _viewport.onKeyChange = ^(uint16_t code, BOOL down) {
        RubixPlayerApp* s = weakSelf;
        if (!s) return;
        if (down) s->_keys.insert(code); else s->_keys.erase(code);
    };
    _viewport.onMouseDrag = ^(CGFloat dx, CGFloat dy) {
        RubixPlayerApp* s = weakSelf;
        if (!s) return;
        s->_cam.yaw -= static_cast<float>(dx) * 0.006f;
        s->_cam.pitch = std::clamp(s->_cam.pitch + static_cast<float>(dy) * 0.006f, -1.2f, 0.8f);
    };
    [root addSubview:_viewport];

    // HUD top bar
    _hudLabel = [NSTextField labelWithString:@"Players: 0 | WASD Move • Space Jump • Right-Drag Orbit"];
    _hudLabel.frame = NSMakeRect(14, 728, 600, 22);
    _hudLabel.autoresizingMask = NSViewMinYMargin | NSViewMaxXMargin;
    _hudLabel.textColor = [NSColor whiteColor];
    _hudLabel.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [root addSubview:_hudLabel];

    // Chat overlay (bottom-left)
    NSScrollView* chatScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(14, 44, 340, 140)];
    chatScroll.autoresizingMask = NSViewMaxXMargin | NSViewMaxYMargin;
    chatScroll.drawsBackground = NO;
    _chatLog = [[NSTextView alloc] initWithFrame:chatScroll.bounds];
    _chatLog.editable = NO;
    _chatLog.backgroundColor = [NSColor colorWithWhite:0.05 alpha:0.65];
    _chatLog.textColor = [NSColor whiteColor];
    chatScroll.documentView = _chatLog;
    [root addSubview:chatScroll];

    _chatInput = [[NSTextField alloc] initWithFrame:NSMakeRect(14, 14, 340, 24)];
    _chatInput.autoresizingMask = NSViewMaxXMargin | NSViewMaxYMargin;
    _chatInput.placeholderString = @"Press Enter to chat...";
    _chatInput.delegate = self;
    [root addSubview:_chatInput];

    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)appendChat:(NSString*)line {
    NSString* entry = [line stringByAppendingString:@"\n"];
    [_chatLog.textStorage appendAttributedString:[[NSAttributedString alloc] initWithString:entry
        attributes:@{NSForegroundColorAttributeName: [NSColor whiteColor],
                     NSFontAttributeName: [NSFont systemFontOfSize:12]}]];
    [_chatLog scrollToEndOfDocument:nil];
}

- (BOOL)control:(NSControl*)control textView:(NSTextView*)tv doCommandBySelector:(SEL)cmd {
    (void)control; (void)tv;
    if (cmd == @selector(insertNewline:)) {
        NSString* text = _chatInput.stringValue;
        if (text.length > 0) {
            _sock.sendToHost(_host, _port, PacketType::ChatMessage,
                encodeChat(_userId, _username, [text UTF8String]));
            _chatInput.stringValue = @"";
        }
        [_window makeFirstResponder:_viewport];
        return YES;
    }
    return NO;
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size { (void)view; (void)size; }

- (void)drawInMTKView:(MTKView*)view {
    ++_frameCount;

    // Poll UDP packets
    NetPacket pkt;
    while (_sock.recv(pkt)) {
        if (pkt.type == PacketType::JoinAccept) {
            _connected = true;
            [self appendChat:@"[System] Connected to Rubix Game Server!"];
        } else if (pkt.type == PacketType::WorldSnapshot) {
            decodeWorldSnapshot(pkt.payload, _snapshot);
        } else if (pkt.type == PacketType::ChatMessage) {
            uint64_t uid = 0; std::string uname, text;
            if (decodeChat(pkt.payload, uid, uname, text)) {
                [self appendChat:[NSString stringWithFormat:@"%s: %s", uname.c_str(), text.c_str()]];
            }
        }
    }

    if (!_connected && _frameCount % 60 == 0) {
        _sock.sendToHost(_host, _port, PacketType::JoinRequest, encodeJoinRequest(_userId, _username, _avatar));
    }

    // Send input at 30Hz
    if (_frameCount % 2 == 0) {
        PlayerInput in;
        in.moveZ = (_keys.count(13) ? 1.0f : 0.0f) - (_keys.count(1) ? 1.0f : 0.0f);
        in.moveX = (_keys.count(2) ? 1.0f : 0.0f) - (_keys.count(0) ? 1.0f : 0.0f);
        in.jump = _keys.count(49) > 0;
        in.cameraYaw = _cam.yaw;
        _sock.sendToHost(_host, _port, PacketType::PlayerInput, encodePlayerInput(_userId, in));
    }

    // Follow local player
    for (const auto& pl : _snapshot.players) {
        if (pl.userId == _userId) {
            Vec3 target = pl.position + Vec3{0, 2.5f, 0};
            _cam.position = target - _cam.forward() * 16.0f;
            break;
        }
    }

    _hudLabel.stringValue = [NSString stringWithFormat:@"Players: %zu | Tick: %llu | WASD Move • Space Jump • Right-Drag Orbit",
        _snapshot.players.size(), _snapshot.tick];

    std::vector<RenderBox> boxes;
    for (const auto& p : _snapshot.parts) {
        boxes.push_back({p.position, p.size, p.rotation, p.color, p.transparency, false, p.isKillBrick});
    }
    for (const auto& pl : _snapshot.players) {
        appendAvatarRenderBoxes(boxes, pl.position, pl.yaw, pl.animPhase, pl.avatar);
    }
    [_renderer renderBoxes:boxes camera:_cam clockTime:_snapshot.clockTime inView:view];
}

- (void)applicationWillTerminate:(NSNotification*)note {
    (void)note;
    _sock.sendToHost(_host, _port, PacketType::Leave, std::to_string(_userId));
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { (void)sender; return YES; }

@end

int main(int argc, const char* argv[]) {
    (void)argc; (void)argv;
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        RubixPlayerApp* delegate = [[RubixPlayerApp alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
