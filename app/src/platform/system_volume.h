// Device speaker volume (the Fn+S / Fn+D keys), via PipeWire's wpctl. Runs off the UI thread.
#pragma once

namespace platform::volume {

// Change the default sink's volume by `percent` (e.g. +5 / -5), capped at 100%.
// No-op where wpctl isn't available (the desktop simulator).
void step(int percent);
// True once after a step finishes, with the new volume in `percent`.
bool take_report(int& percent);

}  // namespace platform::volume
