# Cockos loudness meter source

Original: REAPER 7.86 Linux x86_64 release, `REAPER/InstallData/Effects/analysis/loudness_meter`.
Source archive: https://www.reaper.fm/files/7.x/reaper786_linux_x86_64.tar.xz
Copyright (C) 2021 and later Cockos Incorporated. Original notice: LGPL.

`Source/LoudnessMeter.h` is a C++ adaptation of this source's K-weighting, timing windows, gated loudness histograms, LRA percentiles and true-peak interpolation. It is supplied under LGPL-3.0-or-later, with the original source and complete licence texts here. The compact window is Poise Audio's UI. No REAPER binary or JSFX runtime is included.

Native mono is measured as mono. Channel weighting follows the original meter's channel convention. The meter does not write audio or add processing latency. Its 32-tap interpolation and 0.1-LU histogram resolution retain the original meter's numerical behavior; this adaptation is not represented as independently certified EBU hardware.
