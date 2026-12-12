# Modernize-2016-ROBLOX

A clean-room rewrite of the 2016-era Roblox engine and tooling in modern C++17, preserving the 2016
look and behaviour. One shared engine (`RobloxPlatform/`) serves three consumers: `RobloxStudio/`,
`RobloxPlayer/`, and the headless `RCCService/`. Renderer backends are switchable — **Vulkan
primary, OpenGL fallback** — and the UI layer is a painter-independent successor to the old SuiLib.

> **Status: early bring-up, rendering real places — playable-adjacent, not yet a game.** The Player loads a binary
  `.rbxl` place, presents sun-shaded instanced scenes (sky gradient + studs) through Vulkan, runs place scripts,
  spawns a block Character, and composites GDI CoreGui over the viewport. Studio (Win32/Qt4) is a full chrome shell:
  ribbon, docked Explorer/Properties/Output/Toolbox, Play mode, and a ScriptEditor IDE over a GL scene viewport.
  Still no physics depth, textures, script events, or Qt 6/x64 Studio; RCCService is still a skeleton main.

## Architecture

```
Modernize-2016-ROBLOX/      <- git root; root CMakeLists.txt = CLion superproject (presets canonical)
  CMakePresets.json         <- per-app + CLion superproject presets (coordination only); .run/ = CLion run configs
  cmake/  docs/architecture/  <- shared ROBLOX_* options; folder-architecture.md blueprint
  RobloxPlatform/           <- shared engine (add_subdirectory'd by each app)
    include/RobloxPlatform/ <- public headers: platform/ renderer/ assets/ scripting/ ui/ runtime/
    src/                    <- platform/(win32+generic) renderer/(vulkan|gl) assets/ scripting/(Luau) ui/(sui core, suiqt Qt4 + suiwin GDI painters) runtime/(DataModel, RbxlReader, Character)
  RobloxStudio/ RobloxPlayer/ RCCService/  <- app projects (own CMake root each; split by concern)
  third_party/glad/         <- vendored generated glad drop (+ PROVENANCE.md)
  tools/  content/          <- ShaderCompiler etc.; committed source assets
  build/                    <- per-app build trees (gitignored)
  2016 Roblox (AI Playground version)/  <- local-only playground; gitignored, never configured
```

Layering is one-directional: `Studio/Player/RCCService -> RobloxPlatform::Runtime -> {Assets,
Scripting, UI} -> {Renderer, PlatformOS, Core} -> system/third_party`. Renderer and PlatformOS never
depend on Runtime types, which is what makes the Vulkan/GL swap a backend-only change. Apps never
include each other's headers. The old `ROBLOX2016` tree is a read-only parity oracle and port source — production CMake must never reference it.

### Renderer selection (`ROBLOX_RENDERER`)

* `vulkan` — Vulkan only; configure **fails loud** if the Vulkan SDK is absent.
* `gl` — OpenGL only (vendored glad); fails loud if the glad drop is missing.
* `auto` (preset default) — compile what's available (Vulkan if SDK found, GL from vendored drop); runtime tries Vulkan first.

Use a fresh build tree per mode. Vulkan presents clears, a rotating cube, and instanced multi-part scenes
(sky-gradient + sun-glow pass, procedural studs on +Y faces, per-instance colour + normals, diffuse sun — sun
direction still a shader constant; production shader sync/staging pending), 2-frames-in-flight, resize recreate.
GL matches the Vulkan scene centre-for-centre (`89,0,0` both) and powers the Studio viewport; Player links Vulkan only.

### Sui UI successor

Old `Library/SuiLib` is re-homed as `RobloxPlatform::UI`: `Sui.h` frozen contract,
`SuiValue`/`SuiDocument` parser, `SuiLayout` layout solver, `SuiRuntime`/`SuiWidgets` widget runtime
— all painter-independent, C++17, stdlib only. The Qt painter (`src/ui/suiqt/SuiPainterQt`, successor
to `SuiPainterQt`) is **landed on Qt 4.8.5 (Win32/v142)** — Qt 6 provisioning failed on every route,
so the proven Qt4 painter was ported now and Qt 6 migration stays Planned (Otto design doc ready).
`.sui` documents are app-owned content (Studio's live in `RobloxStudio/content/sui/`), never compiled into the engine. The parallel Win32 GDI painter (`suiwin`) drives Player CoreGui; Studio docks Output/Explorer/Properties/Toolbox + ribbon + ScriptEditor over Sui/Qt.

## Prerequisites

* Windows x64, **Visual Studio 17 2022** with C++ tools (Player/RCC presets pin the VS17 x64
  generator; the Studio Win32 preset pins **VS 16 2019 Win32** for the Qt 4.8.5 x86 ABI), **CMake ≥ 3.24**.
* **Vulkan SDK** (headers/loader, and `dxc` under `%VULKAN_SDK%\Bin` for shader compilation) —
  required for `vulkan` mode; `auto` without it warns and builds GL-only.
* **glad**: vendored generated drop (`glad2 2.0.8`, GL core 4.3) in `third_party/glad/` — no download
  needed; provenance in `third_party/glad/PROVENANCE.md`.
* **Luau**: pinned by FetchContent (tag `0.750`, `d87dca357ec377579c12e68651356f7d08fbedfb`) into each build tree's `_deps/`.
  First configure needs network (or pre-seeded `_deps`); targets `Luau.VM` + `Luau.Compiler`.
* **Qt 4.8.5** (vendored old-tree, x86/v142): Studio Win32 only, via `ROBLOX_QT4_ROOT` — interim deviation, because
  Qt 6 provisioning failed on every route (see Blockers). A-plan: Qt 6 x64 migration (Planned). Player/RCC need no Qt.
* FMOD stays local-only/proprietary per the architecture doc (absent = stub); it is not needed by
  anything landed so far.

## Build

Per-app presets are canonical for CLI builds; CLion uses the root-superproject presets (`CLion: RobloxPlayer` +
`CLion: RCCService` VS2022 x64, `CLion: RobloxStudio` VS2019 Win32/Qt4) plus `.run/` configs. Configure per-app
(`ROBLOX_RENDERER=auto`, `ROBLOX_BUILD_TESTS=OFF`), then build under `build/`:

```powershell
cmake -S RobloxPlayer --preset robloxplayer-msvc-x64-debug
cmake -S RobloxStudio --preset robloxstudio-msvc-win32-debug   # Win32/VS2019: real shell (x64 preset = stub only)
cmake -S RCCService   --preset rccservice-msvc-x64-debug
# or configure all three:  powershell -File tools\Configure-All.ps1

cmake --build build\robloxplayer-msvc-x64-debug --config Debug
```

Renderer mode is a configure-time cache variable (fresh tree per mode):

```powershell
cmake -S RobloxPlayer --preset robloxplayer-msvc-x64-debug -DROBLOX_RENDERER=gl
cmake -S RobloxPlayer --preset robloxplayer-msvc-x64-debug -DROBLOX_RENDERER=vulkan
```

Outputs land in `build\<preset>\` (VS multi-config: `bin\Debug\`). Quote paths in scripts: the production path contains
spaces and `!`. Configuring from inside the playground folder is refused by design (`cmake/RobloxOptions.cmake` guard).

### Running the Player shell

`RobloxPlayer` renders now: args, content roots, hidden (or `--show`) window, `--localplace` loading, place
`Script`/`LocalScript` + `--luau` execution, Lighting sky, and a Vulkan loop (instanced scene > cube > clear)
with orbit + WASD fly, resize recreate, optional `--character` block character (gravity/jump/ground, Runtime),
and GDI CoreGui (health/hotbar/backpack) composited after present (default on). Test flags are Debug-only
(`ROBLOX_TEST_MODES`; Release: unknown, exit 2). Sources split `src/app` + `src/camera` + `src/place` + `src/gui`.

```powershell
RobloxPlayer.exe --selftest                                   # exactly 10 presented frames, exit 0
RobloxPlayer.exe --content content\shared --localplace place.rbxl --luau script.luau
RobloxPlayer.exe --help                                       # stdout, exit 0 (errors: usage to stderr, exit 2)
```

Flags: `--content <dir>` (repeatable; replaces defaults), `--localplace <file.rbxl>` (bad path logs + continues),
`--luau <file>` (after place load, `[lua]` prints), `--character` (spawn block character; `--character-test` headless
physics proof), `--coregui`/`--no-coregui` (GDI overlay, on by default), `--show` (normal only). Debug-only test flags
(`ROBLOX_TEST_MODES`): `--selftest`, `--orbit-test`, `--selftest-scripts`. Place scripts log
`[player] place-script <Name> ok|failed`, Lighting logs `[player] lighting sky=...`. Cube/scene `.spv` resolve via
`--content` roots (`shaders/cube_*.spv`, `shaders/scene_*.spv`); missing → scene → cube → clear fallback, logged.
Vulkan-unavailable exits 1 gracefully. The shell links Vulkan only — GL scene in Player: Planned.

### Running the Studio shell (Win32)

`RobloxStudio` (preset `robloxstudio-msvc-win32-debug`; `--show` maximized) opens `RobloxStudio (rewrite)`: ribbon
(7 tabs + FILE menu) over a doc-tab viewport running the GL scene (Lighting sky, orbit/WASD camera, selection
box), Play mode (`--play`: place scripts + stepped Character), docked Explorer (canonical services tree),
Properties (real per-class sets), Output (severity palette, hidden until VIEW toggle), Toolbox (offline),
command bar, and a ScriptEditor IDE tab per script. Backend GL scene; test flags Debug-only (`ROBLOX_TEST_MODES`).

## Roadmap / checklist

DONE means: landed in the production tree **and** proven by the cited playground harness (syntax check + linked
test-exe run), in the owning agent's memory file. Wave/claim tags are that traceability; see Blockers for shipped-vs-harness.

### Done

- [x] Production skeleton: tree, git layout, per-app CMake presets — all three presets configure (Wave
  0, Rowan #1).
- [x] Platform layer: `Window`/`Input`/`Time` headers, Win32 + generic impls, `void*` native handle
  (Wave 1, Nora #2; headless test 27/27).
- [x] `AssetResolver`: ordered roots, `resolve/exists/readBytes`, traversal fail-closed (Wave 1, Theo
  #4; 47/47).
- [x] Vulkan core: device + 64×64 offscreen clear/readback (Wave 1, Vera #3); Win32 surface + FIFO
  swapchain + presented clear with pre-present readback (Wave 2, Vera #10; `present=5/5`).
- [x] Vulkan offscreen cube: 256×256 color+D32 target, indexed draw from dxc-compiled HLSL→SPIR-V,
  readback proof (Wave 3, Vera #15; `VERA_CUBE … distinct=4 result=0`). **Offscreen only.**
- [x] Presented cube in the Player loop: swapchain-format colour+D32 pipeline, centre readback before
  present (Wave 4, Vera #20 `VERA_SCENE present=5/5 center=25,204,51,255`; shell wiring, Pia #21). Missing `.spv` → clear fallback.
- [x] DataModel contract (Rowan): `runtime/DataModel.h` — Instance/Workspace/Part subset (`Name`,
  `Size`, `Color`, `CFrame`) the renderer, place loader and bindings build on.
- [x] Binary `.rbxl` reader + place load: `loadPlaceRbxl` subset (INST/PROP String/Bool/Int/Float/Double/Color3/Vector3/CFrame/Enum/Ref,
  LZ4 decompress, unknown chunks skipped; Wave 3, Theo #23; `THEO_RBXL parts=2 … first=BasePlate|Part size=512,20,512`), wired to
  `--localplace` (Pia #25). BrickColor: all 208 entries → sRGB `Color3`, unknown id → grey (Wave 4, Theo #29; BasePlate id 199 → RGB 99,95,98).
- [x] Multi-part presented scene: per-part push constants (model T·R·S + viewProj + colour, 144 B),
  fixed camera eye(24,18,24) fov 60, cap 512 (Wave 5, Vera #22; `VERA_SCENE2 present=3/3
  center=255,0,0,255`); scene branch in the shell, scene > cube > clear (Pia #26). Shader sources under `content/shaders/source/` + `shaders.json` (Rex #18/#27).
- [x] GL skeleton + presented path: vendored glad, WGL 4.3-core context, clear+triangle+readback (Gus
  #8), and double-buffered `presentClearTriangle` + `SwapBuffers` with opt-in pre-swap readback (Wave
  2, Gus #35; `GUS_PRESENT present=5/5 center=255,0,0 corner=51,102,204 result=true`). **Playground harness only — not in the Player shell.** `ROBLOX_RENDERER=gl` configure probe passes.
- [x] Sui parser (`SuiValue`/`SuiDocument`, strict-JSON subset, `$vars`) — 124/124 (Wave 1, Sana #5).
- [x] Sui layout solver (explicit > anchor > weight, round-16 text-height fix) — 91/91 + 10/10 + parser
  integration (Wave 1, Mika #3).
- [x] Sui widget runtime/widgets (`SuiRuntime` incl. factory merge, `F12` `suiSignalName` closed) —
  42/42 on a labeled subset of the legacy 68-check suite (Wave 1/2, Wren #6).
- [x] Luau embed + bindings: `LuauVM`/`runString`/`runFile` + print sink, pinned `0.750` FetchContent
  in CMake (Ines waves 1–2; runFile 25 checks); `installGameBindings` — `game.Name`/`game.Workspace`,
  `Instance.new("Part")` owning userdata (`Name`/`Size`/`Color`/`Position`/`Parent`), unknown class/property Lua errors (wave 3, #24; 42/42, plus `/W4` C4702 cleanup #28).
- [x] Player shell: args, AssetResolver roots, timestamped logging, hidden-window pump (Wave 1, Pia
  #9); Vulkan present loop with `--selftest present=10/10` (Wave 3, Pia #14).
- [x] Script execution in the Player: `--luau <file>` after the place load (bare DataModel+Workspace
  scoped when no place, so `game` exists), `[lua]` prints to stderr, `luau ok/failed` logged, render
  loop continues either way (Wave 6, Pia #31).
- [x] Frame-sync fix + fast loop: 2-frames-in-flight per-slot sync (Vera wave 6, #32; no-readback
  present 30/30, no device-lost) and frame-0-only readback in the shell (Pia wave 7, #33) — forced every-frame readback lag (~150 ms/frame at 784×561) gone; scene selftest `loop avgMs≈8.8`.
- [x] Orbit camera + resize recreate: scene-branch orbit via shared Input handler, `--orbit-test`
  hidden proof (Pia wave 7, #33); explicit `recreateSwapchain(w,h)` + lazy pipeline rebuild (Vera wave
  7, #34; `VERA_RESIZE present=6/6`) wired into the shell Resize path (Pia wave 8, #36; `resize
  1024x768 recreated result=0`).
- [x] Place Script execution + Lighting sky (Wave 9, Pia #38): `Script`/`LocalScript` `Source` run at startup on one VM in
  document order (empty skipped), then `--luau` override; Lighting `BackgroundColor`/`Color` overrides clear sky in all branches.
- [x] WASD/QE fly camera (Wave 10, Pia #40): scene-branch `stepCamera` (30 studs/s, dt clamp 50 ms, orbit around moved target);
  `--orbit-test` synthetic W-fly eye/target proof. Inspection camera only — no collision/character physics yet.
- [x] Sun shading in scene shader (Wave 8, Vera #42): per-face normals (loc2), `color*(0.35+0.65*max(dot(N,sunDir),0))`, sun a
  shader constant; `VERA_LIGHT top=66 side=26`. Pipeline+fixtures landed — production `content/shaders/source` sync still owed.
- [x] Player file split (Wave 11, Pia #45): thin `main.cpp` + `src/app/PlayerApp`, `src/camera/PlayerCamera`, `src/place/PlaceSession`
  (behavior-identical; orbit eye byte-identical). Central CMake source list updated to match (Rowan, on disk).
- [x] Qt4 Sui painter (Jude #43): `SuiPainterQt` ported to `RobloxPlatform::UI` on vendored Qt 4.8.5 x86/v142 (19/19 offscreen
  PNG smoke). **Deviation:** Qt 6 provisioning failed all routes (`aqt` + mirror) — Qt4 is interim, Qt 6 migration Planned.
- [x] Studio shell + viewport (Jude #44): Win32 `QMainWindow` (`RobloxStudio (rewrite)`), `WA_NativeWindow` central + Nora child
  viewport, `--localplace` load + QTimer present. Backend ran **GL fallback** (SDK has no x86 `Lib32/vulkan-1.lib`).
- [x] Sui panels docked in Studio (Jude #46/#47): production `OutputPanel` + `ExplorerPanel` (+`PanelHost`, verbatim `.sui`) as
  `QDockWidget`s (bottom/right); `[studio]` lines mirror to Output, loaded Workspace feeds Explorer `setTree`.
- [x] CLion root superproject + presets (Rowan): root `CMakeLists.txt` (`RobloxEngine`, per-app presets stay canonical for
  CLI) + CLion superproject presets (Player/RCC VS2022 x64, Studio VS2019 Win32/Qt4) + `.run/` configs. Verified on disk.
- [x] Block Character in Runtime (Pia #49/#53/#54): R6-style 6-part noob character (gravity -50, jump +25 Space-when-grounded,
  ground = top of XZ-overlapping parts; `--character-test y=2.000 jumps=1`), moved Player→Runtime with Core logging seam closed.
- [x] Studio Play mode + viewport-off (Jude #55/#52): `--play` runs place scripts (one VM, `[studio] play-script ...`), spawns
  and steps the Runtime Character (WASD/Space routed to character), `play landed y=2.000`; `--viewport-off` black fallback.
- [x] Ribbon all-tabs + FILE menu + grammar (Otto #57/#76/#77/#79/#81): 7 tabs (FILE dropdown button, HOME/MODEL/TERRAIN/TEST/
  VIEW/PLUGINS), measured 120px strip/colors, big/small button grammar (HOME big=11 small=14), left-packed groups, QAT sans Play.
- [x] Old icon files verbatim + class sprite (Rex #72, lineage #58/#63/#70): 80 old PNGs copied SHA-identical to
  `RobloxStudio/resources/icons/` (84/86 ribbon names mapped, stats/network drawn fallback) + class-icon sprite `classIcon()`.
- [x] Explorer canonical/arrows/selection, measured (Sana #56/#77/#81): bare-Name labels, canonical services order (Workspace
  first, internals hidden), selection/filter/expand API, overlay down/right arrows + ref-sampled selection #6393D3.
- [x] Properties real Workspace set (Jude #50/#51 + Mika #65/#71/#78/#83): docked panel with object header, collapsible
  Data/Behavior sections (#D0D0D0), typed writeback; Workspace gets its real 12-row descriptor set (Part keeps generic set).
- [x] Output old palette (Theo #59/#64/#82): per-line severity with exact old colours (Info blue, Warning orange, Error red),
  `HH:MM:SS.mmm` timestamps, single dock header, cap/copyText/clear; pixel-exact vs old-tree output widget table.
- [x] Toolbox + command bar + Studio chrome (Wren #57, Ines #56, Jude #60/#69/#75): Toolbox left dock (offline v1, honest
  `not supported currently`), command bar with one-shot VM submit, doc tabs, services ensured on load, dock widths 300/280.
- [x] PanelHost input bridge (Wren #81): Qt mouse/key/wheel events translated to SuiEvent into panel trees (no moc). Proof:
  synthesized typing `brick` filters Toolbox end-to-end (`WREN_BRIDGE search=brick clicked=1 result=ok`).
- [x] GL scene parity + Studio GL viewport (Gus #84/#87 + Jude #86): GLSL scene renderer centre-identical to Vulkan
  (`GUS_SCENE center=89,0,0`), pre-swap hook proven presented; Studio viewport runs GL scene + cyan selection box.
- [x] Sky/studs/instanced renderer (Vera #85): measured-ref sky gradient + sun glow, procedural studs on +Y faces, 96B
  instanced attributes (`renderInstancesFrame`, scene refactored onto shared core); stale prod shaders → legacy fallback.
- [x] GDI painter + CoreGui in Player (Wren #88/#90 + Pia #89): `SuiPainterWin32` mirrors Qt painter semantics; Player
  CoreGui (health/hotbar/backpack, default on) paints via memory DC after Vulkan present (`healthPx=3200`). Risk: Blockers.
- [x] ScriptEditor full IDE (Jude #87): per-instance Consolas editor taking over the viewport tab — gutter, Luau highlighter,
  find/replace (Ctrl+F/H), static completion popup, Explorer select/double-click opens, Ctrl+S save back to `Source`.
- [x] Test modes Debug-gated in both apps (Pia #61 + Jude #62): Player `--selftest`/`--orbit-test`/`--selftest-scripts`/
  `--character-test` and Studio `--selftest`/`--chrome-test` compile only under `ROBLOX_TEST_MODES` (Debug); Release exit 2.
- [x] `tools/ShaderCompiler`: HLSL→SPIR-V via `dxc` (vs/ps/cs/lib `*_6_0`), exits 0/2/3 (Wave 3, Rex
  #15); standalone tools build + committed cube/scene sources (Rex #18/#27).
- [x] Headless regression runner + 2016 references (Tessa #80/#73): 23/23 PASS (exit 0 + proof line, incl. ribbon/chrome
  rows); reference captures archived in playground `references/reference-images/` (01-home..07-plugins), REVIEWs 3/10→6/10.

### Planned

- [ ] **Qt 6 x64 migration — the A-plan (Studio + SuiQt painter)** — Otto Qt4→Qt6 design doc ready; Qt 6 provisioning failed
  on every route, so Studio stays Win32/Qt 4.8.5 interim (x64 Studio preset builds the stub only).
- [ ] **Vulkan x86 loader for Studio** — no `Lib32/vulkan-1.lib` in SDK 1.4.341.1: Studio Vulkan scene branch stays gated off (GL scene runs; parity centre-identical where both proven).
- [ ] **Character/physics growth** — basic gravity/jump/ground landed; Humanoid health→CoreGui wiring (static-100 seam today),
  rotation/collision depth, and animation still owed. Orbit/WASD fly remain inspection cameras.
- [ ] **Script events/lifecycle + lighting depth** — scripts run once at startup (no events/resume/lifecycle); sun/ambient still
  shader constants, no textures/shadows/specular; production scene-shader sync + `.spv` staging owed (Rex).
- [ ] **GL scene path in the Player shell** — GL scene proven in harness + Studio viewport; Player links Vulkan only.
- [ ] **Ribbon/Toolbox depth** — ribbon tool actions + FILE menu are log-only seams (no IO), sim seam unwired; Toolbox offline.
- [ ] **`.rbxlx` XML places, RCCService, parity gates** — binary `.rbxl` subset only; RCC beyond skeleton `main` (§2.5); pixel
  parity vs the 2016 oracle still owed (runner checks exit + proof lines only).

### Community-sourced candidates (DevForum wave 1 — not yet queued)

From the wave‑1 DevForum scout (`research-devforum-wave1.md` in the playground; forum posts are
claims, not settled fact). All three: *adopt-behind-2016-look candidates*, gated on verifying the
2016 tree has the gap first, and behind the Studio/character ports above.

- [ ] **F5 — Enable dormant `StarterCharacterScripts`** (effort S). 2016-03-03: [Enable
  StarterCharacterScripts](https://devforum.roblox.com/t/enable-startercharacterscripts/23031)
- [ ] **F7 — Reflection enumeration gaps**: `.Changed` firing for non-Lua-scriptable properties, and no way to loop an
  instance's properties (effort M). [`.Changed` filtering](https://devforum.roblox.com/t/changed-should-not-fire-for-properties-that-arent-lua-scriptable/22031)
  · [property iteration](https://devforum.roblox.com/t/possibility-to-loop-through-properties-properly/55294)
- [ ] **F8 — Configuration children in the Properties panel** (effort M; needs the Studio-host owner's
  confirmation of 2016 panel fit). [Show Configuration Children in
  Properties](https://devforum.roblox.com/t/show-configuration-children-in-properties/56274)

## Blockers / honest status

* **Qt4 interim + Vulkan x86 (Studio backend).** Qt 6 provisioning failed on every route (`aqtinstall` XML parse + mirror) —
  Studio stays Win32/Qt 4.8.5 x86/v142 (x64 preset = stub); the A-plan is the Qt 6 x64 migration (Otto design ready). SDK
  1.4.341.1 has no x86 `Lib32/vulkan-1.lib`: Studio's Vulkan scene branch stays gated off and the GL scene runs instead
  (centre-identical to Vulkan, `89,0,0` both, where both proven).
* **Shipped exe vs playground harnesses.** Proofs are `cl /Zs` + linked playground exes (VS18 fallback where VS2022 tools
  absent), except Rowan central preset builds (Win32 Studio exe rebuilt at Tessa #74). Latest full runner: Tessa #80
  23/23 PASS. Waves through #90 (GL scene, sky/instancing, CoreGui, ScriptEditor) are playground-bat proofs against
  production TUs — next central rebuild + Tessa re-run owed before shipped claims.
* **Renderer/panel/CoreGui gaps.** Production `content/shaders/source/` still lacks the wave-9 sky/studs/instanced
  sources (Rex sync owed) — new pipeline falls back legacy flat centre-identical; shipped exe renders pre-sky until
  synced/staged. Ribbon actions/FILE menu are log-only; Toolbox offline. Player CoreGui composites GDI `BitBlt` after
  Vulkan present on one HWND — offscreen-proven only, visible flicker unproven, no input routing, static health.
  `--show`/maximized + shown-window resize remain headful proofs; central CMake snippets (UIWin target, moc list) owed.

## Repository layout rules (short version)

Full rules: `docs/architecture/folder-architecture.md`. Essentials: source content committed,
generated/staged content is build product; no vendored prebuilt binaries (glad is a generated
*source* drop with provenance; FMOD local-only); system SDKs or pinned FetchContent; playground
gitignored and never configured; apps never include each other.

<small>DONE items trace to playground agent memories/claims: Rowan #1 skeleton + CLion superproject/presets/`.run` · Nora #2 · Vera #3/#10/#15/#20/#22/#32/#34/#42/#85 · Theo #4/#23/#29/#59/#64/#82 · Sana #5/#56/#77/#81 · Mika #3/#65/#71/#78/#83 · Wren #6/#57/#81/#88/#90 · Gus #8/#35/#84/#87 · Jude #43/#44/#46/#47/#50/#51/#52/#55/#60/#62/#67/#69/#75/#78/#86/#87 · Ines #17/#24/#28 + #56 command bar · Pia #9/#14/#21/#25/#26/#31/#33/#36/#38/#40/#45/#49/#53/#54/#61/#89 · Rex #15/#18/#27/#58/#63/#70/#72 · Otto #57/#76/#77/#79/#81 · Tessa #16/#19/#30/#41/#80 runner + #73/#74 refs/reviews · Milo #7/#37/#48/#92. Claim numbers raced in parallel waves (orchestrator renumbers); memory-file text is authoritative over the number alone.</small>
