# R10 private release-candidate gate

Baseline: Afar R9 `464faec84b0afa92a0114ff7b0dc97d3ddba3027`, SkellCore `e972e49ef93e021a3993110a0a9603d9774e9def`. New pin: `30e8c759c1703834df64cc060fa7f09470032599` (Afar-specific detector draft PR #43). No other plugin pins or production branches changed. No approved artwork, control layout, parameter IDs, preset identities, or latency changed.

## Audio-preserving changes
- A conservative L1 kernel bound skips interpolation only when all current history samples prove every phase is below the ceiling. The full FIR detector, delay, gain envelope and ceiling are unchanged; exact A/B reference can disable the bound.
- Remove the duplicate clear at reverb-engine entry: inactive engines are already cleared by prepare/reset or after their last crossfade.
- Reset transport playing state in prepareToPlay; report a conservative 19 s finite tail for the longest factory scene at maximum size (continuous ambience remains intentional and is not a finite tail).
- New native state, legacy ambience migration, bus layout, variable block and PDC checks. New real-core heap-allocation and four-instance stress gate. Headless CI now uses the same cubic option as the candidate Windows build and compares the correct old/new SkellCore pins.

## Local evidence
- Final optimized synthetic A/B: 120/120 one-second stereo renders bit-identical, 20 scenes, 48/96/192 kHz, static and automated motion. Combined processing 12725.493 -> 6405.493 ms (49.66% lower); no new latency. Static improvements 60.38%, 60.51%, 59.83%; automation improvements 46.86%, 42.78%, 41.60%. Same local machine, release compiler, pinned real core. This is not a DAW CPU-meter measurement.
- Exact detector parity: 853136 channel samples across rate, quality, channel count, resets, ceiling changes and nonfinite inputs. Independent intersample regression passed, not BS.1770 certification.
- Private recordings: 8 clips labeled dry, 24 renders covering all 20 scenes, near/far/whisper settings, original and limiter-optimized revision exact, sample ceiling respected and final tail below -80 dBFS. No recordings committed. Not a perceptual listening assessment.
- Native JUCE processor contract: all 12 bus/rate combinations passed; legacy state, current state recall, variable blocks and quiet impulse PDC passed.
- Local release four-engine stress, 600 variable blocks per rate: zero counted C++ allocations and finite bounded output at all rates. 48/96 kHz zero measured deadline misses; 192 kHz 5/600 missed deadlines in final run, with P95 74.78% budget. Non-real-time cloud scheduling is not controlled. Sustained target-hardware multi-instance testing still necessary.
- The earlier R9 local UI timing was a Debug build, not a release CPU estimate. Do not compare those figures to this release benchmark.

## Remaining acceptance
Exact-commit Windows VST3, pluginval, sanitizer and native screenshot CI; physical FL Studio insert/remove, save/reopen, automation/PDC, idle silence and real playback/listening, sustained multi-instance CPU. Native OS popup interaction was previously blocked by X11 in the local environment. Acoustic/vocal model remains deliberately approximate; no new formant model or subjective claim of improved realism. Keep draft and private-preview status until acceptance.
