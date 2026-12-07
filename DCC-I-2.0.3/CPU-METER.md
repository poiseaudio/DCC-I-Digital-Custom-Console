# Per-insert CPU bars

One normal plugin is fixed at **2%**. For example, a 4% insert reads 2.0x normal. There is no adjustable baseline. This is processing-call wall time divided by the current audio block's duration, not whole-machine CPU usage or a guaranteed capacity count.

| Color | Smoothed block-time cost |
| --- | --- |
| Green | Below 1% |
| Green-yellow | 1% to below 3% |
| Yellow | 3% to below 7% |
| Orange | 7% to below 15% |
| Red | 15% and above |

The bar spans 0–15%, with a tick at the 2% reference. Its numeric value is not capped at the end of the bar. It uses about 0.5 seconds of smoothing; hovering gives current, smoothed and sampled-peak values. Bypassed, unavailable and stale instances are neutral.

Collection is requested by visible chain views. With no view requesting data, no instance timers run. After 24 warm-up blocks, one in eight blocks is timed at a varied position in each group, avoiding a fixed phase that could miss periodic FFT work. Measurement uses two clock reads around each native processBlock call. GUI refresh uses the existing five-times-per-second insert timer and stops when the insert is not showing. The measurement introduces no audio buffer, lookahead, allocation, message dispatch or additional audio processing pass. Timing has a small real cost; it cannot be literally free. Sampling can miss brief spikes, so the sampled peak is not an exhaustive maximum.

All linked mono/stereo processors belonging to one multichannel insert contribute to that insert's measured cost. GUI, copying/conversion, disk streaming performed elsewhere and separately scheduled worker CPU are not independently summed. The companion receives the original DAW instance's timing rather than reporting its editor-preview cost. A remote view request expires through the existing controller/watch lifecycle.

For measurements of DCC-I's own audio processing, optional loudness/Pre-Space cost and the separate bar-overhead comparison, see CPU-PERFORMANCE-2.0.3.md.

In the side-by-side Horizontal layout, a folded insert displays a vertical bar in its narrow title strip. Hovering retains the full numeric tooltip; expanded inserts and stacked Vertical layout keep the horizontal bar and caption. The fixed 2% reference and severity colors remain the same. This changes drawing only, without additional timing or audio processing.
