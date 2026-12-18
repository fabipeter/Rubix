#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <MetalKit/MetalKit.h>

#include "rubix/datamodel.hpp"
#include "rubix/luau_vm.hpp"
#include "rubix/metal_renderer.hpp"
#include "rubix/physics.hpp"
#include "rubix/serializer.hpp"

#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace rubix;

@interface StudioViewport : MTKView
@property (nonatomic, copy) void (^onKeyChange)(uint16_t keyCode, BOOL down);
@property (nonatomic, copy) void (^onMouseDrag)(CGFloat dx, CGFloat dy, BOOL rightBtn);
@property (nonatomic, copy) void (^onLeftClick)(CGPoint pt, CGSize viewSize);
@end

@implementation StudioViewport {
    NSPoint _lastDrag;
    BOOL _rightDown;
}
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent*)e { if (self.onKeyChange) self.onKeyChange(e.keyCode, YES); }
- (void)keyUp:(NSEvent*)e { if (self.onKeyChange) self.onKeyChange(e.keyCode, NO); }
- (void)mouseDown:(NSEvent*)e {
    [self.window makeFirstResponder:self];
    NSPoint pt = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.onLeftClick) self.onLeftClick(pt, self.bounds.size);
}
- (void)rightMouseDown:(NSEvent*)e {
    _rightDown = YES;
    _lastDrag = [self convertPoint:e.locationInWindow fromView:nil];
}
- (void)rightMouseDragged:(NSEvent*)e {
    if (!_rightDown) return;
    NSPoint pt = [self convertPoint:e.locationInWindow fromView:nil];
    if (self.onMouseDrag) self.onMouseDrag(pt.x - _lastDrag.x, pt.y - _lastDrag.y, YES);
    _lastDrag = pt;
}
- (void)rightMouseUp:(NSEvent*)e { _rightDown = NO; }
@end

@interface RubixStudioApp : NSObject <NSApplicationDelegate, MTKViewDelegate, NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation RubixStudioApp {
    NSWindow* _window;
    StudioViewport* _viewport;
    RubixMetalRenderer* _renderer;

    NSTableView* _explorerTable;
    NSTextField* _nameField;
    NSTextField* _posX; NSTextField* _posY; NSTextField* _posZ;
    NSTextField* _sizeX; NSTextField* _sizeY; NSTextField* _sizeZ;
    NSTextField* _colR; NSTextField* _colG; NSTextField* _colB;
    NSButton* _anchoredBtn;
    NSButton* _collideBtn;
    NSTextView* _scriptEditor;
    NSTextView* _outputConsole;
    NSButton* _playBtn;
    NSTextField* _statusLabel;

    std::shared_ptr<DataModel> _dm;
    std::unique_ptr<PhysicsWorld> _physics;
    std::unique_ptr<LuauVM> _vm;
    std::vector<InstancePtr> _flatExplorer;
    InstancePtr _selected;
    std::string _editSnapshotJson;

    CameraState _cam;
    std::set<uint16_t> _keys;
    BOOL _isPlaying;
    std::string _currentPath;
}

- (void)applicationDidFinishLaunching:(NSNotification*)note {
    (void)note;
    _dm = std::make_shared<DataModel>();
    _dm->createDefaultBaseplate();
    _physics = std::make_unique<PhysicsWorld>(_dm);
    _vm = std::make_unique<LuauVM>(_dm);

    // Check CLI --open <place.rubix.json>
    NSArray<NSString*>* args = [[NSProcessInfo processInfo] arguments];
    for (NSUInteger i = 1; i + 1 < args.count; ++i) {
        if ([args[i] isEqualToString:@"--open"]) {
            _currentPath = [args[i + 1] UTF8String];
            PlaceSerializer::loadFromFile(_currentPath, *_dm);
        }
    }

    __weak RubixStudioApp* weakSelf = self;
    _vm->setLogCallback([weakSelf](LogLevel lvl, const std::string& msg) {
        dispatch_async(dispatch_get_main_queue(), ^{
            RubixStudioApp* s = weakSelf;
            if (!s) return;
            NSString* prefix = (lvl == LogLevel::Error) ? @"[ERROR] " : (lvl == LogLevel::Warn ? @"[WARN] " : @"[Luau] ");
            [s appendOutput:[prefix stringByAppendingString:[NSString stringWithUTF8String:msg.c_str()]]];
        });
    });

    [self buildUI];
    [self refreshExplorer];
    [self appendOutput:@"Rubix Studio ready. Right-drag viewport to orbit, WASD to move, click Play to test with Luau & physics."];
}

- (void)buildUI {
    NSRect frame = NSMakeRect(80, 80, 1400, 860);
    _window = [[NSWindow alloc] initWithContentRect:frame
                                          styleMask:(NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable)
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    [_window setTitle:@"Rubix Studio — Native Metal 3D & Luau IDE"];
    [_window setAppearance:[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua]];

    NSView* root = _window.contentView;

    // Top Toolbar (height 44)
    NSView* toolbar = [[NSView alloc] initWithFrame:NSMakeRect(0, 816, 1400, 44)];
    toolbar.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
    [root addSubview:toolbar];

    auto makeBtn = [&](NSString* title, CGFloat x, CGFloat w, SEL action) -> NSButton* {
        NSButton* b = [[NSButton alloc] initWithFrame:NSMakeRect(x, 8, w, 28)];
        b.title = title;
        b.bezelStyle = NSBezelStyleRounded;
        b.target = self;
        b.action = action;
        [toolbar addSubview:b];
        return b;
    };

    _playBtn = makeBtn(@"▶ Play", 12, 90, @selector(togglePlay:));
    makeBtn(@"+ Part", 112, 80, @selector(addPart:));
    makeBtn(@"+ Spawn", 198, 86, @selector(addSpawn:));
    makeBtn(@"+ KillBrick", 290, 96, @selector(addKillBrick:));
    makeBtn(@"+ Script", 392, 86, @selector(addScript:));
    makeBtn(@"Delete", 484, 72, @selector(deleteSelected:));
    makeBtn(@"Open", 580, 70, @selector(openPlace:));
    makeBtn(@"Save", 656, 70, @selector(savePlace:));
    makeBtn(@"Publish to Rubix", 732, 138, @selector(publishPlace:));

    _statusLabel = [NSTextField labelWithString:@"Edit Mode"];
    _statusLabel.frame = NSMakeRect(890, 13, 480, 20);
    _statusLabel.textColor = [NSColor secondaryLabelColor];
    [toolbar addSubview:_statusLabel];

    // Left Explorer (width 240)
    NSScrollView* expScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 160, 240, 656)];
    expScroll.autoresizingMask = NSViewHeightSizable | NSViewMaxXMargin;
    expScroll.hasVerticalScroller = YES;
    _explorerTable = [[NSTableView alloc] initWithFrame:expScroll.bounds];
    NSTableColumn* col = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    col.title = @"Explorer (DataModel)";
    col.width = 225;
    [_explorerTable addTableColumn:col];
    _explorerTable.dataSource = self;
    _explorerTable.delegate = self;
    expScroll.documentView = _explorerTable;
    [root addSubview:expScroll];

    // Center Metal 3D Viewport (x=240, w=820, y=160, h=656)
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    _viewport = [[StudioViewport alloc] initWithFrame:NSMakeRect(240, 160, 820, 656) device:dev];
    _viewport.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    _viewport.colorPixelFormat = MTLPixelFormatBGRA8Unorm;
    _viewport.depthStencilPixelFormat = MTLPixelFormatDepth32Float;
    _viewport.preferredFramesPerSecond = 60;
    _viewport.delegate = self;
    _renderer = [[RubixMetalRenderer alloc] initWithDevice:dev
                                               pixelFormat:_viewport.colorPixelFormat
                                               depthFormat:_viewport.depthStencilPixelFormat];
    __weak RubixStudioApp* weakSelf = self;
    _viewport.onKeyChange = ^(uint16_t code, BOOL down) {
        RubixStudioApp* s = weakSelf;
        if (!s) return;
        if (down) s->_keys.insert(code); else s->_keys.erase(code);
    };
    _viewport.onMouseDrag = ^(CGFloat dx, CGFloat dy, BOOL rightBtn) {
        RubixStudioApp* s = weakSelf;
        if (!s || !rightBtn) return;
        s->_cam.yaw -= static_cast<float>(dx) * 0.006f;
        s->_cam.pitch = std::clamp(s->_cam.pitch + static_cast<float>(dy) * 0.006f, -1.45f, 1.45f);
    };
    _viewport.onLeftClick = ^(CGPoint pt, CGSize sz) {
        RubixStudioApp* s = weakSelf;
        if (!s || s->_isPlaying) return;
        [s pickPartAtPoint:pt viewSize:sz];
    };
    [root addSubview:_viewport];

    // Right Properties + Luau Script Editor (x=1060, w=340, y=160, h=656)
    NSView* rightPane = [[NSView alloc] initWithFrame:NSMakeRect(1060, 160, 340, 656)];
    rightPane.autoresizingMask = NSViewHeightSizable | NSViewMinXMargin;
    [root addSubview:rightPane];

    auto addLabel = [&](NSString* t, CGFloat x, CGFloat y, CGFloat w) {
        NSTextField* l = [NSTextField labelWithString:t];
        l.frame = NSMakeRect(x, y, w, 18);
        l.font = [NSFont systemFontOfSize:11 weight:NSFontWeightMedium];
        [rightPane addSubview:l];
    };
    auto addField = [&](CGFloat x, CGFloat y, CGFloat w) -> NSTextField* {
        NSTextField* f = [[NSTextField alloc] initWithFrame:NSMakeRect(x, y, w, 22)];
        f.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
        [rightPane addSubview:f];
        return f;
    };

    addLabel(@"PROPERTIES INSPECTOR", 10, 632, 220);
    addLabel(@"Name", 10, 606, 50);
    _nameField = addField(70, 604, 255);

    addLabel(@"Pos X/Y/Z", 10, 576, 65);
    _posX = addField(75, 574, 78); _posY = addField(160, 574, 78); _posZ = addField(245, 574, 78);

    addLabel(@"Size X/Y/Z", 10, 546, 65);
    _sizeX = addField(75, 544, 78); _sizeY = addField(160, 544, 78); _sizeZ = addField(245, 544, 78);

    addLabel(@"Color RGB", 10, 516, 65);
    _colR = addField(75, 514, 78); _colG = addField(160, 514, 78); _colB = addField(245, 514, 78);

    _anchoredBtn = [NSButton checkboxWithTitle:@"Anchored" target:nil action:nil];
    _anchoredBtn.frame = NSMakeRect(10, 484, 100, 20);
    [rightPane addSubview:_anchoredBtn];

    _collideBtn = [NSButton checkboxWithTitle:@"CanCollide" target:nil action:nil];
    _collideBtn.frame = NSMakeRect(120, 484, 100, 20);
    [rightPane addSubview:_collideBtn];

    NSButton* applyBtn = [[NSButton alloc] initWithFrame:NSMakeRect(225, 480, 100, 26)];
    applyBtn.title = @"Apply";
    applyBtn.bezelStyle = NSBezelStyleRounded;
    applyBtn.target = self;
    applyBtn.action = @selector(applyProperties:);
    [rightPane addSubview:applyBtn];

    addLabel(@"LUAU SCRIPT EDITOR", 10, 452, 220);
    NSScrollView* scriptScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(10, 10, 320, 436)];
    scriptScroll.hasVerticalScroller = YES;
    _scriptEditor = [[NSTextView alloc] initWithFrame:scriptScroll.bounds];
    _scriptEditor.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
    _scriptEditor.automaticQuoteSubstitutionEnabled = NO;
    _scriptEditor.automaticDashSubstitutionEnabled = NO;
    scriptScroll.documentView = _scriptEditor;
    [rightPane addSubview:scriptScroll];

    // Bottom Output Console (h=160)
    NSScrollView* outScroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 1400, 160)];
    outScroll.autoresizingMask = NSViewWidthSizable | NSViewMaxYMargin;
    outScroll.hasVerticalScroller = YES;
    _outputConsole = [[NSTextView alloc] initWithFrame:outScroll.bounds];
    _outputConsole.editable = NO;
    _outputConsole.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    outScroll.documentView = _outputConsole;
    [root addSubview:outScroll];

    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)appendOutput:(NSString*)line {
    NSString* entry = [line stringByAppendingString:@"\n"];
    [_outputConsole.textStorage appendAttributedString:[[NSAttributedString alloc] initWithString:entry
        attributes:@{NSForegroundColorAttributeName: [NSColor textColor],
                     NSFontAttributeName: [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular]}]];
    [_outputConsole scrollToEndOfDocument:nil];
}

- (void)refreshExplorer {
    _flatExplorer.clear();
    _flatExplorer.push_back(_dm->workspace);
    for (const auto& c : _dm->workspace->children()) _flatExplorer.push_back(c);
    _flatExplorer.push_back(_dm->serverScriptService);
    for (const auto& c : _dm->serverScriptService->children()) _flatExplorer.push_back(c);
    _flatExplorer.push_back(_dm->lighting);
    [_explorerTable reloadData];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView*)tv { (void)tv; return static_cast<NSInteger>(_flatExplorer.size()); }

- (id)tableView:(NSTableView*)tv objectValueForTableColumn:(NSTableColumn*)col row:(NSInteger)row {
    (void)tv; (void)col;
    if (row < 0 || static_cast<size_t>(row) >= _flatExplorer.size()) return @"";
    auto& inst = _flatExplorer[row];
    bool isService = (inst == _dm->workspace || inst == _dm->serverScriptService || inst == _dm->lighting);
    std::string label = (isService ? "▾ " : "   • ") + inst->name() + " [" + inst->className() + "]";
    return [NSString stringWithUTF8String:label.c_str()];
}

- (void)tableViewSelectionDidChange:(NSNotification*)note {
    (void)note;
    NSInteger row = _explorerTable.selectedRow;
    if (row >= 0 && static_cast<size_t>(row) < _flatExplorer.size()) {
        _selected = _flatExplorer[row];
        [self loadSelectedIntoInspector];
    }
}

- (void)loadSelectedIntoInspector {
    if (!_selected) return;
    _nameField.stringValue = [NSString stringWithUTF8String:_selected->name().c_str()];
    if (auto p = std::dynamic_pointer_cast<Part>(_selected)) {
        _posX.stringValue = [NSString stringWithFormat:@"%.2f", p->position.x];
        _posY.stringValue = [NSString stringWithFormat:@"%.2f", p->position.y];
        _posZ.stringValue = [NSString stringWithFormat:@"%.2f", p->position.z];
        _sizeX.stringValue = [NSString stringWithFormat:@"%.2f", p->size.x];
        _sizeY.stringValue = [NSString stringWithFormat:@"%.2f", p->size.y];
        _sizeZ.stringValue = [NSString stringWithFormat:@"%.2f", p->size.z];
        _colR.stringValue = [NSString stringWithFormat:@"%d", p->color.r255()];
        _colG.stringValue = [NSString stringWithFormat:@"%d", p->color.g255()];
        _colB.stringValue = [NSString stringWithFormat:@"%d", p->color.b255()];
        _anchoredBtn.state = p->anchored ? NSControlStateValueOn : NSControlStateValueOff;
        _collideBtn.state = p->canCollide ? NSControlStateValueOn : NSControlStateValueOff;
    }
    if (auto sc = std::dynamic_pointer_cast<Script>(_selected)) {
        _scriptEditor.string = [NSString stringWithUTF8String:sc->source.c_str()];
    }
}

- (void)applyProperties:(id)sender {
    (void)sender;
    if (!_selected) return;
    _selected->setName([_nameField.stringValue UTF8String]);
    if (auto p = std::dynamic_pointer_cast<Part>(_selected)) {
        p->position = {_posX.floatValue, _posY.floatValue, _posZ.floatValue};
        p->size = {std::max(0.2f, _sizeX.floatValue), std::max(0.2f, _sizeY.floatValue), std::max(0.2f, _sizeZ.floatValue)};
        p->color = Color3::fromRGB(_colR.intValue, _colG.intValue, _colB.intValue);
        p->anchored = (_anchoredBtn.state == NSControlStateValueOn);
        p->canCollide = (_collideBtn.state == NSControlStateValueOn);
    }
    if (auto sc = std::dynamic_pointer_cast<Script>(_selected)) {
        sc->source = [_scriptEditor.string UTF8String];
    }
    [self refreshExplorer];
    [self appendOutput:@"Applied changes to selected instance."];
}

- (void)addPart:(id)sender {
    (void)sender;
    auto p = std::make_shared<Part>("Part");
    p->position = _cam.position + _cam.forward() * 14.0f;
    p->position.y = std::max(1.0f, p->position.y);
    p->color = Color3::fromRGB(70 + (std::rand() % 180), 70 + (std::rand() % 180), 70 + (std::rand() % 180));
    p->setParent(_dm->workspace);
    _selected = p;
    [self refreshExplorer];
    [self loadSelectedIntoInspector];
}

- (void)addSpawn:(id)sender {
    (void)sender;
    auto s = std::make_shared<SpawnLocation>("SpawnLocation");
    s->position = _cam.position + _cam.forward() * 12.0f;
    s->position.y = std::max(0.5f, s->position.y);
    s->setParent(_dm->workspace);
    _selected = s;
    [self refreshExplorer];
    [self loadSelectedIntoInspector];
}

- (void)addKillBrick:(id)sender {
    (void)sender;
    auto p = std::make_shared<Part>("KillBrick");
    p->position = _cam.position + _cam.forward() * 12.0f;
    p->position.y = std::max(1.0f, p->position.y);
    p->color = Color3::fromRGB(235, 45, 45);
    p->material = PartMaterial::Neon;
    p->isKillBrick = true;
    p->setParent(_dm->workspace);
    _selected = p;
    [self refreshExplorer];
    [self loadSelectedIntoInspector];
}

- (void)addScript:(id)sender {
    (void)sender;
    auto sc = std::make_shared<Script>("NewScript", "-- Luau Server Script\nprint(\"Hello from Rubix Studio!\")\n");
    sc->setParent(_dm->serverScriptService);
    _selected = sc;
    [self refreshExplorer];
    [self loadSelectedIntoInspector];
}

- (void)deleteSelected:(id)sender {
    (void)sender;
    if (!_selected || _selected == _dm->workspace || _selected == _dm->serverScriptService || _selected == _dm->lighting) return;
    _selected->destroy();
    _selected = nullptr;
    [self refreshExplorer];
}

- (void)togglePlay:(id)sender {
    (void)sender;
    if (!_isPlaying) {
        if (auto sc = std::dynamic_pointer_cast<Script>(_selected)) {
            sc->source = [_scriptEditor.string UTF8String];
        }
        _editSnapshotJson = PlaceSerializer::serializeToJson(*_dm);
        _isPlaying = YES;
        _playBtn.title = @"■ Stop";
        _statusLabel.stringValue = @"Play Solo — WASD + Space to move/jump, Right-Drag to orbit";
        auto pl = _dm->players->addPlayer(1, "StudioPlayer");
        _physics->respawnPlayer(pl);
        _vm->startAllScripts();
        [self appendOutput:@"▶ Play Solo started (Physics 60Hz + Luau VM active)."];
    } else {
        _vm->stopAll();
        _dm->players->removePlayer(1);
        PlaceSerializer::deserializeFromJson(_editSnapshotJson, *_dm);
        _isPlaying = NO;
        _playBtn.title = @"▶ Play";
        _statusLabel.stringValue = @"Edit Mode";
        [self refreshExplorer];
        [self appendOutput:@"■ Play Solo stopped (Workspace restored)."];
    }
}

- (void)openPlace:(id)sender {
    (void)sender;
    NSOpenPanel* panel = [NSOpenPanel openPanel];
    if ([panel runModal] == NSModalResponseOK && panel.URL) {
        _currentPath = [panel.URL.path UTF8String];
        std::string err;
        if (PlaceSerializer::loadFromFile(_currentPath, *_dm, &err)) {
            [self refreshExplorer];
            [self appendOutput:[NSString stringWithFormat:@"Loaded place: %@", panel.URL.path]];
        } else {
            [self appendOutput:[NSString stringWithFormat:@"Load failed: %s", err.c_str()]];
        }
    }
}

- (void)savePlace:(id)sender {
    (void)sender;
    NSSavePanel* panel = [NSSavePanel savePanel];
    panel.nameFieldStringValue = @"my_place.rubix.json";
    if ([panel runModal] == NSModalResponseOK && panel.URL) {
        _currentPath = [panel.URL.path UTF8String];
        if (PlaceSerializer::saveToFile(*_dm, _currentPath)) {
            [self appendOutput:[NSString stringWithFormat:@"Saved place: %@", panel.URL.path]];
        }
    }
}

- (void)publishPlace:(id)sender {
    (void)sender;
    std::string json = PlaceSerializer::serializeToJson(*_dm);
    NSURL* url = [NSURL URLWithString:@"http://localhost:5000/api/places/publish"];
    NSMutableURLRequest* req = [NSMutableURLRequest requestWithURL:url];
    req.HTTPMethod = @"POST";
    [req setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    req.HTTPBody = [NSData dataWithBytes:json.data() length:json.size()];

    __weak RubixStudioApp* weakSelf = self;
    [[[NSURLSession sharedSession] dataTaskWithRequest:req completionHandler:^(NSData* data, NSURLResponse* resp, NSError* err) {
        (void)resp;
        dispatch_async(dispatch_get_main_queue(), ^{
            RubixStudioApp* s = weakSelf;
            if (!s) return;
            if (err) {
                [s appendOutput:[NSString stringWithFormat:@"Publish failed (is platform backend running on :5000?): %@", err.localizedDescription]];
            } else {
                NSString* body = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : @"OK";
                [s appendOutput:[NSString stringWithFormat:@"Published to Rubix Platform: %@", body]];
            }
        });
    }] resume];
}

- (void)pickPartAtPoint:(CGPoint)pt viewSize:(CGSize)sz {
    float ndcX = (2.0f * static_cast<float>(pt.x) / static_cast<float>(sz.width)) - 1.0f;
    float ndcY = (2.0f * static_cast<float>(pt.y) / static_cast<float>(sz.height)) - 1.0f;
    float aspect = sz.height > 1 ? static_cast<float>(sz.width / sz.height) : 1.0f;
    float tanHalf = std::tan(_cam.fovDeg * 0.5f * 3.14159265f / 180.0f);
    Vec3 fwd = _cam.forward();
    Vec3 right = _cam.right();
    Vec3 up = right.cross(fwd).normalized();
    Vec3 rayDir = (fwd + right * (ndcX * aspect * tanHalf) + up * (ndcY * tanHalf)).normalized();

    auto hit = _dm->workspace->raycast(_cam.position, rayDir);
    if (hit) {
        _selected = hit;
        [self loadSelectedIntoInspector];
    }
}

- (void)mtkView:(MTKView*)view drawableSizeWillChange:(CGSize)size { (void)view; (void)size; }

- (void)drawInMTKView:(MTKView*)view {
    const float dt = 1.0f / 60.0f;
    // Key codes on macOS: W=13, S=1, A=0, D=2, Space=49, E=14, Q=12
    float moveZ = (_keys.count(13) ? 1.0f : 0.0f) - (_keys.count(1) ? 1.0f : 0.0f);
    float moveX = (_keys.count(2) ? 1.0f : 0.0f) - (_keys.count(0) ? 1.0f : 0.0f);
    bool jump = _keys.count(49) > 0;

    if (_isPlaying) {
        if (auto pl = _dm->players->getPlayerById(1)) {
            PlayerInput in{moveX, moveZ, jump, _cam.yaw};
            _physics->applyPlayerInput(pl, in, dt);
            _physics->step(dt);
            _vm->step(dt);
            Vec3 target = pl->position + Vec3{0, 2.5f, 0};
            _cam.position = target - _cam.forward() * 16.0f;
        }
    } else {
        float flySpeed = 28.0f * dt;
        _cam.position += _cam.forward() * (moveZ * flySpeed);
        _cam.position += _cam.right() * (moveX * flySpeed);
        if (_keys.count(14)) _cam.position.y += flySpeed;
        if (_keys.count(12)) _cam.position.y -= flySpeed;
    }

    std::vector<RenderBox> boxes;
    for (const auto& p : _dm->workspace->getParts()) {
        boxes.push_back({
            p->position, p->size, p->rotation, p->color, p->transparency,
            (_selected == p), (p->material == PartMaterial::Neon || p->isKillBrick)
        });
    }
    for (const auto& pl : _dm->players->getPlayers()) {
        appendAvatarRenderBoxes(boxes, pl->position, pl->yaw, pl->animPhase, pl->avatar);
    }

    [_renderer renderBoxes:boxes camera:_cam clockTime:_dm->lighting->clockTime inView:view];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender { (void)sender; return YES; }

@end

int main(int argc, const char* argv[]) {
    (void)argc; (void)argv;
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        RubixStudioApp* delegate = [[RubixStudioApp alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
