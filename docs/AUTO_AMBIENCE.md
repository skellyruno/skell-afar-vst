# Auto Ambience
New instances enable the new appended parameter `autoAmbience` (version hint 2). Old host states and user-preset XML without that parameter migrate to continuous mode. New saves remember the selected mode; existing IDs remain unchanged. The detail panel exposes AUTO AMBIENCE. MUTE AMB and bed trims still work independently.

The detector measures dry stereo peak and the voice/room signal before the generated ambience is added. It opens for input above -100 dBFS or a previously excited room above -80 dBFS, holds 1.25 s, and ramps up/down over approximately 30/350 ms. It reaches exact zero, uses the sample clock, and does not depend on DAW transport. The ambience PRNG continues running, and the gate affects neither the dry signal nor the actual reverb. An unstable reverb would remain audible with MUTE AMB and must be diagnosed separately, not masked by a master gate.

Added headless regression coverage for cold idle, 20 scenes, four sample rates, all three engine types represented, stereo activity, active ambience and post-input tail comparison. Old user preset/host-state migration and actual native editor/FL Studio verification remain required.
