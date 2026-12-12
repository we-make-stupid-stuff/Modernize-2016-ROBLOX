# ROBLOX2016 Production — Folder Architecture

Status: PLANNING DRAFT (documentation only; no tree created by this document)
Claim: old-tree `.coord/CLAIMS.md` CLAIM #134 (`arch-doc`)
Location of this draft: `!- Roblox Engine\2016 Roblox (AI Playground version)\folder-architecture.md`
Intended production home (promote verbatim at tree creation): `!- Roblox Engine\docs\architecture\folder-architecture.md`

This is a buildable blueprint: a new engineer/agent creates the production
tree from this document alone, in the order given in section 7, and stops at
the first buildable empty skeleton (section 8). Porting old code into the
new homes is a later wave per module; this document fixes *where* things
live, *how CMake consumes them*, and *how git treats them*.

## 0. Locked inputs (operator decisions, not proposals)

1. Production root is `C:\Users\root\Documents\-- Projects --\-- Stupid\!- Roblox Engine\`
   itself. All apps live **in** that directory.
2. `2016 Roblox (AI Playground version)\` inside the production root is the
   AI playground / debug twin. It is **excluded from production builds and
   packaging** (master prompt section 3). This draft file lives there.
3. Two apps plus a shared engine (master prompt section 4):
   `RobloxStudio\`, `RobloxPlayer\`, and shared engine `RobloxPlatform\`
   (renderer backend-switchable, Vulkan primary / OpenGL fallback, plus the
   OS platform layer).
4. Each app is its own CMake project at its folder root
   (`RobloxStudio\CMakeLists.txt`, `RobloxPlayer\CMakeLists.txt`).
5. Production is clean (master prompt section 3): no old vendored trees
   carried verbatim, no build litter, no playground code in shipped targets.
6. Preserve the 2016 look (master prompt section 6; old-tree decisions
   D6/D7 parity, D13 era rule, D17/D18 UI rules). Folder choices below must
   not force a visual/API change: e.g. the Sui UI successor is a library
   placement decision, not a redesign.
7. Old tree `ROBLOX2016\` is read-only reference. Nothing in this plan
   writes to it (except the coordination claim/mailbox appends that
   launched this draft). Old paths cited below are port *sources*, not
   build inputs — production CMake must never reference the old tree.

Observed on disk at draft time (for the tree-creator to reconcile):
production root contained exactly two empty subfolders:
`2016 Roblox (AI Playground version)\` and `2016 Roblox (Production DIR)\`.
The locked decision says production *is* the root, so the empty
`2016 Roblox (Production DIR)\` placeholder is redundant/confusing.
Recommendation: delete it at tree creation (empty, no content loss).
Flagged as Open Question Q1 in case the operator wants it kept as a marker.

Path hygiene note: the production path contains spaces and `!`. Every
script/tool step in the new tree must quote paths (old tree already has
evidence that space paths break flex/bison-era tooling). CMake handles
this natively; shell/batch helpers must use quoted `"%~dp0..."` forms.
Do not "fix" this by moving production — quoting discipline is the rule.

## 1. Principles

- **One engine, three consumers.** Studio, Player and RCCService never
  duplicate engine code and never include each other's headers. All shared
  code is in `RobloxPlatform\` (including the ported runtime, section 2.2).
- **Layering is one-directional:**
  `RobloxStudio / RobloxPlayer / RCCService -> RobloxPlatform::Runtime ->
  RobloxPlatform::{Assets,Scripting,UI} -> RobloxPlatform::{Renderer,PlatformOS,Core} -> third_party/system`.
  Renderer and PlatformOS must not depend on Runtime (no DataModel types
  below the Runtime line). This is what makes the Vulkan/GL swap a
  backend-only change.
- **Backend is a build-time choice, selection is run-time.**
  `ROBLOX_RENDERER` decides which backends are *compiled*; the
  `Automatic` mode then tries Vulkan first, GL second, at process start
  (section 3.3).
- **Source content is committed; generated/staged content is not.**
  Shader packs, converted CoreScript output, moc/uic output and staged
  `bin\` trees are build products (section 2.7).
- **No vendored prebuilt binaries** (except proprietary FMOD, local-only,
  section 2.6). Dependencies are system packages, CMake `FetchContent`
  pinned by tag/commit, or small generated/single-header drops with a
  provenance note.
- **Every new subsystem gets a home by the placement rules** in section 5
  before code is written, not after.

## 2. Full production tree

### 2.1 Production root

```
!- Roblox Engine\                          <- git repo root (section 4), NOT a CMake project
  .gitignore                               <- playground + build exclusions (section 4.2)
  .gitattributes                           <- lf for text sources, binary for assets/packs
  CMakePresets.json                        <- coordination only: one configure preset per app (3.1)
  README.md                                <- what this is, how to configure/build each app
  cmake\
    RobloxOptions.cmake                    <- shared ROBLOX_* cache options + validation (used by all 3 projects)
    RobloxPlatformConfig.cmake.in          <- install/export template for find_package(RobloxPlatform)
    RobloxWarnings.cmake                   <- shared warning levels (per-target, never global flags)
    RobloxStageContent.cmake               <- helpers: stage content dir -> exe dir (3.5)
  docs\
    architecture\folder-architecture.md    <- this document, promoted at tree creation
    build.md                               <- operator build commands (presets, dep prerequisites)
    porting-map.md                         <- old-tree -> new-tree file mapping as port waves land (6)
  RobloxPlatform\                          <- shared engine (2.2); CMake library project, no exe
  RobloxStudio\                            <- app 1 (2.3); own CMake project at its root
  RobloxPlayer\                            <- app 2 (2.4); own CMake project at its root
  RCCService\                              <- service (2.5); own CMake project at its root
  third_party\                             <- pinned/generated/local deps only (2.6); mostly NOT compiled here
  content\                                 <- committed source assets, shared + per-app (2.7)
  tools\                                   <- maintained build/test tools (2.8)
  build\                                   <- ALL build trees; created by CMake, wholly gitignored (2.9)
  2016 Roblox (AI Playground version)\     <- playground/debug twin; gitignored, never configured (4)
```

There is deliberately **no root `CMakeLists.txt`**. A root project would
have to `add_subdirectory` the playground's siblings and invites editing
the playground into the build. Coordination is `CMakePresets.json` plus
`tools\Configure-All.ps1` (section 3.1), neither of which is a build graph.

### 2.2 `RobloxPlatform\` — shared engine module breakdown

`RobloxPlatform\CMakeLists.txt` is a library-only project
(`project(RobloxPlatform)`), normally consumed by each app via
`add_subdirectory(../RobloxPlatform)` (section 3.2). Public headers live
under `include\RobloxPlatform\...`; everything in `src\` is private to
its target, backend headers included.

```
RobloxPlatform\
  CMakeLists.txt
  cmake\RobloxPlatformDeps.cmake           <- FetchContent/find_package pins live here once (2.6, 3.4)
  include\RobloxPlatform\
    Platform.h                             <- umbrella header (includes core+platform+renderer public API)
    Version.h.in                           <- configured to Version.h in binary dir (ROBLOX_VERSION)
    core\                                  <- PUBLIC: Math (Vec/Mat/Quat), String/Path utils, Log sink interface
    platform\                              <- PUBLIC: Window, Input, Filesystem, Threading, Timing interfaces
    renderer\                              <- PUBLIC: Device/Geometry/Texture/Shader/Framebuffer (backend-neutral,
    |                                         ported contract of old Rendering\GfxCore\include\GfxCore)
    assets\                                <- PUBLIC: ContentProvider interface, asset-folder resolution, pack reader
    scripting\                             <- PUBLIC: VM-host interface + bridge stubs (Luau concrete impl in Runtime)
    ui\                                    <- PUBLIC: Sui successor painter-independent API (2.2.6)
  src\
    core\                                  <- own math/string/log-impl; std:: replacements for old boost utils
    platform\
      win32\                               <- Win32 impl: window (HWND), RawInput/keyboard/mouse, gamepad (XInput),
      |                                     filesystem (Win32/Unicode paths), threading (std::thread wrappers),
      |                                     timing (QueryPerformanceCounter), crash handler seam
      generic\                             <- null/stub impls for tests and headless RCC fallback (no window)
    renderer\
      Device.cpp Geometry.cpp Texture.cpp Shader.cpp Framebuffer.cpp States.cpp Resource.cpp
      |                                     <- backend-neutral base (ported from old GfxCore root .cpp files)
      vulkan\                              <- Device/Geometry/Texture/Shader/Framebuffer/Context Vulkan,
      |                                     ReflectionVulkan (own SPIR-V reflection), DeferredDestroy;
      |                                     port of old Rendering\GfxCore\Vulkan\ (no D3D9/D3D11 ever again)
      gl\                                  <- Device/Geometry/Texture/Shader/Framebuffer/Context GL,
                                            port of old Rendering\GfxCore\GL\, glad loader (third_party\glad)
      shaders\                             <- shader SOURCE moved here? No -> content\shaders\source (2.7);
                                            this dir holds only the pack-loader runtime glue if needed
    assets\                                <- ContentProvider impl: exe-relative asset roots, .rbxl/.rbxm file
    |                                         access, HTTP via WinHTTP (system, replaces curl/libwww trees)
    scripting\                             <- VM-host interface impls + stubs: assert/continuation seams the
                                              Runtime bridge binds against; concrete Luau VM glue in runtime
    ui\
      sui\                                 <- SuiLib successor core: document/value parser, layout solver,
      |                                     widget runtime + factory (painter-independent, C++17, stdlib only)
      suiqt\                               <- Qt painter adapter ONLY (SuiPainterQt successor); linked by
                                            Studio exclusively, never by Player/RCC (3.4)
    runtime\                               <- ported engine runtime (2.2.1): DataModel, instance tree, physics,
                                              replication, scene-render CPU logic (old GfxRender), services
    tests\                                 <- ctest suites for Core/Platform/Renderer-interface/UI parser
```

Module notes:

1. **`runtime\` sub-targets** (directories mirror old `App\` areas so the
   porting map in `docs\porting-map.md` stays mechanical):
   `v8tree\ v8datamodel\ v8world\ v8kernel\ v8xml\ voxel\ voxel2\ solver\
   humanoid\ gui\ script\ util\ reflection\ security\ tool\` (old `App\`),
   `GfxRender\` (old `Rendering\GfxRender\` CPU scene logic — GPU tail is
   the Renderer target, not this), `GfxBase\`/`AppDraw\`/`RbxG3D\`/`g3d\`
   (old `Rendering\` support libs, kept as port sources), `Network\`
   (replication/clients/servers; transport dep per Open Question Q4),
   `ClientShared\`, `CSG\`, `Simulation\` equivalents. Each area becomes
   its own OBJECT/STATIC target only when a port wave needs the split
   (section 3.2 lists the target names); the *folders* exist from day one.
   Boundary rule: Runtime may include Platform public headers; Platform
   core/renderer/platform targets must never include Runtime headers.
2. **Renderer**: one backend-neutral public contract (`include\RobloxPlatform\renderer\`),
   two private implementations (`src\renderer\vulkan\`, `src\renderer\gl\`).
   D3D9/D3D11 backend folders from the old tree are **not** recreated
   (the old modernization already nuked D3D11; D3D9 survives only as the
   read-only parity oracle in the old tree). SPIR-V reflection stays
   own-code (precedent: old `ReflectionVulkan.cpp`, no vendored parser).
3. **OS platform layer** is Win32-first (the only production target in
   scope), with `generic\` null impls so tests/RCC-headless link without
   a window. No SDL2: windowing/input are Win32 messages + RawInput +
   XInput behind the `platform\` interface (section 2.6, SDL2 row).
4. **Core services — assets/content**: `ContentProvider` resolves, in
   order, explicit override env/flag, exe-relative `content\`, then
   build-tree staged `content\`. It owns pack-file reading (RBXS shader
   packs, asset packs) and place-file IO seams. It knows nothing about
   DataModel instances.
5. **Core services — scripting**: `include\...\scripting\` is the
   host-agnostic VM interface the old `App\script\` bridge was written
   against (load/yield/continuation seams, sandbox-thread storage).
   Concrete Luau binding code lives in `runtime\script\` (it needs
   Instance/reflection types); `src\scripting\` holds only interface
   glue + the minimal stubs test binaries link against. Luau itself is a
   third-party target (section 2.6), never copied into `runtime\`.
6. **UI module / SuiLib successor**: old `Library\SuiLib\` (Sui.h frozen
   contract, parser/layout/widget runtime, `SuiPainterQt` backend) moves
   to `RobloxPlatform\src\ui\sui\` (core, painter-independent) +
   `suiqt\` (Qt painter adapter). The frozen `Sui.h` *contract* carries
   over as the public header `include\RobloxPlatform\ui\Sui.h` — this is
   the one deliberate "carry the interface, re-home the implementation"
   case, because Studio hosts and the old `.sui` documents already bind
   to it. `.sui` *documents* are content, not code (section 2.3).

### 2.3 `RobloxStudio\` — app project (own CMake root)

```
RobloxStudio\
  CMakeLists.txt                           <- project(RobloxStudio); add_subdirectory(../RobloxPlatform)
  cmake\StudioDeps.cmake                   <- Qt6 find_package, WebView2 SDK locate (this app only)
  include\RobloxStudio\                    <- editor-only public headers (hosts, docks, verbs)
  src\                                     <- ported old RobloxStudio\ editor sources (main, view/host,
  |                                         ribbon/explorer/properties/toolbox/output/dialog hosts,
  |                                         script editor, debugger client, plugin host)
  resources\
    RobloxStudio.qrc\ .ui\                 <- Qt resources/forms still legitimately Qt-owned (dialogs not yet Sui),
    |                                         OR migrated .sui where the Sui wave landed
    images\ fonts\                         <- Studio-owned icons/graphics (content rules in 2.7)
  content\
    sui\                                   <- .sui DOCUMENTS live here in source form:
      explorer.sui properties.sui ribbon.sui output.sui toolbox.sui toolbox_catalog.json
      dialogs\*.sui                        <- per-dialog documents (insertservice, about, find, ...)
    plugins\                               <- built-in plugin content (old BuiltInPlugins/StudioPlugins successors)
    AppSettings.xml                        <- Studio settings defaults
  tests\
```

Rules: `.sui` files are **data owned by Studio**, staged next to the exe
by CMake (`RobloxStudio\content\sui\` -> `<exe dir>\content\sui\`), never
embedded in the Platform library and never compiled in. Qt is linked
only here (plus `RobloxPlatform::UIQt`, which exists solely for Studio).
The old stub-WebKit/WebView2 facade (old `Library\Qt\stub-webkit\`) is
re-homed as `RobloxStudio\src\web\` (a `WebViewPlaceholder` widget +
optional WebView2 backend behind the Sui widget contract) — it is Studio
code, not a platform library. No `.vcxproj`, no committed `moc_*.cpp` /
`ui_*.h` / `qrc_*.cpp` (all generated into the binary dir by AUTOMOC/
AUTOUIC/AUTORCC).

### 2.4 `RobloxPlayer\` — app project (own CMake root)

```
RobloxPlayer\
  CMakeLists.txt                           <- project(RobloxPlayer); exe name RobloxPlayer (not Beta/WindowsClient)
  include\RobloxPlayer\
  src\                                     <- ported old WindowsClient\ (Application, Document, View/RenderJob,
  |                                         main, input, teleporter/join seams) + ClientBase\ player-side bits
  resources\                               <- RobloxPlayer.ico/.rc, cursors (old WindowsClient\InvisibleCursor.cur etc.)
  content\
    AppSettings.xml                        <- Player settings defaults
  tests\
```

Rules: Player links **no Qt** and **no UIQt** (enforced simply: its
CMakeLists never links them; a configure-time assert in
`RobloxOptions.cmake` keeps it that way if someone adds
`ROBLOX_PLATFORM_UI_QT` to a Player preset). The rename
WindowsClient -> RobloxPlayer is a folder/target rename only; command
line flags (`--localplace`, `--gfxmode`, `--screenshot-after-frames`)
keep their old spellings for probe compatibility.

### 2.5 `RCCService\` — service project (own CMake root, sibling in production)

```
RCCService\
  CMakeLists.txt                           <- project(RCCService); headless exe (no window, DummyWindow successor)
  include\RCCService\
  src\
    server\                                <- ported old RCCService\ (service loop, SOAP/config seams to be
    |                                         replaced per notes below)
    thumbnail\                             <- ThumbnailGenerator port (old RCCService\ThumbnailGenerator.cpp +
                                              App\include\RCC\ seam): offscreen render via Renderer
                                              (GL/Vulkan dummy-surface path), env selector RBX_THUMB_GFXMODE
  content\gameserver.txt\ AppSettings.xml  <- RCC templates/defaults
  arbiter\README.md                       <- placeholder ONLY (see below)
  tests\
```

RCC is accounted for as a first-class third project because master
prompt section 4 requires it, even though its port wave lands after
Studio/Player skeletons. Two old pieces are **not** recreated as C++
CMake targets in v1 and must not vanish silently:

- `Roblox.RccServiceArbiter\` / `RCCServiceArbiter.*` (old .NET-side
  arbiter): `arbiter\README.md` records its existence, old location, and
  the decision gate (recreate as separate non-CMake project, or drop).
  Open Question Q3.
- gSOAP-generated service glue (old `RCCService\gSOAP\`): do not carry
  the generator output; the port wave either uses a maintained SOAP/HTTP
  stack via FetchContent or reduces the RCC surface to the localhost
  asset/thumbnail functions actually probed. Decision recorded in
  `docs\porting-map.md` when that wave starts.

RCC links Runtime + Renderer + `platform\generic` (headless). It never
links Studio/Player/UIQt.

### 2.6 `third_party\` policy — what is vendored, fetched, system, or retired

`third_party\` in the source tree is intentionally near-empty. It holds
only: (a) generated/vendored micro-drops with a `PROVENANCE.md`,
(b) `fmod\local\` (gitignored, operator-supplied), (c) this policy's
companion `third_party\README.md`. Everything else is fetched into the
*build* tree (`<build>\_deps\` via FetchContent) or found on the system.
Replacement rule: **old vendored trees are not copied** — modern
replacements or own code, per row.

| Dependency | Old-tree source (reference only) | Production policy | CMake target / find |
|---|---|---|---|
| Vulkan loader + headers | `C:\VulkanSDK\...\Lib\vulkan-1.lib` (env-probed) | **System SDK, required for Vulkan builds.** Never vendored (version churn). Loader DLL staged from SDK/System32 at packaging. | `find_package(Vulkan REQUIRED)` when `ROBLOX_RENDERER` needs Vulkan; fail loud if absent (no silent GL downgrade in `vulkan` mode) |
| DXC / glslangValidator / SPIRV-Tools | Vulkan SDK `Bin\` (dxc 1.9 probed) | **Build-time tools only**, resolved `%VULKAN_SDK%\Bin` first. Not linked, not vendored. `tools\ShaderCompiler\` drives them (2.8). | `find_program` in `RobloxPlatformDeps.cmake`; custom commands generate packs into binary dir |
| GL loader | old `Rendering\GfxCore\glew\` + Mesa | **Vendored generated drop**: pinned `glad` (gl.h core 3.3+) `glad.c/.h` under `third_party\glad\` + `PROVENANCE.md` (generator version, profile, date). Tiny, no build system; regenerating is a deliberate commit. | `RobloxPlatform::RendererGL` compiles `third_party\glad\glad.c` |
| Luau | old `App\Luau\` vendored snapshot 0.749 + `App\Lua-5.1.4\` | **FetchContent pinned** upstream tag/commit in `RobloxPlatformDeps.cmake` (`GIT_TAG` full hash, `FETCHCONTENT_UPDATES_DISCONNECTED ON`). Lua 5.1 tree retired entirely (VM swap already proven in old tree). Offline fallback: operator may pre-seed `_deps` — documented, not vendored into git. | `Luau::VM/Common/Ast/Bytecode/Compiler` via upstream; consumed by Runtime scripting glue |
| FreeType | old vendored Library tree | **FetchContent pinned** (freetype2 release tag). Used only by the dynamic typesetter path; bitmap typesetter stays the production default (parity precedent). | `Freetype::Freetype` alias; visibility limited to the typesetter TU |
| FMOD | old `Library\` SDK + `fmod\win32\` stub | **Proprietary, local-only.** Operator SDK in `third_party\fmod\local\` (gitignored; `README.md` + `.gitkeep` committed telling where to put it). If absent: `RobloxPlatformDeps` defines the stub target (silent/null backend — the old tree's proven fallback). Never committed, never FetchContent (license forbids). | imported/SDK target when present, else `RobloxPlatform::FmodStub` with identical interface |
| zlib | old `Library\zlib\` | **FetchContent pinned** (madler zlib release tag). Place/asset compression seam only. | `ZLIB::ZLIB` |
| lz4 | old `App\lz4\` | **FetchContent pinned** if/when Runtime voxel/place code needs it; otherwise absent. | `lz4::lz4` |
| pugixml | (old XML in App\v8xml / expat-era) | **FetchContent pinned** candidate for XML place/serializer IO; decision at Runtime port wave, recorded in porting map. | `pugixml::pugixml` |
| Qt | old `Library\Qt\` Qt 4.8.5 vendored + QTitanRibbon | **System Qt 6, Studio only, never vendored.** `find_package(Qt6 ...)`. QTitan is **not** carried (prebuilt .libs, ribbon reimplemented as Sui ribbon document + Studio host). WebKit/xulrunner retired; web panels = Studio `src\web\` (WebView2 SDK located locally like FMOD if used, else blank placeholder — old stub precedent). | `Qt6::Widgets` etc. on Studio target + `RobloxPlatform::UIQt` only |
| Boost | old `Library\boost\` + `boostlibs\` | **Retired. No boost in production.** Replacements: `std::thread/filesystem/optional/variant/smart_ptr`, `std::chrono`, own small utils in `RobloxPlatform::Core`. Escape hatch: a single header-only boost module may be FetchContent-pinned later only with a written justification in `third_party\README.md`. | — |
| SDL2 | old `Library\SDL2\` (CONTRIB_PATH) | **Retired for v1.** Win32 platform layer owns window/input (section 2.2.3). Revisit only if a non-Windows target is ever scoped (out of scope here). | — |
| TBB | old `TBB_4_1\` | **Retired.** `std::thread` + own scheduler in Runtime/task glue. | — |
| RakNet | old `Network\raknet\` | **Decision gate (Open Q4).** Placeholder row: either maintained RakNet successor or ENet via FetchContent pinned. No transport headers enter `third_party\` until the Network port wave records the choice in the porting map. | TBD by port wave |
| curl / cpp-netlib / w3c-libwww | old `Library\curl\` etc. | **Retired.** HTTP/assets via WinHTTP (system) in `assets\`. | — |
| Mesa / DSBaseClasses / DXSDK (`Library\SDK\`) | old `Library\Mesa\`, `DSBaseClasses\`, `SDK\` | **Retired.** GL via system ICD + glad; D3D helpers unnecessary without D3D backends. | — |
| VMProtect / cabsdk | old `Library\VMProtect\`, `cabsdk\` | **Local-only packaging step**, not in repo/build graph (operator machine tool, like FMOD local). | — |
| OpenVR / LibOVR | old `Rendering\OpenVR\`, `LibOVR\` | **Retired** (VR=null baseline precedent in old tree). | — |

Provenance rule: every directory under `third_party\` that contains
committed files carries `PROVENANCE.md` (upstream name, version/tag,
URL, license, date added, why vendored instead of fetched). No
`PROVENANCE.md`, no commit.

### 2.7 `content\` — source assets (upgraded/new, not carried verbatim)

```
content\
  shared\                                  <- engine-shared shipped assets (all 3 consumers stage from here)
    fonts\ sky\ textures\ particles\ music\ sounds\
  studio\                                  <- Studio-only: images\, fonts\ (Studio fonts subset)
  player\                                  <- Player-only staging extras (usually empty README)
  rcc\                                     <- RCC templates (mirrors RCCService\content defaults if they diverge)
  scripts\
    CoreScripts\                           <- Luau CoreScripts SOURCE (.lua). Generated .inl/binary are
    |                                         build products (tools\CoreScriptConverter, 2.8), never committed
    BuiltInPlugins\                        <- plugin script sources (Studio stages; see 2.3 content\plugins)
  shaders\
    source\                                <- upgraded HLSL shader sources (135-module set lineage)
    shaders.json                           <- module manifest (committed; packs are NOT)
  sui\                                     <- SHARED .sui documents only if a document is used by >1 app.
                                              Studio-owned documents stay in RobloxStudio\content\sui\ (2.3);
                                              this folder starts empty with README explaining the split rule
```

Rules:

- **Source vs staged.** Everything above is *source*. CMake
  `RobloxStageContent.cmake` copies the needed subsets into
  `<exe dir>\content\...` per app (Studio: shared+studio+scripts+sui+
  shaders; Player: shared+player+scripts+shaders; RCC: rcc+shared
  minimal). Generated packs land in the staged tree:
  `shaders_spv.pack` (Vulkan), `shaders_glsl3.pack` (GL) — built by
  custom commands from `content\shaders\source\`, never committed.
  Legacy packs (`d3d9/d3d11/glsles*`) are not generated in production.
- **Not carried verbatim.** Old `content\`, `PlatformContent\`,
  `BuiltInPlugins\` trees are port *references*. Assets enter production
  content only as upgraded/re-sourced files with a row in
  `docs\asset-manifest.csv` (`path,origin,license/notes,upgraded?`).
  Bulk-copying the old tree is explicitly out of bounds (master section
  3 "clean"); the manifest is what makes an import auditable.
- Fonts: ship only fonts the apps actually embed/stage; FreeType is a
  build dep (2.6), font *files* are content with provenance rows.
- `.sui` placement rule (restated): Studio documents in
  `RobloxStudio\content\sui\`; a document moves to `content\sui\` only
  when a second app genuinely consumes the same document. The Sui
  *engine* is `RobloxPlatform::UI` (2.2.6); documents are never in the
  engine tree.

### 2.8 `tools\` — maintained tools (committed, built on demand)

```
tools\
  Configure-All.ps1                        <- convenience: configure all 3 projects via presets (not a build graph)
  ShaderCompiler\                          <- DXC/glslang driver (successor to old ShaderCompiler + DXC pack scripts);
  |                                         builds shaders_spv.pack / shaders_glsl3.pack into the binary dir
  CoreScriptConverter\                     <- rsc successor: CoreScripts .lua -> generated .inl + Luau bytecode (v14 lineage)
  ContentPacker\                           <- asset/place pack helpers if a port wave needs them (starts as README stub)
  Probes\                                  <- maintained probe utilities (DBWIN listener, screenshot/frame capture,
                                              stack walker) — the committed successors of old local-test-tools harnesses
  StageRelease.cmake                       <- packaging staging: exe+dlls+content -> build\package\<app>\ (3.5)
  README.md                                <- which tools are build-time deps of which app (ShaderCompiler/CoreScriptConverter are)
```

Ad-hoc per-wave probe/scratch output does **not** go in `tools\`: it goes
to `build\_local\<agent-or-wave>\` (gitignored), preserving the old
tree's D14 discipline inside the new layout. A probe becomes a `tools\`
entry only when the orchestrator promotes it.

### 2.9 `build\` — output layout (all gitignored)

Canonical per-app build trees under the production-root `build\`
(out-of-source builds elsewhere also work; presets default here):

```
build\
  robloxstudio-msvc-x64-debug\             <- CMakeCache, VS generator files, _deps\ (FetchContent), generated
  |                                         moc/uic/qrc, LuaGenCS.inl, shader packs staging area
    bin\Debug\RobloxStudio.exe             <- $<TARGET_FILE_DIR> layout; multi-config generators append
    |                                         Debug\Release; staged content\ sits beside the exe
    content\...                            <- staged copy (2.7), regenerated by build, safe to delete
  robloxplayer-msvc-x64-debug\
    bin\Debug\RobloxPlayer.exe
  rccservice-msvc-x64-debug\
    bin\Debug\RCCService.exe
  _local\<wave>\                           <- scratch/probe output (gitignored, deletable)
```

Conventions: one build tree per (app, preset) — never configure two apps
into one tree (they are separate projects by locked decision, and
FetchContent `_deps` separation is a feature). Single-config generators
(Ninja) use `bin\` without a config subdir (CMake's
`CMAKE_<CONFIG>_POSTFIX`/output-directory variables handle both; no
hand-rolled paths in app CMakeLists).

## 3. CMake graph

### 3.1 Entry points: presets, no root project

- `CMakePresets.json` at production root defines, per app, configure
  presets (e.g. `studio-msvc-x64-debug`, `player-msvc-x64-debug`,
  `rcc-msvc-x64-debug`, plus `platform-tests` configuring
  `RobloxPlatform` standalone) with `binaryDir` under section 2.9 and
  cache variables (section 3.3). Build presets mirror them.
- `tools\Configure-All.ps1` simply runs the three configure presets in
  order for CI/convenience. It is not a superbuild and creates no root
  build tree or root cache.
- Each app's `CMakeLists.txt` starts:
  `cmake_minimum_required(VERSION 3.24)`, `project(<App>)`,
  `include(../cmake/RobloxOptions.cmake)`,
  `add_subdirectory(../RobloxPlatform)`, then `add_executable`.
  `RobloxPlatform\CMakeLists.txt` must also work standalone
  (`project(RobloxPlatform)`, builds tests/tools) — same file, guarded
  by `if(CMAKE_PROJECT_NAME STREQUAL PROJECT_NAME)` for test targets.

### 3.2 Targets

All engine libraries are STATIC by default (`BUILD_SHARED_LIBS=OFF`
preset default; rationale: exe-only shipping, no plugin ABI promised,
matches old static-lib closure). Aliases `RobloxPlatform::<name>` are
created in-tree so app code and installed-package code use identical
names.

```
RobloxPlatform::Core            static   math/string/log-sink (src/core, include/.../core)
RobloxPlatform::PlatformOS      static   win32|generic (src/platform), links Core, user32/xinput (system)
RobloxPlatform::Renderer        INTERFACE backend-neutral public headers contract
RobloxPlatform::RendererVulkan  static   src/renderer/vulkan (+ base TUs), links Renderer, Vulkan::Vulkan
RobloxPlatform::RendererGL      static   src/renderer/gl (+ base TUs), links Renderer, glad.c
RobloxPlatform::Assets          static   ContentProvider, pack reader, WinHTTP glue; links Core, PlatformOS
RobloxPlatform::Scripting       static   VM-host interface + stubs; links Core (concrete Luau glue is in Runtime)
RobloxPlatform::UI              static   Sui core (parser/layout/widgets, painter-free); links Core
RobloxPlatform::UIQt            static   Sui Qt painter adapter; links UI, Qt6::Gui (Studio only)
RobloxPlatform::Runtime         static   ported App/GfxRender/Network/etc (src/runtime); links Core, PlatformOS,
                                           Renderer (+ whichever backend), Assets, Scripting, Luau, FreeType,
                                           zlib (+ lz4/pugixml if their rows activate)
RobloxStudio                    exe      links Runtime, UIQt, Qt6::Widgets... (never Player/RCC targets)
RobloxPlayer                    exe      links Runtime only (+ Win32 libs); NO Qt, NO UIQt
RCCService                      exe      links Runtime, PlatformOS(generic), Renderer backend; headless
tools: ShaderCompiler, CoreScriptConverter (host tools; built by the app that needs their outputs, section 3.5)
```

Dependency direction (must hold in `target_link_libraries` too):
`Exe -> Runtime -> {Assets, Scripting, UI, Renderer*, PlatformOS, Core} -> third_party`.
`UIQt` hangs off Studio only. `RendererVulkan`/`RendererGL` never link
Runtime; `PlatformOS` never links anything Roblox above Core.

### 3.3 Renderer selection options

Cache variables (defined once in `cmake\RobloxOptions.cmake`, `CACHE
STRING` with `STRINGS` property + validation `FATAL_ERROR` on bad value):

```
ROBLOX_RENDERER        STRING  vulkan|gl|auto   (default: auto)
ROBLOX_BUILD_VULKAN    BOOL    derived ON when vulkan|auto and Vulkan SDK found
ROBLOX_BUILD_GL        BOOL    derived ON when gl|auto
ROBLOX_STUDIO_AUTO_GL_FIRST BOOL (default OFF) Studio-only legacy Auto order (see note)
ROBLOX_ENABLE_VALIDATION BOOL  (default OFF; ON for debug presets -> Vulkan validation layer + GL debug)
```

Semantics:

| `ROBLOX_RENDERER` | Compiled backends | Run-time `Automatic` order | Missing-dep behaviour |
|---|---|---|---|
| `vulkan` | Vulkan only | Vulkan only | **Configure error** if Vulkan SDK absent (loud, by design) |
| `gl` | GL only | GL only | builds anywhere with a GL ICD at run time |
| `auto` (default) | Vulkan if SDK found + GL always | Vulkan, then GL | warning if SDK absent; GL-only build/result |

Open tension flagged, decision needed (Q2): the old tree ended with
Studio Auto = GL-first and Player Auto = Vulkan-first (post D3D11-nuke
claims). Master prompt says "Vulkan primary / GL fallback". This blueprint
defaults **both apps to Vulkan-first** and keeps
`ROBLOX_STUDIO_AUTO_GL_FIRST` as the escape hatch if the operator rules
Studio was GL-first for a reason worth preserving. Either way it is one
cache var + one run-time ordering table in Runtime's engine/view
creation, not a folder difference.

### 3.4 How apps consume the engine (two supported modes)

1. **In-tree (primary, day-to-day):** app CMakeLists does
   `add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../RobloxPlatform)` —
   a relative sibling path, never an absolute operator-machine path and
   never the old tree. FetchContent pins live in
   `RobloxPlatform\cmake\RobloxPlatformDeps.cmake`, included once, so
   all apps fetch identical versions (each into its own
   `<build>\_deps\`). `FETCHCONTENT_BASE_DIR` may be preset-shared in
   CI for speed; correctness must not depend on sharing.
2. **Installed (packaging/CI-split):** `cmake --install` of a Platform
   build exports `RobloxPlatformTargets.cmake` +
   `RobloxPlatformConfig.cmake` (generated from
   `cmake\RobloxPlatformConfig.cmake.in` at the production-root `cmake\`
   folder, installed under `lib\cmake\RobloxPlatform\`). An app built
   with `-DRobloxPlatform_DIR=...` and
   `-DROBLOX_USE_INSTALLED_PLATFORM=ON` uses
   `find_package(RobloxPlatform)` instead of `add_subdirectory`, with
   identical `RobloxPlatform::` target names. Both modes are tested by
   the `platform-tests` preset story; a mode that rots is a bug.

Qt rule: only `RobloxStudio\cmake\StudioDeps.cmake` calls
`find_package(Qt6)`. `UIQt`'s own CMake snippet guards
`if(NOT TARGET Qt6::Gui)` with a clear error naming Studio as the only
supported consumer. AUTOMOC/AUTOUIC/AUTORCC are set on the Studio exe
target only.

### 3.5 Generated/staged outputs are CMake products

- Shader packs: `add_custom_command` invoking the `tools\ShaderCompiler`
  driver -> `${CMAKE_BINARY_DIR}\generated\shaders_spv.pack` (and GL
  pack), staged beside the exe. DXC resolution per section 2.6; a
  Vulkan build without DXC-capable tooling fails the build step loudly.
- CoreScripts: `CoreScriptConverter` host tool produces
  `generated\LuaGenCS.inl` (+ bytecode payloads) in the binary dir;
  Runtime includes it from there. The old tree's committed multi-MB
  `.inl` is **not** carried.
- Content staging: `RobloxStageContent.cmake` provides one helper used
  by all apps (copy `content\` subsets + generated packs to
  `$<TARGET_FILE_DIR>/content` via `add_custom_command(TARGET ...
  POST_BUILD)` or a packaging target). Run-from-build must work with no
  manual copying.
- Packaging (`tools\StageRelease.cmake`): copies exe + required DLLs
  (Vulkan loader policy, Qt `windeployqt` output for Studio only, FMOD
  if present) + staged content into `build\package\<app>\`. Nothing in
  `build\package\` is committed.

### 3.6 Playground exclusion mechanics (build side)

Three independent guarantees, so no single mistake ships playground code:

1. **Graph:** no `add_subdirectory`, preset, or `FetchContent` in
   production CMake references `2016 Roblox (AI Playground version)\`.
   App/Platform source lists are explicit per-target lists scoped to
   their own folders — **no `file(GLOB_RECURSE)` over the production
   root** anywhere (globbing is allowed only inside a target's own
   `src\` subtree, and even then the porting waves should prefer
   explicit lists for Ported areas).
2. **Guard:** `RobloxOptions.cmake` checks that
   `CMAKE_CURRENT_SOURCE_DIR` is not inside a path matching
   `AI Playground` and `FATAL_ERROR`s with a pointer to this document —
   configuring from inside the playground fails immediately instead of
   silently producing a debug-twin build.
3. **Install:** install rules exist only on named Platform targets and
   app exes (3.4/3.5). There is no directory-copy install rule over the
   production root, so the playground folder cannot ride into a package
   even if it contains stray binaries.

## 4. Git layout

### 4.1 Repository shape

- **Single repo at the production root** (`!- Roblox Engine\` is the
  working tree root; `.git\` sits there). The playground subfolder lives
  *inside* that working tree but is ignored (4.2) — ignored ≠ untracked
  submodule, no nested repo required.
- **Fresh clean history.** Do not import old-tree history (it carries
  vendored Qt/Boost, prebuilt binaries, and the old VS tree shape). The
  first commits are: skeleton tree (sections 2/7) -> buildable empty
  skeleton (section 8) -> port waves. This satisfies master prompt
  section 13's "single repo at production root replacing old
  Modernize-2016-ROBLOX main at milestone": at the replacement milestone,
  push this repo's `main` as a **parentless/orphan snapshot** to the
  successor remote (same push pattern the old tree used: milestone
  snapshots only, no day-to-day history on the remote), or to a new
  remote repo if the operator prefers — Open Question Q5 covers the
  remote name/URL choice; history *shape* (clean, production-only) is
  not optional.
- Default branch `main`. Work branches short-lived; the playground is
  never a branch (see 4.3).

### 4.2 `.gitignore` (production root) — normative content

```gitignore
# --- Playground / debug twin: local-only, never committed (4.3) ---
/2016 Roblox (AI Playground version)/

# --- Build output (per-app trees, 2.9) ---
/build/
dist/
install/
package/

# --- CMake / IDE generated (in build trees, belt-and-braces) ---
CMakeCache.txt
CMakeFiles/
cmake_install.cmake
compile_commands.json
.vs/
*.user
*.suo
*.sln.docstates

# --- Generated sources (build products, 3.5) ---
**/generated/
*.pack
LuaGenCS.inl
moc_*.cpp
ui_*.h
qrc_*.cpp

# --- Local-only proprietary deps (2.6 FMOD row) ---
/third_party/fmod/local/*
!/third_party/fmod/local/README.md
!/third_party/fmod/local/.gitkeep

# --- Scratch / probes / logs (D14 discipline, new home) ---
/build/_local/
*.log
__pycache__/

# --- OS/editor noise ---
Thumbs.db
Desktop.ini
.vscode/
.idea/
```

Deliberately **not** ignored: `third_party\glad\` (vendored with
provenance), all `content\` sources, `tools\`, `docs\`. If a generated
file ever needs committing (e.g. a future Sui schema snapshot), it gets
an explicit negation line with a comment why — never a broad `!*.pack`.

`.gitattributes`: `* text=auto eol=lf` scoped to `*.cmake *.txt *.md
*.cpp *.h *.json *.sui *.lua`, and `binary` for `*.png *.jpg *.ico
*.ttf *.otf *.wav *.mp3 *.bin`.

### 4.3 Playground git treatment — DECISION: local-only excluded

**Recommendation (adopted by this blueprint): the playground folder is
gitignored and local-only. It is not committed to the production repo,
and it is not a branch of the production repo.**

Rationale:

1. Master section 3 excludes it from production builds/packaging; git
   treatment should mirror build treatment. A tracked playground folder
   is one `git add .` away from shipping scaffolding, probe binaries and
   half-ported experiments in a "clean production" milestone snapshot.
2. Branches don't solve it: both apps' trees would still physically
   contain the folder on every checkout, and a playground branch's tree
   shape diverges from production (its whole purpose is a different
   shape), guaranteeing painful or accidental merges of exactly the code
   that must never merge.
3. The old repo's milestone-snapshot discipline (clean `main` snapshots
   pushed at milestones) only stays meaningful if `main`'s tree is
   exactly the production tree — nothing else.
4. Preservation is still possible without polluting production: local
   folder snapshots / tarballs per milestone kept *outside* the
   production root (operator's `-- Stupid\` area), or — if the operator
   wants versioned playground history — a **separate private repo** whose
   working tree is that folder (nested `.git` inside an ignored folder
   is invisible to the parent repo and works fine). Cadence/mechanism is
   Open Question Q6; the production-side rule (ignored, uncommitted) is
   settled either way.

Exception process: anything in the playground that should become
production (this document being the first example) is **promoted by
copy** into its production home (`docs\architecture\`) by the
orchestrator, reviewed like any production file. The playground original
stays local scratch. Promotion is a deliberate act, never a merge.

## 5. Naming conventions and placement rules

### 5.1 Names

| Kind | Convention | Examples |
|---|---|---|
| Project dirs (root) | PascalCase, no spaces | `RobloxPlatform\ RobloxStudio\ RobloxPlayer\ RCCService\` |
| Module dirs in Platform | lowercase, one word or `snake_case` | `src\renderer\vulkan\ src\platform\win32\ src\ui\suiqt\` |
| Content dirs | lowercase | `content\shared\fonts\ content\shaders\source\` |
| CMake targets | `RobloxPlatform::PascalCase`; exes bare PascalCase | `RobloxPlatform::RendererVulkan`, `RobloxStudio` |
| Cache options | `ROBLOX_<NAME>`; app-local `ROBLOX_<APP>_<NAME>` | `ROBLOX_RENDERER`, `ROBLOX_STUDIO_AUTO_GL_FIRST` |
| C++ namespaces | `RobloxPlatform::{Core,Platform,Renderer,Assets,Scripting,UI,Runtime}`, `RobloxStudio`, `RobloxPlayer`, `RCCService` | ported Runtime code keeps legacy `RBX::` internally during the port; new code uses the table above |
| C++ files | PascalCase `.h/.cpp`, paired by basename; public headers under `include\<Project>\<module>\` | `DeviceVulkan.h/.cpp` (private), `include\RobloxPlatform\renderer\Device.h` (public) |
| Binaries | `<Project>.exe` | `RobloxStudio.exe RobloxPlayer.exe RCCService.exe ShaderCompiler.exe` |
| Env overrides (user-facing) | legacy `RBX_*` kept where probes/users already rely on it (`RBX_THUMB_GFXMODE`, `RBXVK_VALIDATION`, `RBX_SUI_*`); new internals `ROBLOX_*` | never rename a legacy env var without a porting-map note |
| CLI flags | legacy spellings kept (`--gfxmode --localplace`) | new flags `--roblox-*` |

### 5.2 Placement decision tree (new subsystem -> home folder)

Ask in order; first yes wins:

1. Talks to the OS (window/input/files/thread/time/crash)? ->
   `RobloxPlatform\src\platform\` (+ public interface in
   `include\RobloxPlatform\platform\`).
2. Talks to the GPU (device/texture/program/framebuffer)? ->
   `RobloxPlatform\src\renderer\` (neutral contract in `include\...\
   renderer\`; backend specifics only in `vulkan\` or `gl\`).
3. Is it DataModel/script-visible/physics/replication/scene-CPU-logic
   (old `App\`/`GfxRender\`/`Network\` lineage)? ->
   `RobloxPlatform\src\runtime\<area>\`.
4. Asset/place/pack loading without DataModel semantics? ->
   `RobloxPlatform\src\assets\`.
5. Scripting VM host/bridge seam (no Instance types)? ->
   `RobloxPlatform\src\scripting\`; concrete Luau binding (Instance
   types) -> `runtime\script\`.
6. Reusable widget/layout/document engine, painter-free? ->
   `RobloxPlatform\src\ui\sui\`; Qt painter adapter -> `src\ui\suiqt\`
   (Studio-only link). A `.sui` *document* is content (2.7), app-owned
   unless shared by 2+ apps.
7. Studio-only chrome/dialogs/verbs? -> `RobloxStudio\src\`.
   Player-only join/teleport/app-shell? -> `RobloxPlayer\src\`.
   Headless server/thumbnail? -> `RCCService\src\`.
8. Only needed at build time to produce a file? -> `tools\` (and its
   output lands in the binary dir, never in `src\`).
9. A library must not fit anywhere above? Stop and add a row to
   `docs\porting-map.md` + this section (amendment via orchestrator)
   before creating the folder. Folder sprawl by improvisation is how
   the old tree got its shape.

Hard rules: apps never include each other; Runtime never includes app
headers; public headers only under `include\`; backend headers never
public; no new top-level folder at production root without amending
section 2.1.

## 6. Old-tree -> new-tree mapping (port sources; old tree stays read-only)

| Old tree (reference) | New production home |
|---|---|
| `Rendering\GfxCore\include\GfxCore\` + root `.cpp`s | `RobloxPlatform\include\RobloxPlatform\renderer\` + `src\renderer\` base |
| `Rendering\GfxCore\Vulkan\` | `RobloxPlatform\src\renderer\vulkan\` |
| `Rendering\GfxCore\GL\` (+ `glew\`) | `RobloxPlatform\src\renderer\gl\` (+ vendored glad) |
| `Rendering\GfxCore\D3D9\`, `D3D11\` | — (retired; old tree remains parity oracle) |
| `Rendering\GfxRender\ GfxBase\ AppDraw\ RbxG3D\ g3d\` | `RobloxPlatform\src\runtime\` (GfxRender/GfxBase areas) |
| `App\` (v8tree/v8datamodel/…/script/…) | `RobloxPlatform\src\runtime\<same area>\` |
| `App\Lua-5.1.4\` | — (retired; Luau FetchContent, 2.6) |
| `App\Luau\` vendored snapshot | — as files (FetchContent pin replaces it; same upstream lineage) |
| `Library\SuiLib\` | `RobloxPlatform\src\ui\sui\` + `suiqt\`; public contract in `include\RobloxPlatform\ui\` |
| `content\sui\` | `RobloxStudio\content\sui\` (Studio documents) |
| `RobloxStudio\` | `RobloxStudio\src\` (+ `resources\`, `content\`) |
| `Library\Qt\stub-webkit\` | `RobloxStudio\src\web\` |
| `WindowsClient\` + `ClientBase\` (player side) | `RobloxPlayer\src\` (+ `resources\`, `content\`) |
| `RCCService\` + `App\RCC\` ThumbnailGenerator seam | `RCCService\src\server\` + `src\thumbnail\` |
| `Roblox.RccServiceArbiter\` / `RCCServiceArbiter.*` | `RCCService\arbiter\README.md` gate (Q3), no v1 target |
| `Network\` (+ `raknet\`) | `RobloxPlatform\src\runtime\Network\` (transport per Q4) |
| `CSG\ ClientShared\ BuiltInPlugins\ StudioPlugins\` | `runtime\` areas / `RobloxStudio\content\plugins\` / `content\scripts\BuiltInPlugins\` |
| `shaders\source\` + `shaders.json` | `content\shaders\source\` + `content\shaders\shaders.json` (packs generated) |
| `Rendering\ShaderCompiler\` + DXC scripts | `tools\ShaderCompiler\` |
| `CoreScriptConverter2\` | `tools\CoreScriptConverter\` |
| `content\` (fonts/sky/textures/…) | `content\shared\<same>\` only via asset manifest (2.7) |
| `Library\boost\ boostlibs\ TBB_4_1\ SDL2\ Qt\ curl\ Mesa\ …` | — (retired/FetchContent/system per 2.6 table) |
| `local-test-tools\` harnesses | `tools\Probes\` (promoted ones) / `build\_local\` (scratch) |
| `*.vcxproj *.sln *.props` everywhere | — (CMake only; old project files are reference for source lists during ports) |

## 7. Tree-creation checklist (in order)

1. Reconcile the two observed empty subfolders (Q1): delete empty
   `2016 Roblox (Production DIR)\`; keep the playground folder as-is.
2. `git init` at production root; commit `.gitignore` (4.2),
   `.gitattributes`, `CMakePresets.json` skeleton, `README.md` stub.
3. Create root `cmake\`, `docs\architecture\` (promote this file),
   `third_party\` (+ `README.md`, `glad\` drop + `PROVENANCE.md`,
   `fmod\local\` README/.gitkeep), `tools\` stubs (README + the two
   converter READMEs; implementations arrive with their port waves),
   `content\` skeleton (2.7 folders with READMEs, asset manifest header).
4. Create `RobloxPlatform\` skeleton: CMakeLists with all section 3.2
   targets as empty static libs (one placeholder TU each), public
   headers as minimal interfaces, `tests\` with one smoke ctest.
   Create `glad` compile integration. No ported code yet.
5. Create `RobloxStudio\`, `RobloxPlayer\`, `RCCService\` skeletons:
   CMakeLists (section 3.1 pattern), `main` that prints
   `RobloxPlatform` version and exits 0 (RCC/Player) / opens an empty
   top-level window (Studio, Qt6 `find_package`), content folders.
6. Configure all three via presets into `build\` (2.9); fix only
   skeleton-level issues. Configure `RobloxPlatform` standalone too.
7. First commit of the skeleton; verify with a clean clone-style check:
   fresh `build\` configure of each app succeeds, playground untouched
   and unconfigured, `git status` clean outside `build\`.

## 8. First buildable milestone (definition of done for the skeleton)

- All three apps + standalone Platform configure and build from presets
  on a clean machine state (deps per 2.6: Vulkan SDK for Vulkan/auto,
  Qt6 for Studio; FMOD absence = stub, still builds).
- `ROBLOX_RENDERER=vulkan|gl|auto` each configure; `vulkan` without SDK
  fails loud; `auto` without SDK warns and yields GL.
- Platform smoke tests pass under `ctest` (core math, Sui parser on the
  carried `SuiExample.sui`, renderer-interface null device).
- Exes run from `build\...\bin\<cfg>\` with staged `content\` beside
  them; no manual copying; no reference to the old tree, the playground,
  or absolute machine paths in any CMake file.
- `git status` shows no build/generated/playground files.

Port waves after the skeleton fill the section 6 homes module by module;
each wave updates `docs\porting-map.md` and `content\` manifest rows.
No port wave may create a folder outside sections 2/5 without amending
this document.

## 9. Open questions for the operator

- **Q1 — Empty `2016 Roblox (Production DIR)\`:** observed empty beside
  the playground. Blueprint deletes it (production *is* the root).
  Confirm, or does it have a purpose (installer staging marker?) that
  section 2 must record?
- **Q2 — Studio Auto renderer order:** old tree ended Studio
  Auto=GL-first, Player Auto=Vulkan-first; master says Vulkan primary.
  Blueprint defaults both Vulkan-first with
  `ROBLOX_STUDIO_AUTO_GL_FIRST` escape hatch. Ratify or flip Studio?
- **Q3 — RCC Arbiter:** old tree has .NET-side arbiter projects
  (`Roblox.RccServiceArbiter`, `RCCServiceArbiter.*`). Blueprint parks
  them behind `RCCService\arbiter\README.md` with no v1 build target.
  Recreate as a separate (non-CMake) project, or drop from scope?
- **Q4 — Network transport:** RakNet successor vs ENet (FetchContent)?
  Needed before the `runtime\Network\` port wave; folder/target shape
  in 3.2 already accommodates either.
- **Q5 — Remote for the production repo:** new repo, or replace
  `Modernize-2016-ROBLOX` `main` with the clean orphan snapshot at the
  milestone (master section 13)? URL/credentials are operator-owned.
- **Q6 — Playground preservation:** local-only snapshots/tarballs
  outside production root (blueprint assumption), or a separate private
  playground repo (nested `.git` allowed)? Production git treatment is
  excluded either way (4.3).
- **Q7 — Architecture (word size):** old tree is Win32/x86 everywhere.
  Blueprint presets say `x64` (current Vulkan SDK/Qt6 are x64-first).
  Is x64-only acceptable, or is x86 a hard requirement (Studio plugin/
  place compatibility) that presets must also cover?
- **Q8 — C++ standard:** blueprint pins C++17 for Platform/Runtime/UI
  (Luau needs 17; Sui successor is terse 17). Any reason to mandate
  C++20 instead (ranges/coroutines in new Runtime code) or stay 17?
- **Q9 — Qt6 provisioning:** system install assumed (find_package).
  Acceptable for all build machines, or should Qt6 also be
  FetchContent/vcpkg-pinned for hermetic CI? (Affects Studio preset doc,
  not folder shape.)
- **Q10 — Content re-sourcing:** section 2.7 requires upgraded/new
  assets with manifest provenance instead of verbatim old `content\`
  copies. Who sources/approves replacement fonts/sky/textures/sounds,
  and which old assets (if any) get an explicit verbatim-import
  exception row in the manifest?
