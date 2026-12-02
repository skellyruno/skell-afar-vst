# Experimental cubic propagation

Actual integration in Afar DelayLine::tap, used for direct propagation and reflection delay reads. Shared SkellNative header pinned at b6850089758d56d37ed3469e4822588ffbca9d08, blob da44ccaad2b77c4a34a2a9c27e06e50a98b199f8. Causal, no extra latency, no allocations, integer delays exact, linear fallback under one sample. OFF by default, no parameter, preset, state or UI changes. Enable via -DSKELL_AFAR_CUBIC_PROPAGATION=ON. This improves interpolation, not localization or a physical microphone model.

Shared component passed GCC Release and ASan/UBSan at 44.1/48/96/192 kHz; moving 6 kHz sine at 48 kHz error power ratio .0120043 vs linear. Full Afar scene, CPU, listening, Windows and real-editor verification outstanding. Cubic can overshoot during transients, so validate headroom/limiter and scene transitions before enabling by default.

Headless validation: cmake -S . -B build-headless -DSKELL_AFAR_HEADLESS_ONLY=ON -DSKELL_AFAR_CUBIC_PROPAGATION=ON; cmake --build build-headless; ctest --test-dir build-headless --output-on-failure. Keep draft.

## Verification follow-up
The initial PR's default Windows build (run 46947121089) and UI workflow (46947121083) succeeded; they did not verify cubic processing. The new PR-scoped Windows configure enables cubic propagation for plugin and existing CTest scene/physics/stress targets, and labels the artifact experimental. Main/manual builds remain OFF. New run results pending.
