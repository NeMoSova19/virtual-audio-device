# Changelog

## Unreleased

- Documented the active WASAPI recorder and the status of the experimental service
  and WaveRT prototype.
- Added a standalone MSBuild entry point and Debug/Release CI for user-mode code.
- Bounded named-pipe client I/O and required message framing in IPC responses.
- Corrected WAV size checks and padding for RIFF data chunks.
- Documented the project's Apache-2.0 and third-party license boundaries.

## Development milestones

- Added continuous loopback recording with pause and resume, system playback
  controls, a live FFT spectrum, and automatic Windows default output selection.
- Prototyped the WaveRT render endpoint and local Windows service with versioned IPC.
  Driver signing and full endpoint validation are pending.
