# astra_dsp — Native Aero DOOM Procedural Synth & 4-Bus Parallel DSP

Engine-level C++17 native ABI + Unity-style C# SDK (`Astra.Dsp`) powering:

- **16-Voice `BubbleGunSynth`**: 3-layer procedural Frutiger Aero transient/sub+Minnaert bloop/soda fizz synthesizer.
- **4-Bus `DoomParallelRig`**: Mick Gordon-style tube/fuzz + bitcrusher, sidechained 4-stage phaser, saturated tape + spring reverb, choked feedback bloom, smiley EQ, and glue compressor.
- **48-Band `ResonantToneFilterBank`**: Parallel high-Q semitone bandpass filter bank with hybrid clipping and peak spectrum telemetry.
- **Fused Pipeline & Offline Bake**: `astra_dsp_render_combined_block` and `astra_dsp_bake_shot_pcm16` for zero-GC audio blocks, WAV export, and `SoundCue` `DspSynth` nodes.
