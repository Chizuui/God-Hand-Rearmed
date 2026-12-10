// The screen-copies rung (the tech deck's claude/copies-map.md): the game's screen effects (runtime/ps2_native_screen.h
// NativeScreenOp: the depth of field, the motion blur, sepia / black and white, the glow) as passes of our own over the
// GS's targets: the picture (FBP 0x70), its depth (0xF8) and the last shown picture (0), everything else in scratch images
// the GS never sees. Plain SDL_GPU features only: a pass samples images and writes another.
#pragma once

#include <cstdint>
#include <string>

class GSDeviceVK;
struct Pcsx2GsScreenOp; // pcsx2gs_api.h

namespace pcsx2gs::screen
{
	void Prepare(GSDeviceVK* dev);                      // the device's start: its pipelines
	bool Ready();                                       // they are there: without them the game's own packets go to the GS
	bool Run(const Pcsx2GsScreenOp& op);                // GS thread, Vulkan, the GS's pending draw flushed
	void Movie(const Pcsx2GsScreenOp& op, const uint8_t* pixels, size_t size); // a part of a movie's frame; the last one draws it
	std::string Report();                               // render.txt's line
	// The swap's step 3 probe (strip-list.md: goes once part 2 has its sizes): the GS cache's targets and the output, at a vsync
	void NoteTargets();
	std::string TargetsReport();
	void ReleaseDevice(GSDeviceVK* dev, bool gpu_idle); // as native::ReleaseDevice
}
