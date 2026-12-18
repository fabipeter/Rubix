# Rubix — 3D Game Platform (Original Roblox Architecture)

**Rubix** is a full-stack 3D game creation, multiplayer, and social platform

| Layer | Technology | Location |
|---|---|---|
| **3D Engine, DataModel & Physics** | C++20 (`librubix_engine.a`) | `engine/` |
| **Scripting Runtime** | C++20 Luau-compatible VM (`Workspace`, `Players`, `Instance.new`, `Vector3`, `Color3`, `Touched`, `task.wait`) | `engine/src/luau_vm.cpp` |
| **3D Renderer** | Objective-C++ & Apple **Metal** (R6 Avatars, dynamic lighting/day-night cycle) | `engine/render/metal_renderer.mm` |
| **Studio IDE** | Native macOS AppKit + Metal (`bin/rubix-studio`) | `studio/main.mm` |
| **Player Client** | Native macOS AppKit + Metal + UDP (`bin/rubix-player`) | `client/main.mm` |
| **Distributed Game Server (RCCService)** | C++20 Headless Authoritative Physics + Luau + UDP (`bin/rubix-server`) | `server/main.cpp` |
| **Platform Backend & Matchmaker** | C# / **ASP.NET Core (.NET 10)** | `platform/` |
| **Web Portal** | Discover, Avatar Editor, Marketplace (RBX), Social (Friends/Groups/Chat), Live Servers | `platform/wwwroot/index.html` |

## Build Everything

```bash
make all
make test
```

## Run the Platform

1. **Start the C# Platform Backend & Web Portal**:
   ```bash
   dotnet run --project platform/RubixPlatform.csproj
   ```
   Open `http://127.0.0.1:5000` in your browser to browse games, customize your R6 avatar, buy items with Rubix (RBX), join groups, and click **▶ Play Native** to auto-spawn a C++ `rubix-server` and launch `rubix-player`.

2. **Open Rubix Studio (Native Desktop IDE)**:
   ```bash
   ./bin/rubix-studio --open places/obby.rubix.json
   ```
   - Right-drag to orbit, `WASD` (+ `Q`/`E`) to fly, click any 3D part to inspect/edit, edit Luau scripts, click **▶ Play** for Play Solo, or click **Publish to Rubix** to upload directly to the platform backend.

3. **Run a Standalone Headless Game Server + Multiplayer Client**:
   ```bash
   ./bin/rubix-server --port 53640 --place places/crossroads.rubix.json
   ./bin/rubix-player --host 127.0.0.1 --port 53640 --user-id 1 --username Builderman
   ```
