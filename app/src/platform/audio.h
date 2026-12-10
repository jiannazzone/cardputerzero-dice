// Synthesized sound effects (no audio files), mixed and played through miniaudio:
// PipeWire/PulseAudio or ALSA on the CardputerZero, CoreAudio in the Mac simulator.
#pragma once

namespace platform::audio {

enum class Sound { Tick, Rattle, Land, Nat20, Nat1 };

// Builds the sounds and opens the output. Returns false (and play() becomes a no-op) if there is
// no usable audio device.
bool init();
void shutdown();

// `delay_ms` schedules the sound slightly later, so several dice can click/land in a cascade.
// `rate` > 1 plays faster and higher (small dice), < 1 slower and lower (big dice).
void play(Sound s, float gain = 1.f, int delay_ms = 0, float rate = 1.f);
void set_muted(bool muted);
bool muted();

}  // namespace platform::audio
