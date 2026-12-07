# DCC-I 2.0.3 audio-processing measurements — 7 December 2026

The default empty stereo wrapper is very light in this local benchmark. At 96 kHz / 512 samples / 64-bit processing it takes 0.616 microseconds per callback, or 0.0116% of one core's audio-block budget. Turning the optional loudness meter online takes real processing time; the same stereo case rises to 0.756%. The meter starts offline.

These numbers measure audio processing only. They exclude hosted plugin DSP, editor drawing, DAW overhead, plugin discovery, device drivers and message/IPC timers. They are not total application CPU readings or measurements from the user's Mac/Windows computer.

| Configuration | Rate | Buffer | Precision | Channels | Own time / callback | One-core audio budget |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Default / unity trim | 48 kHz | 128 | 32-bit | 2 | 0.116 µs | 0.0044% |
| Default / unity trim | 48 kHz | 512 | 32-bit | 2 | 0.323 µs | 0.0030% |
| Default / unity trim | 96 kHz | 128 | 64-bit | 2 | 0.179 µs | 0.0134% |
| Default / unity trim | 96 kHz | 512 | 64-bit | 2 | 0.616 µs | 0.0116% |
| Default / unity trim | 96 kHz | 512 | 32-bit | 2 | 0.335 µs | 0.0063% |
| Trim at −6 dB | 96 kHz | 512 | 64-bit | 2 | 0.826 µs | 0.0155% |
| Loudness online | 48 kHz | 512 | 32-bit | 2 | 57.238 µs | 0.5366% |
| Loudness online | 96 kHz | 512 | 64-bit | 2 | 40.310 µs | 0.7558% |
| Pre-Space active | 96 kHz | 512 | 64-bit | 2 | 38.025 µs | 0.7130% |
| 9.1.6 default | 96 kHz | 512 | 64-bit | 16 | 4.887 µs | 0.0916% |
| 9.1.6 loudness online | 96 kHz | 512 | 64-bit | 16 | 331.622 µs | 6.2179% |

Pre-Space active enables its deesser and 100 Hz high-pass / 16 kHz low-pass filters at 12 dB/octave. Default cases retain normal input/output peak measurement and output controls; no hosted effects are loaded. The 16-channel cases show why an online multichannel loudness meter should not be described as free.

## Method

Linux x86_64, GCC 14.2, JUCE 9.0.2, Release optimization. The benchmark warms processing, alternates input-copy-only and copy-plus-callback batches over seven trials, then subtracts their median copy costs. Default batches contain 100,000 callbacks; Pre-Space uses 4,000, stereo loudness 2,500 and 16-channel loudness 700. Repeated deterministic multisine buffers avoid silence-only measurements. Batches, rather than individual calls, are timed to reduce clock-read overhead. This is a shared execution environment; scheduling and hardware affect results.

`one-core audio budget = own callback microseconds / (buffer samples / sample rate × 1,000,000) × 100`

Raw measured totals, copy baselines and differences are retained in Tests/WrapperCost-2.0.3-linux.csv. To reproduce on another platform, configure a Release build with DCCI_BUILD_TESTS=ON and DCCI_BUILD_BENCHMARKS=ON, build DCCIWrapperCost, then run that executable. Never use these values as fixed cross-machine pass/fail thresholds.

## CPU bar overhead is a separate measurement

The preceding per-insert timing comparison used 32 synthetic unity inserts at 48 kHz / 512 samples: disabled median 6.07877 µs, enabled 6.35678 µs. The difference was 0.278004 µs per callback, or 0.00261% of one audio-block budget. That number describes the timing feature's additional cost in that fixture, not all of DCC-I's processing. With no visible view requesting data, instance clocks are not read. CPU-METER.md describes sampling and limits.

The fader palette and Waves path recovery affect drawing/loading rather than the audio callback. Native DAW sessions, commercial effects, active GUI use and larger projects still require measurements on the destination computer.
