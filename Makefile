CXX := clang++
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Iengine/include
OBJCXXFLAGS := $(CXXFLAGS) -fobjc-arc
FRAMEWORKS := -framework Cocoa -framework Metal -framework MetalKit -framework QuartzCore

ENGINE_SRCS := engine/src/datamodel.cpp engine/src/physics.cpp engine/src/serializer.cpp engine/src/luau_vm.cpp engine/src/net.cpp
ENGINE_OBJS := $(patsubst engine/src/%.cpp,build/%.o,$(ENGINE_SRCS))
RENDER_OBJ := build/metal_renderer.o

.PHONY: all engine server studio player platform test clean

all: engine server studio player platform

build:
	mkdir -p build bin

build/%.o: engine/src/%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(RENDER_OBJ): engine/render/metal_renderer.mm | build
	$(CXX) $(OBJCXXFLAGS) -c $< -o $@

engine: $(ENGINE_OBJS)
	ar rcs build/librubix_engine.a $(ENGINE_OBJS)

server: engine server/main.cpp
	$(CXX) $(CXXFLAGS) server/main.cpp build/librubix_engine.a -o bin/rubix-server

studio: engine $(RENDER_OBJ) studio/main.mm
	$(CXX) $(OBJCXXFLAGS) studio/main.mm $(RENDER_OBJ) build/librubix_engine.a $(FRAMEWORKS) -o bin/rubix-studio

player: engine $(RENDER_OBJ) client/main.mm
	$(CXX) $(OBJCXXFLAGS) client/main.mm $(RENDER_OBJ) build/librubix_engine.a $(FRAMEWORKS) -o bin/rubix-player

platform:
	DOTNET_CLI_HOME=/tmp dotnet build platform/RubixPlatform.csproj -c Release

test: engine tests/engine_tests.cpp
	$(CXX) $(CXXFLAGS) tests/engine_tests.cpp build/librubix_engine.a -o bin/rubix-tests
	./bin/rubix-tests

clean:
	rm -rf build bin platform/bin platform/obj
