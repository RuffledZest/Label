# Third-party software

Every dependency Label uses, with its licence. Add a row whenever a dependency is added.

| Component | Used for | Licence | Source |
| --- | --- | --- | --- |
| JUCE 8 (8.0.13+, pinned to Tracktion's tested commit) | App framework, audio I/O, WebView | AGPLv3 | `external/JUCE` · https://github.com/juce-framework/JUCE |
| Tracktion Engine (`develop`) | DAW engine (wired in from M1) | GPLv3 | `external/tracktion_engine` · https://github.com/Tracktion/tracktion_engine |
| Microsoft WebView2 SDK 1.0.3485.44 | Headers + static loader for the Windows WebView (build-time) | BSD-3-Clause | NuGet `Microsoft.Web.WebView2` |
| React 19 / React DOM | UI | MIT | npm |
| Vite 8, @vitejs/plugin-react | UI build tooling (not shipped) | MIT | npm |
| TypeScript 7 | UI type checking (not shipped) | Apache-2.0 | npm |
