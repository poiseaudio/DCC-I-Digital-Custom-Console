# Loudness window

The toolbar has one **Loudness Meter Off / On** button. It starts Off. Click it once to enable analysis and open the window; the button says On and fills blue, or gold in the Gold skin. Click it again to stop analysis and hide the window, including when the window is behind the console. Closing the window also returns the button to Off. Every re-enable starts a new measurement and brings the window forward while keeping its last position. The caption and tooltip are translated in all seven interface languages.

The native title bar moves the compact window. Clicking the main console relinquishes its front position; clicking the meter gives it focus again. Its native elevation is temporary, following the existing Automation Assignments window's focus handoff. Closing the main editor or selecting another channel closes its meter and stops analysis.

| Number | Meaning |
| --- | --- |
| LUFS-I | Gated integrated loudness since reset |
| LUFS-S | Three-second loudness |
| LUFS-M | 400 ms loudness |
| True peak max | Maximum reconstructed peak since reset, dBTP |
| LRA | Gated loudness range, LU; shown once enough history exists |
| RMS-M | 400 ms summed-channel RMS |
| Peak | Maximum actual sample peak, dBFS |
| Time | Measured playback duration |

The meter reads the selected DCC-I's output **after trim, balance and mute**. Put DCC-I on the master to measure the mix; it cannot read audio that does not pass through that instance. Reset clears accumulated loudness, peak and range history. Integrated history resets on playback start or a transport discontinuity when a host supplies transport information; integration pauses when that transport stops. Without host transport, Online integrates continuously. Momentary/short-term/peak analysis follows the audio callbacks that the host provides.

The engine is a C++ adaptation of Cockos' REAPER 7.86 JS loudness meter, including its K-weighting, 100 ms analysis steps, gated histograms, channel convention and 32-tap true-peak interpolation. Original source and full licence texts are in vendor/Cockos. It has bounded storage and no callback allocations, writes no audio samples, adds no latency, and performs no analysis when Offline. Online loudness/true-peak analysis necessarily uses CPU; it is separate from the much smaller CPU-bar timing overhead.
