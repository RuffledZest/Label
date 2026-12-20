# Third-party software

Every dependency Label uses, with its licence. Add a row whenever a dependency is added.

| Component | Used for | Licence | Source |
| --- | --- | --- | --- |
| JUCE 8 (8.0.13, pinned to Tracktion's tested commit; submodule at 37c894f) | App framework, audio I/O, WebView | AGPLv3 | `external/JUCE` · https://github.com/juce-framework/JUCE · local patches in `patches/juce` (listed in `patches/README.md`) |
| Tracktion Engine (`develop`; submodule at 38d5a27) | DAW engine: edit model, playback, transport, undo | GPLv3 | `external/tracktion_engine` · https://github.com/Tracktion/tracktion_engine · local patches in `patches/tracktion_engine` (listed in `patches/README.md`) |
| ↳ choc | Utilities used inside Tracktion | ISC | bundled with Tracktion (`modules/3rd_party/choc`) |
| ↳ crill | Lock-free utilities used inside Tracktion | Boost 1.0 | bundled with Tracktion |
| ↳ expected | `tl::expected` used inside Tracktion | CC0 | bundled with Tracktion |
| ↳ libsamplerate | Sample-rate conversion inside Tracktion | BSD-2-Clause | bundled with Tracktion |
| ↳ magic_enum, rigtorp, doctest | Utilities / tests inside Tracktion; doctest also runs Label's own unit tests (`tests/CMakeLists.txt`, not shipped) | MIT | bundled with Tracktion (`modules/3rd_party`) |
| ↳ rpmalloc | Allocator inside Tracktion | Public domain / MIT | bundled with Tracktion |
| ↳ Signalsmith Stretch 1.3.2 | Time-stretch and pitch-shift (the Pitch Shift effect); pitch correction of recordings (`engine/daw/PitchRender.cpp` uses it directly) | MIT | bundled with Tracktion (`modules/tracktion_engine/3rd_party/signalsmith-stretch`), switched on by `TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH` |
| ↳ SoundTouch: BPMDetect, PeakFinder, FIFOSampleBuffer only | Tempo detection inside Tracktion (always compiled in) | LGPL-2.1-or-later | bundled with Tracktion (`modules/tracktion_engine/3rd_party/soundtouch`) |
| Steinberg VST3 SDK 3.8.0 | Hosting VST3 plugins; also builds the test-only plugins in `tests/fixtures` | MIT | bundled with JUCE (`juce_audio_processors_headless/format_types/VST3_SDK`) · "VST" is a Steinberg trademark; see its usage guidelines before using the logo |
| Steinberg ASIO SDK 2.3.4 (headers) | ASIO audio drivers on Windows (audio interfaces' low-latency drivers) | GPLv3 (Steinberg's dual licence, GPLv3 option; fits Label's AGPLv3) | bundled with JUCE (`juce_audio_devices/native/asio`, with its LICENSE.txt) · "ASIO" is a Steinberg trademark; see its usage guidelines before using the logo |
| WORLD (M. Morise; submodule at c794856) | Voice analysis and resynthesis in Label's UTAU resampler (pitch, spectral envelope, aperiodicity); Harvest also tracks a recording's pitch for Edit Pitch… (engine/daw/AudioPitch) | Modified BSD (3-clause) | `external/World` · https://github.com/mmorise/World |
| CMU Pronouncing Dictionary (commit 7479086) | English lyrics: word pronunciations for singing English with Japanese voicebanks | BSD-2-Clause style (Carnegie Mellon University) | `external/cmudict` (with its LICENSE) · https://github.com/cmusphinx/cmudict |
| LAME 3.100 (libmp3lame) | MP3 export: a shared library next to Label (libmp3lame.dll / .so.0 / .dylib), loaded at runtime by Tracktion, so users can replace it with their own build | LGPL-2.0-or-later | fetched at configure time from https://lame.sourceforge.io (release tarball, SHA-256 checked) by `cmake/lame`; its licence ships next to it as `LAME-COPYING.txt` |
| CLAP 1.2.10 (headers) | Hosting CLAP plugins (engine/clap); the test CLAP plugin (tests/fixtures/clap) | MIT | fetched at configure time from https://github.com/free-audio/clap (release tarball, SHA-256 checked) by `cmake/clap`; headers only, nothing of it is compiled into Label beyond its type definitions |
| clap-juce-extensions (main, 1a1f724), with clap-helpers (a380c97) and its own copy of CLAP (195b42a, the 1.2.10 release) | Builds the Label Vocal plugin (engine/plugin) as a CLAP plugin, which JUCE 8 can't do itself; only when configured with `LABEL_BUILD_PLUGIN=ON` | MIT (all three) | fetched at configure time from https://github.com/free-audio/clap-juce-extensions, https://github.com/free-audio/clap-helpers and https://github.com/free-audio/clap (commit tarballs, SHA-256 checked) by `cmake/clap-juce-extensions` |
| rapidyaml 0.16.0 (with c4core, fast_float, debugbreak) | Reading DiffSinger voices' YAML files (engine/vocal/diffsinger/Yaml) | MIT (c4core MIT, fast_float MIT, debugbreak BSD-2-Clause) | fetched at configure time from https://github.com/biojppm/rapidyaml (the single-header release, SHA-256 checked) by `cmake/rapidyaml`; its licences are inside the header |
| ONNX Runtime 1.32.0 (Microsoft's official build, for now) | Runs DiffSinger's models, inside the voice helper (LabelVoiceHost) only | MIT (its bundled components: ONNXRuntime-ThirdPartyNotices.txt) | fetched at configure time from nuget.org (`Microsoft.ML.OnnxRuntime`, SHA-256 checked) by `cmake/onnxruntime`; `onnxruntime.dll` / `.so.1` / `.dylib` ships next to the helper with `ONNXRuntime-LICENSE.txt` and `ONNXRuntime-ThirdPartyNotices.txt`. Its telemetry is switched off in the helper; on Windows it still writes four start-up events to Windows' event tracing (docs/plan-m6.md, step 1). Label can also be built against its own build of the same version from source with telemetry compiled out (`tools/onnx/build-onnxruntime-windows.ps1`, `-DLABEL_ORT_BUILD`), which ships the same `LICENSE` and `ThirdPartyNotices.txt` |
| JUCE MP3 reader (`JUCE_USE_MP3AUDIOFORMAT`) | Reading MP3s: the loudness report on MP3 exports, importing MP3s | part of JUCE (AGPLv3) | `external/JUCE` · MP3 patents expired in 2017 |
| Microsoft WebView2 SDK 1.0.3485.44 | Headers + static loader for the Windows WebView (build-time) | BSD-3-Clause | NuGet `Microsoft.Web.WebView2` |
| Microsoft Visual C++ Redistributable 14.44 (`vcruntime140*.dll`, `msvcp140*.dll` and the rest of `Microsoft.VC143.CRT`; `vc_redist.x64.exe`) | The C++ runtime Label, its helpers and ONNX Runtime need on Windows: the DLLs ship next to the programs (app-local); the installer runs `vc_redist.x64.exe` only for the Label Vocal plugin, when the PC lacks the runtime | Microsoft Software License Terms (redistributable code; Visual Studio's redist list) | Visual Studio 2022 Build Tools (`VC\Redist\MSVC`), copied by `tools/package/windows-installer.ps1` |
| Inno Setup 6.7 | Builds the Windows installer; the installer program itself is Inno Setup's | Inno Setup License (free, including commercial use) | https://jrsoftware.org/isinfo.php · `tools/package/windows/Label.iss` |
| React 19 / React DOM | UI | MIT | npm |
| Vite 8, @vitejs/plugin-react | UI build tooling (not shipped) | MIT | npm |
| TypeScript 7 | UI type checking (not shipped) | Apache-2.0 | npm |

Tracktion's optional SoundTouch time-stretcher (LGPL; the rest of SoundTouch), Ableton Link and REX
support are switched off.
