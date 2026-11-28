# KryptonUI

See [credits and provenance](CREDITS.md), [third-party notices](THIRD_PARTY_NOTICES.md)
and the [public source preparation notes](docs/public-source-preparation.md).

KryptonUI is the browser chrome for Krypton: the sidebar, tabs, address field, command bar and window controls. It is built as its own project, outside Chromium.

All behaviour lives in one common C++23 layer. Each operating system gets a thin, native implementation on top of it: WinUI 3 on Windows today, SwiftUI on macOS later. Chromium talks to the UI through one small C header, so the UI can change, be previewed and be tested without a Chromium build.

> **Two rules shape every decision here: it must be fast, and it must be idiomatic.**
> The UI shares Chromium's main thread, so any slow code here makes the whole browser feel slow. Each layer is written the way its own platform expects, so every part reads naturally to someone who knows that platform.
> See [Performance](#performance) and [Idiomatic code](#idiomatic-code).

---

## Contents

- [Why this exists](#why-this-exists)
- [Status](#status)
- [Architecture](#architecture)
- [Repository layout](#repository-layout)
- [Data flow](#data-flow)
- [Performance](#performance)
- [Idiomatic code](#idiomatic-code)
- [Getting started](#getting-started)
- [Preview app](#preview-app)
- [Tests](#tests)
- [Design tokens](#design-tokens)
- [The contract (`abi.h`)](#the-contract-abih)
- [Integrating with Krypton](#integrating-with-krypton)
- [Adding a platform](#adding-a-platform)
- [Roadmap](#roadmap)

---

## Why this exists

Krypton used to restyle Chromium's own UI classes (`BrowserView`, `ToolbarView`, the tab strip and the layout code) through about 100 patches. Google rewrites those classes every release, so the patches broke on every update.

KryptonUI turns that around:

- **The UI is Krypton's own code**, in this repository. Chromium updates are isolated to the host adapter and its hooks.
- **Chromium sees one C header** ([`modules/abi/include/krypton_ui/abi.h`](modules/abi/include/krypton_ui/abi.h)). On the Krypton side, a small adapter and about three hook patches connect it.
- **Each platform gets a native UI**: WinUI 3 on Windows, SwiftUI on macOS later. Behaviour stays identical because it lives in the shared layer.
- **You can preview the UI on its own.** A mock browser plays Chromium's role, and the preview reloads itself when you rebuild. No Chromium build is involved.

The intended Windows integration requires KryptonUI for normal and incognito tabbed windows. A missing or incompatible module aborts the affected window's creation with an error. Specialized app, popup and DevTools windows retain their existing frames. The browser adapter is separate work; this repository runs independently through its preview host.

## Status

| Part | State |
|---|---|
| Sleeping tab tint | Release-built and staged. On by default, with a WinUI Appearance toggle. Selected tabs and High Contrast retain full opacity. Native verification pending. |
| [Tab switcher](docs/tab-switcher.md) | Ctrl+Tab MRU cards in a single five-preview row, one-shot page snapshots, page-wide translucent frost and a persisted awake-only/all-tabs choice; Release UI/C11/fixture and chrome builds pass with no new production warnings; page-wide blur/five-card revision Release-built without warnings and staged; runtime manifests verified; native acceptance and performance measurements pending |
| [Sidebar context menus](docs/sidebar-context-menus.md) | Context menus for Essentials, empty tab-list space and the frame; native submenus group layout, compact mode, appearance, tab organization and Live Folder actions; production builds/staging pass without new warnings, native acceptance pending |
| [Live Folder editor](docs/live-folder-github-2026-11-15.md) | Zen animated folders, provider/filter menus and comment-safe GitHub React/HTML parsing; incremental host build and eight-file runtime verification pass, normal UI preserved; authenticated/native acceptance pending |
| [Live Folders](docs/live-folders.md) | RSS/Atom and signed-in GitHub providers, persistent identities, lazy entries and native settings; production UI/C11/Chrome builds and development staging pass without warnings; tests, provider/native acceptance and performance measurements deferred |
| [Page-card corners and idle GPU resources](../Krypton/docs/page-corner-overlays-2026-11-14.md) | Rounded maximized corners use small host overlays; pixel/performance acceptance passed. Idle glass/gradient workers release private devices; memory impact remains unmeasured. Production builds and staging pass without warnings |
| `release-max` production profile | Separate Chromium Clang/LLD `-O3` + ThinLTO graph with matching line-table PDBs; warning-free Release build staged in the development browser; live crash symbolication remains unverified |
| [Site customization and transient surfaces](docs/site-customization.md) | Split hover controls, searchable symbols, routing, compact Boost editor with point/header dragging and native palette coloring, Library dismissal, download removal and notification placement; Release UI/host builds pass; tests, runtime and visual acceptance deferred |
| `abi`: the C contract | [ABI v2](docs/abi-v2.md): sized payloads, explicit array strides, key fallback and terminal shutdown |
| `testing`: test harness | Release native/asset/fixture suites pass; shell and preview-persistence expectations fail; see [input stability verification](docs/input-stability-verification.md) |
| Design tokens and generator | Written |
| Compact reveals and Library hover | Rounded floating surfaces, monochrome workspace icons and Library glow. Compact shadows follow the rounded surface, and the Appearance setting can turn off browser surface shadows. Visual acceptance pending. |
| [URL bar behavior](docs/search-bar-behavior.md) | Saved attached/floating choices, matching attached URL-field radius and optional menu backdrop; manual acceptance pending |
| [New tab behavior](docs/new-tab-behavior.md) | Saved choice of search bar or New Tab Page; New Tab Page shows the theme gradient through a transparent page; tests and manual acceptance pending |
| [Island backdrops and menu materials](docs/island-banding-acrylic-thin.md) | Dithered default/custom gradients across theme-backed islands; saved Acrylic and Acrylic Thin menu choices; manual acceptance pending |
| [Touchpad workspace swipes](docs/workspace-swipe-reference.md) | Touchpad-only compositor tracker across the sidebar, explicit completion and one switch per gesture; physical verification remains with the user |
| [Glance and two-to-four-pane splits](docs/glance-split.md) | Shared reducers, ABI, native snap gallery/context submenus, themed four-pane splits and Zen-style Glance with genie motion; default-on testing, native/performance acceptance pending |
| `shell/commonMain`: store, layout, presenter, shell, ABI bridge | Implemented; Release regression suites pass; collections reuse dirty domains |
| `shell/headlessMain` and `commonTest` | Implemented; includes ABI compatibility regressions |
| `shell/windowsMain`: WinUI 3 islands | Generation-checked focus ownership, [hidden-island replay mitigation](docs/island-pointer-replay.md), [registered popup roots and hover bounds](docs/focus-root-regression-2026-11-12.md), and [command bar outside-click dismissal](docs/horizontal-popup-focus.md). Release UI builds without warnings and is staged in development. Native and prolonged-use verification remain pending. |
| `fixtures`: `MockBrowser` | Implemented |
| [Workspace tab folders](docs/folders.md) | Shared graph, persistent browser integration and Zen-derived animated icons; 20-DIP nesting built in Release without warnings and staged in development; current visual acceptance and performance measurements deferred |
| [Online search suggestions](docs/search-suggestions.md) | Helium default preserved; per-profile privacy toggle and Chromium result order, classified text and suggestion images; image-extension validation in progress; visual acceptance remains with the user |
| [Sidebar library, downloads, media and icon packs](docs/sidebar-library-reference.md) | Implemented in the shared model and WinUI preview; native visual/performance acceptance and real-browser integration pending |
| [Horizontal and vertical layout groups](docs/horizontal-layout-reference.md) | Classic, Compact and Dynamic plus the existing sidebar layouts; horizontal Library and media hover dropdowns. The top bar groups Essentials (icons), each folder (name and chevron, no icon) and the loose pinned tabs in containers before the remaining tabs, with section-aware drops; in Classic and Dynamic the active tab reaches the strip's edge with concave lower corners. Current follow-up visual verification remains with the user |
| Tab hover previews and mute control beside the site icon | Implemented; host thumbnails/memory optional; visual verification remains with the user |
| [Workspace theme editor and continuous chrome gradient](docs/theme-editor-reference.md) | Zen-aligned picker; cached floating-point gradients with stationary dithering on Windows, independent of glass; native visual acceptance remains with the user |
| [Liquid glass](docs/liquid-glass.md) | Performance: static tint and rim, no GPU passes. Quality: transparent chrome over DWM acrylic, live refraction only behind surfaces over the page. Builds and tests pass; visual acceptance in the mock and Krypton, and GPU execution time, pending |
| [Chromium tab hover cards](docs/chromium-tab-hover.md) | Real thumbnail, resource and status providers wired; theme-aware WinUI surfaces; native verification pending |
| Source-derived toolbar/footer controls and app menu | Implemented with Mac-style shortcut hints for host-provided bindings; browser services remain host-owned; visual verification remains with the user |
| Unified site-data panel | Zen-derived action tiles, extension badges, tracking status and security footer; optional tiled-panel host capability |
| [Chromium site tools](docs/chromium-site-tools.md) | Real page actions, extension menus and site state; vertical address controls consolidated; native acceptance pending |
| [Chromium Essentials](docs/chromium-essentials.md) | Saved profile catalog, shared-workspace membership and session hooks; active outline in vertical/horizontal layouts; native acceptance pending |
| [Sidebar tab drag](docs/tab-drag.md) | Pointer-captured tab, folder and Essential drags with Zen's section rules and drop line; replaces system drag and drop; Release UI DLL and Chromium host build; tests not updated (`kr_shell_tests` does not compile), screenshot, timing and runtime acceptance pending |
| [Browser tools](docs/browser-tools-reference.md) | Native task manager, site-permission manager and Allow/Block prompts; real browser data and persistence require host wiring |
| [Pop-out settings](docs/settings-reference.md) | Grouped controls, compact buttons and switches, searchable categories and an icon rail that restores the adaptive pane from the hamburger button. Release-built and staged for development. Native verification pending. |
| [Native motion](docs/motion-reference.md) | Short content fades and tab hover/selection transitions; a single clockwise light sweep around the command bar edge when it opens (compositor-only, finite); follows Windows motion/high-contrast preferences; visual verification remains with the user |
| [Native onboarding](docs/onboarding-reference.md) | Eight capability-driven moments, real-window takeover and optional host contracts; Chromium services connected; performance targets and visual acceptance remain pending |
| [Address-field loading animation](docs/loading-progress-reference.md) | Recovered four-layer gradient/shimmer rendering with a shared radial glow mask, thin progress edges and theme colors. A pulsing comet-head streak rides the progress front along the bottom edge and shoots off the end when loading completes. While a page loads, the address text is muted and a shine band sweeps across it in step with the line (compositor-only, text alpha mask). Native visual acceptance remains with the user |
| `preview`: Windows host with live reload | Custom client frame; bounded input/frame checks; visual verification remains with the user |
| [Windows host integration](docs/windows-host-integration.md) | Module-owned input hook and focus return, cached hit testing, native captions and final runtime teardown; fullscreen taskbar policy correction implemented, manual acceptance pending |
| `shell/macosMain`, `shell/linuxMain` | Stubs that report "unsupported" |
| Krypton-side adapter and hooks | Runtime/session, geometry, menu transport and Chromium omnibox adapters implemented in Krypton; BrowserView shell connection and browser services remain in progress |
| [Persistent Chromium workspaces](docs/workspace-profiles-design.md) | Profiles per Space and the new-profile initialization crash correction are Release-built and staged in development. Profile-deletion shutdown-ordering fix is also production-built and staged. Runtime isolation, focus and restore acceptance pending; folders/Live Folders unavailable in other-profile Spaces |
| [Universal launcher and page capture](../Krypton/docs/page-capture-command-launcher-2026-11-16.md) | Typed address edits and the launcher offer open tabs as Switch to Tab rows (favicon, trailing label and arrow), replacing the same page's history row. Release UI/C11 ABI and host builds pass; staged in development. UI has no warnings; host has the existing ThinLTO cache-pruning warning. Native/privacy and performance acceptance deferred |
| Local translation and voice | Settings → Languages manages both sets of packs and selects the active dictation model. First-use confirmations explain local processing and resource use. The translation panel separates language selection, pack status and actions. Release-max build and staging verified. Native acceptance pending and performance unmeasured. While dictating, a voice light glows along the search bar's bottom edge: colour lobes, the edge stroke and a curved band rise, widen and flow with each recognised update and breathe between words (compositor-only; the host reports no microphone level, so recognised text drives it; off with Windows animations disabled or high contrast). Release-max built without warnings; development staging pending; visual acceptance remains with the user. |
| Krypton Agent panel | The chat button opens the docked panel when AI is enabled. The New Tab Agent destination opens a dedicated chat tab with native controls, a centered composer and a shared window gradient behind the transcript and recents. The model picker uses the same native material and tokens as browser menus. The panel has provider and model selection, consent, tab access, confirmations, handoff, activity, Stop, Recent and Archived sessions. Agent settings include component status, history retention, skills and the site allowlist. Release-max `kr_shell` built with zero warnings and is staged alongside the rebuilt development browser. Manual visual and input verification are pending. |
| Liquid Glass | Disabled in the browser and removed from Appearance settings, including for profiles with an enabled value saved. Release-max build and staging verified. |
| Notes and Easel | URL maps and the untrusted origin source key are corrected, production-built and development-staged. Tabs use the Krypton internal-page favicon. All 381 packed resources and runtime manifests verified; editor/native/privacy acceptance pending. |
| Hosted-profile shutdown | Deferred close sequencing is production-built and development-staged in the 16 November combined host build. No new dump was available; runtime acceptance pending. |
| [Chromium extension integration](docs/chromium-extensions.md) | Address-field extension menu, real pin preferences, icons, native badges, context menus and Chromium popups wired; native GUI verification pending |
| [Chromium context menus](docs/chromium-context-menus.md) | Tab and empty-space menus use real browser commands, saved workspace moves and layout preferences; native GUI verification pending |
| Host-contract extensions | Implemented: address sessions with UTF-16 selection and IME revisions, model-driven edits, semantic native focus, suggestion snapshots, menu cancellation, workspace editing, client constraints, resolved backdrops and initial theme; see [integration extensions](docs/host-contract-extensions.md) |
| [Source component data](docs/component-data.md) | Sized menu metadata retains the original component's data, including attributes not yet rendered |
| Native rendering performance | Unchanged media/download controls skip native updates; [Release measurements and remaining cold-render overruns](docs/render-performance-2026-10-28.md); cold rendering still exceeds 4 ms |

The Windows prototype includes virtualized tabs, navigation, address search and suggestions, spaces, action icons, context menus with checks/radio choices and accelerator labels, and window controls. Source-derived appearance values are recorded in [docs/appearance-reference.md](docs/appearance-reference.md). Text and token customization are documented in [docs/ui-customization.md](docs/ui-customization.md).

The sidebar includes the leading app menu and compact toggle, site-information
and unified site-data actions, a workspace dropdown, Library and Create menus.
The app menu includes account, history/bookmarks, page tools, inline zoom,
settings, tools, help and exit. Browser services absent from the preview remain
disabled. Source provenance, host extensions and preview limits are recorded in
[docs/chrome-controls-reference.md](docs/chrome-controls-reference.md).

Settings opens a separate native window from the app menu or
`krypton://settings`. It follows the workspace theme and includes settings search,
retained sections, appearance controls, workspace management, and optional privacy
features. New optional host contracts supply browser/profile metadata, startup,
default search, downloads and semantic links to existing browser settings.
Unsupported controls stay hidden; managed values remain visible. Complete sample
sections are available in the preview through `--settings-section`. The companion
browser adapter connects these contracts to Chromium services; host acceptance
is tracked separately. See [settings-reference](docs/settings-reference.md).

The address field displays a compositor-driven loading line and pulsing
highlight, with smooth progress and a finishing sweep. While the page loads,
the address text dims to the muted color and a band of the full text color
loops across it in step with the line's highlight. When loading completes, the
pass in progress finishes before the text returns to full color, so even a fast
load shows one complete sweep. Both follow Windows animation and high-contrast settings.
It supports optional
host progress snapshots and the existing loading flag. Source values and the
host contract are documented in
[docs/loading-progress-reference.md](docs/loading-progress-reference.md).

The Vertical Tabs layouts are **Only Sidebar**, **Sidebar and Top Toolbar**, and **Collapsed Sidebar**; Horizontal Tabs offers Classic, Compact and Dynamic. Compact mode can hide the tab bar, top bar, or both and reveal them on hover. Only Sidebar combines navigation and tabs into one bar, so compact mode hides that bar. Native caption controls remain owned by Windows. In Only Sidebar with a left sidebar, their top band collapses at rest and reveals on top-edge hover without moving the page. A right sidebar keeps the caption controls at its native edge. The sidebar can also move to the right, and fullscreen hides all chrome. Theme selection supports System, Light and Dark, with a workspace editor for up to three color points, harmonies, 41 source-derived swatches, opacity and grain texture. The preview saves appearance preferences in the background across restarts. See [docs/theme-editor-reference.md](docs/theme-editor-reference.md) for the source references and host contract.

Choose a mode from **Browser Layout** in the app, sidebar or settings menu. Layout changes preserve sidebar width, side and compact preferences. Compact hover uses a deferred geometry check, a configurable 150 ms sidebar grace period, and menu/search retention. Details and source references are in [docs/browser-layouts.md](docs/browser-layouts.md).

Favorites use a keyed tile grid that adapts to the available sidebar width. As in Zen, a Clear button at the end of the separator above unpinned tabs appears while the sidebar is hovered; it closes idle unpinned tabs, or every unpinned tab when none is idle. Tabs activate on a left mouse press and close on a middle click. Horizontal tabs share the strip at equal widths up to the tab strip's standard width, shrink to its minimums and drop their icons in the same order. Tabs, folders and Essentials move with a pointer drag the list captures, showing Zen's drop line and Essentials gap: dropping on Essentials adds an Essential, on the pinned area pins, and below Today unpins, with Essentials demoted the same way (see [sidebar tab drag](docs/tab-drag.md)). Extension badges are drawn natively in the address field; action progress and attention remain to be implemented. Windows uses native caption controls and module-owned hit testing measured around interactive controls for system Snap Layouts. The Windows App SDK title bar input window passes its band through to that hit testing, keeping only the caption buttons, so controls under the title bar stay clickable. These interactions await manual verification. The native frame follows the app's theme and suppresses its extra border outside high contrast. The theme editor includes point placement, opacity and texture; custom hex input and transparent system backdrops remain unimplemented. Glance and split views are enabled by default in the host for testing. The host retains native resizing, shadows and work-area maximization.

The focused address/search surface uses source-derived floating placement, a native input and virtualized suggestion rows with icons and separately styled descriptions. Its tokens and source references are documented in [docs/search-box-reference.md](docs/search-box-reference.md). Debug and Release builds pass; runtime verification remains with the user.

Tab hover cards display a thumbnail, page information and per-tab memory supplied
by optional host callbacks. They follow the tab strip's hover timing and show a
globe when no thumbnail is available. The preview fixture labels its generated image and
example memory as sample data. Regular and pinned tabs place the mute/unmute
control in the leading icon area. See [docs/tab-hover-preview.md](docs/tab-hover-preview.md).

Current validation uses Release with eight build jobs; all six CTest suites
passed before the companion host integration.
Earlier bounded native measurements are recorded against their original
artifact. Visual verification remains with the user.
See [docs/release-verification.md](docs/release-verification.md).

Build, test and measurement details are recorded in [docs/verification.md](docs/verification.md). The user resumed Debug tests and bounded native performance runs. Visual verification remains with the user. Current measurements and remaining startup costs are recorded in [docs/performance-pass.md](docs/performance-pass.md); older verification records describe the earlier pause.

## Architecture

```
  Chromium / Krypton  (C++20, GN)                      KryptonUI  (C++23, CMake)
 ┌──────────────────────────────────┐   abi.h   ┌─────────────────────────────────────────┐
 │ Krypton adapter (chromium_src)   │ ── state ─▶│ shell / commonMain                      │
 │  observes TabStripModel, omnibox,│           │   Store ─▶ Layout ─▶ Presenter          │
 │  actions, menus, colours         │◀─ intents ─│               │ ShellViewModel          │
 │  places page card, hosts anchors │           │               ▼                         │
 │  ~3 hook patches in BrowserView  │           │   platform::ShellView     (expect)      │
 └──────────────────────────────────┘           ├─────────────────────────────────────────┤
                                                │ shell / windowsMain   WinUI 3  (actual) │
          preview app + fixtures/MockBrowser    │ shell / macosMain     SwiftUI  (actual) │
          play Chromium's role over abi.h       │ shell / headlessMain  no UI    (actual) │
                                                └─────────────────────────────────────────┘
```

### Kotlin Multiplatform, mapped to C++

The project borrows Kotlin Multiplatform's structure because it scales well: shared logic is written once, and platform code is small and replaceable.

| Kotlin Multiplatform | KryptonUI |
|---|---|
| Gradle module | `modules/<name>/` with its own `CMakeLists.txt` |
| `commonMain` | `src/commonMain/include` (public headers) and `src/commonMain/cpp` |
| `commonTest` | `src/commonTest/cpp`, run against the headless actuals |
| `jvmMain`, `iosMain`, … | `src/windowsMain`, `src/macosMain`, `src/linuxMain`, `src/headlessMain` |
| `expect fun` | a declaration in a commonMain header, e.g. [`platform/platform.hpp`](modules/shell/src/commonMain/include/krypton/ui/platform/platform.hpp) |
| `actual fun` | its definition in each `<platform>Main` |
| missing `actual` is a compile error | missing actual is a **link** error |

`kr_module()` in [`cmake/KryptonModules.cmake`](cmake/KryptonModules.cmake) does the wiring. It compiles `commonMain` once, adds only the active platform's source set, and builds `commonTest` against the headless actuals. Pick the platform with `-DKR_PLATFORM=auto|windows|macos|linux|headless`.

### Modules

| Module | Role | Source sets |
|---|---|---|
| `abi` | The C contract. Header only. | plain C |
| `testing` | Tiny in-tree test harness | commonMain |
| `shell` | The UI itself, built as `krypton_ui.dll` | commonMain, commonTest, windowsMain, macosMain, linuxMain, headlessMain |
| `fixtures` | `MockBrowser`, which plays Chromium over `abi.h` | commonMain |
| `preview` | Preview app that loads the module the way Chromium will | windowsMain (macosMain later) |

## Repository layout

```
KryptonUI/
├─ AGENTS.md                 rules for coding agents (and humans in a hurry)
├─ CMakeLists.txt            root: options, platform selection, modules
├─ CMakePresets.json         windows, headless
├─ cmake/
│  ├─ KryptonModules.cmake   kr_module(): KMP-style source sets
│  └─ WindowsAppSDK.cmake    pinned NuGet packages + C++/WinRT projection
├─ design/tokens.json        colours, radii, spacing, motion, type
├─ tools/
│  ├─ gen_tokens.py          tokens.json → C++ header (Swift later)
│  └─ dev.ps1                Windows helper: configure, build, test, preview
├─ modules/
│  ├─ abi/include/krypton_ui/abi.h
│  ├─ testing/
│  ├─ shell/
│  │  └─ src/
│  │     ├─ commonMain/include/krypton/ui/
│  │     │   core/           geometry, ids, errors, logging, colours
│  │     │   model/          plain data: Tab, Space, Action, Menu, …
│  │     │   state/          Store: applies incremental updates, tracks dirt
│  │     │   layout/         Shell layout: sidebar, page card, drag regions
│  │     │   presentation/   Presenter → ShellViewModel (what to draw)
│  │     │   platform/       expect declarations + ShellView interface
│  │     │   shell/          Shell (orchestrator), BrowserPort (intents)
│  │     │   design/         typed access to the generated tokens
│  │     ├─ commonMain/cpp/  implementations + abi_bridge.cpp
│  │     ├─ commonTest/cpp/
│  │     ├─ windowsMain/cpp/ WinUI 3: runtime bootstrap, XAML app, island view
│  │     ├─ macosMain/cpp/   stub
│  │     ├─ linuxMain/cpp/   stub
│  │     └─ headlessMain/    no-UI actuals + test hooks
│  ├─ fixtures/
│  └─ preview/
└─ .deps/                    (git-ignored) NuGet packages, generated C++/WinRT headers
```

## Data flow

Data moves in one direction. Each step is small, has one job and can be tested on its own.

```
host call (abi.h)                 e.g. tab_updated(tab)
  └─▶ abi_bridge trampoline       noexcept, catches everything, converts C → C++
       └─▶ Store                  applies the change, marks Dirty::Tabs
            └─▶ Shell             schedules ONE render for the next UI-loop turn
                 └─▶ Layout       sidebar rect, page card rect, drag regions
                 └─▶ Presenter    pure: (state, layout, tokens) → ShellViewModel
                 └─▶ ShellView    native reconcile: update only what changed
                 └─▶ BrowserPort  set_content_bounds / set_anchor, only on change

user clicks a tab
  └─▶ ShellView               native event
       └─▶ ShellViewDelegate  semantic: OnTabActivated(id)
            └─▶ Shell         → BrowserPort::ActivateTab(id)
                 └─▶ host     the browser decides, then pushes new state back
```

Window-state updates are an exception to deferred geometry reporting: they send
changed page bounds synchronously before returning. XAML rendering still
coalesces on the queue.

Browser-owned state changes through host intents: the UI asks the browser, and the browser pushes the new state back. The shared Shell also owns transient UI state such as command-bar text and selection. The preview exercises the same contract the Chromium adapter will use.

---

## Performance

KryptonUI runs on the browser's UI thread, the same thread Chromium uses to route input to web pages. **If the sidebar takes 20 ms, typing in a page stalls for 20 ms.** Performance is a correctness requirement here, not a later optimisation.

### Budgets

| What | Target | Hard limit |
|---|---|---|
| One render (layout + presenter + native reconcile) | ≤ 1 ms typical | 4 ms (logged as a warning above this) |
| Renders per host update burst | 1 per UI-loop turn | never one per call |
| `kr_ui_create` to first frame (warm) | ≤ 100 ms | measure and record |
| Memory per tab in the UI | a few hundred bytes plus its favicon | no per-tab native allocations on hot paths |
| Idle CPU | 0 (no timers, no polling) | 0 |

These are targets, and the numbers come from measurement. When a change moves them, say so in the change description.

### Rules

1. **Push, never poll.** The UI only reacts to calls from the host. No timers watch state.
2. **Incremental updates.** Tabs arrive as inserted, updated, moved and removed calls. The full list is never re-sent.
3. **Coalesce.** The Store marks what's dirty, and the Shell renders at most once per UI-loop turn, however many calls arrived.
4. **Borrow, don't copy.** View models hold `std::string_view` and `std::span` that borrow from the Store, valid for the duration of `Render`. The Store owns the data.
5. **Reuse allocations.** The presenter keeps its vectors between renders (`clear()`, not new vectors). No `std::function` on hot paths.
6. **Reconcile by key.** Platform views keep one native element per id and update only properties that changed. They never rebuild the tree on render.
7. **Convert images once.** Favicons are converted to native bitmaps once per id, cached, and freed on `drop_image`.
8. **Let the compositor animate.** Hover, press and reveal animations run in WinUI's composition layer or Core Animation, never in a per-frame UI-thread loop.
9. **Create rare surfaces lazily.** The command bar and menus are built on first use. Startup builds only the sidebar.
10. **No I/O on the UI thread.** The module reads no files and makes no network calls. The only exception is the one-time runtime bootstrap.
11. **Virtualise long lists.** The tab list must stay flat in cost from 20 to 2,000 tabs (see the roadmap).
12. **The browser must not build two UIs.** When the module is active, Krypton must not create Helium's tab strip or toolbar.

### Measuring

- Every synchronous render is timed (layout calculations, presenter and native reconcile). This does not include deferred XAML measure/arrange or GPU composition. Renders over budget are reported to the host's log at warning level; set `KR_UI_STATS=1` to also log a summary every 120 renders. Detailed first-render tracing is separately enabled by `KR_UI_PROFILE=1`; leave it disabled for render comparisons.
- `kr_preview --tabs 2000` stress-tests the tab list.
- `KR_UI_STATS=1` with `kr_preview --tabs 2000 --smoke` drives 128 explicit tab activations and prints a render summary; ordinary preview mode does not install a polling timer.
- For Chromium-hosted runs, record a Perfetto trace and look for long tasks on `CrBrowserMain`.

---

## Idiomatic code

Shared behaviour belongs in commonMain. Native look and feel belongs in the platform layer, written the way that platform expects. Don't force one platform's style onto another.

### commonMain: modern, plain C++23

- **Value types and RAII.** Ownership goes through `std::unique_ptr`. No raw `new`/`delete`, no manual refcounting.
- **Errors are values.** Use `std::expected<T, Error>` (`kr::Result<T>`). commonMain doesn't throw; exceptions are reserved for real bugs in tests.
- **Borrow with `std::string_view` and `std::span`.** Own with `std::string` and `std::vector`.
- **Strong types.** `enum class` with flag helpers. Ids are distinct types, so a `TabId` can't be passed where a `SpaceId` is expected.
- **Attributes:** `[[nodiscard]]` on functions whose result matters, `constexpr` wherever it compiles, `noexcept` on moves and on everything the ABI calls.
- **Inheritance only at the platform seam** (`ShellView`, `ShellViewDelegate`). Everything else is functions and structs.
- **Use ranges and `std::format` where they read better,** but not inside a hot loop if a plain `for` is clearer and cheaper.
- **No platform headers.** No `<windows.h>`, WinRT or Cocoa includes in commonMain, ever.

### windowsMain: idiomatic C++/WinRT and WinUI 3

- **Use projected types by value** (`winrt::Microsoft::UI::Xaml::Controls::Border`), `winrt::make<T>()` for implementations, and `winrt::com_ptr` for classic COM. No WRL, no raw `AddRef`/`Release`.
- **Event handlers use `winrt::auto_revoke`,** with the revoker stored in the object the handler captures, so it unregisters exactly when that object dies. Async callbacks that can outlive the view capture a weak reference, never a bare `this`.
- **`winrt::hresult_error` is caught at the boundary** (in `ShellView` methods and in the bootstrap) and turned into `kr::Error`. Nothing throws into commonMain or across the ABI.
- **Build the UI in code with small factory functions,** not the XAML compiler, so the build stays in CMake. Brushes and styles derived from tokens are created once and cached.
- **Behave like Windows:** Segoe Fluent Icons, Fluent motion timings, Snap Layouts on the maximise button, high-contrast and text-scaling support.

### macosMain (later): idiomatic SwiftUI

- **Swift imports `abi.h` directly** through a module map. View state is `@Observable`, fed from the same contract.
- **Behave like macOS:** SF Symbols, native traffic lights, vibrancy materials. Don't port Windows idioms.

### Style

- `.clang-format` (Chromium-based). Run it on every changed C++ file.
- **Naming:**
  - types and functions: `PascalCase`
  - variables: `snake_case`
  - members: `snake_case_`
  - constants: `kPascalCase`
  - files: `snake_case.hpp/.cpp`
  - namespaces: `kr`, `kr::platform`, `kr::design`, plus `kr::win` and `kr::headless` inside platform code
- **Comments explain why, not what.**

---

## Getting started

### Requirements (Windows)

- Visual Studio 2026 (MSVC 19.5x) with the C++ desktop workload. clang-cl works too.
- CMake ≥ 3.28, Ninja, Python 3.
- Windows SDK 10.0.26100.
- Windows App Runtime 2.7 (framework package `Microsoft.WindowsAppRuntime.2`, version 2.7.0.0 or later), matching Windows App SDK 2.7.0. The module is framework-dependent: it bootstraps the installed runtime at startup.
- Windows 10 1809 (build 17763) or later to run.

### Build

```powershell
# Enters the Visual Studio developer environment for you.
pwsh tools/dev.ps1 configure
pwsh tools/dev.ps1 build           # Debug by default; -Config Release
pwsh tools/dev.ps1 test
pwsh tools/dev.ps1 preview
```

Or by hand, from a *Developer PowerShell for VS*:

```powershell
cmake --preset windows
cmake --build --preset windows-debug
ctest --preset windows-debug
.\out\build\windows\bin\Debug\kr_preview.exe
```

The first configure downloads five pinned NuGet packages into `.deps/` and generates C++/WinRT headers once, including Foundation metadata used by WinUI resource management. Later configures reuse them.

For the production UI's maximum-optimization experiment, use the separate
`release-max` profile. It requires the prepared sibling `../Krypton` tree and
uses its exact `clang-cl.exe` and `lld-link.exe`, including LLD's library mode.

```powershell
pwsh tools/dev.ps1 configure -Preset release-max
pwsh tools/dev.ps1 build -Preset release-max
```

This builds only `kr_shell`, with tests and preview disabled, into
`out/build/release-max/bin/Release/krypton_ui.dll`. Its shared and native C++
code uses `-O3`, ThinLTO, level-3 link optimization/code generation, function
and data sections, cold-code outlining and ExtTSP block placement. It reuses
the pinned SDK and `.deps/` cache; existing profiles keep their settings.
`KR_RELEASE_MAX_SYMBOLS` defaults to `ON` within this profile, producing a
matching `krypton_ui.pdb` with line tables for native crash symbolication.
Keep the PDB with its exact DLL; it is uploaded separately from the runtime.
Floating-point behavior and the CPU instruction-set baseline are preserved.
This profile has no workload PGO data, so its runtime benefit must be measured.

The CMake project version independently versions `krypton_ui.dll`; Windows embeds
it in the DLL's file and product version resources. UI-only installer refreshes
can update this version and stage the Release runtime without changing Chromium's
browser version or rebuilding Chromium. KryptonUpdater can package that runtime
as a manual same-version repair installer; automatic updates still require a
strictly newer browser version.

### Without a desktop (CI, Linux, macOS)

```bash
cmake --preset headless
cmake --build --preset headless
ctest --preset headless
```

This builds commonMain and runs commonTest against the headless actuals.

For repeatable screenshots of the running browser, use
`python tools/capture_browser.py out/screenshots/result.png`. The default crop
matches the 822 × 571 reference image; `--framing window` captures an entire
1280 × 800 browser. See [browser screenshots](docs/browser-screenshots.md) for DPI,
custom framing, and menus.

## Preview app

`kr_preview` loads `krypton_ui.dll` through `abi.h`, exactly as Chromium will. `MockBrowser` provides spaces, tabs, favicons, suggestions and menus.

For a blank screenshot page, enter `krypton://blank` in the address field. Its
tab and window title are **Krypton**. The page paints only its theme background,
without the fixture title, URL, instructions, or shortcut text.

| Option | Effect |
|---|---|
| `--module <path>` | Load a specific `krypton_ui.dll` |
| `--dark` / `--light` | Force the theme |
| `--system` | Follow the system color scheme |
| `--layout sidebar\|toolbar\|collapsed` | Select one of the three layouts |
| `--compact sidebar\|toolbar\|both` | Enable compact mode with a hide target |
| `--sidebar-right` | Put the tab sidebar on the right |
| `--no-state` | Ignore and do not write saved preview appearance |
| `--tabs <n>` | Add *n* extra tabs (stress test) |
| `--onboarding` | Open native onboarding; implies `--no-state` |
| `--onboarding-step ignition\|shape\|color\|import\|search\|privacy\|default\|ready` | Open a particular onboarding moment; implies `--no-state` |
| `--screenshot <file.png>` | Save a screenshot once the UI settles, then exit |
| `--smoke` | Run 128 explicit tab activations, then exit (or capture a screenshot) |
| `--smoke-modes` | Also exercise layouts, compact targets, sidebar sides, schemes and fullscreen |
| `--exit-after <milliseconds>` | Exit after a one-shot automation delay |

| Key | Action |
|---|---|
| Ctrl+L | Edit current page URL (attached; source change awaiting build) |
| Ctrl+T | Universal launcher |
| Ctrl+Shift+T | Reopen closed tab |
| Ctrl+W | Close the active tab |
| Ctrl+N / Ctrl+R | New preview window / reload |
| Ctrl+H / Ctrl+J | History / downloads fixture pages |
| Ctrl+Alt+C / Ctrl+Alt+S | Toggle compact mode / collapsed sidebar |
| F11 / Escape | Toggle fullscreen / leave fullscreen |
| Ctrl+Shift+R | Restart the preview with a fresh copy of the module |

**Live reload:** the preview loads a shadow copy of the DLL, so you can rebuild while it runs. A background worker waits for kernel directory notifications and restarts the process after the built DLL changes. XAML can't be unloaded from a process, so a restart is the reliable way to reload. The normal preview has no polling timer; `--smoke`, screenshot and timed-exit modes use bounded automation timers.

**Appearance:** right-click the sidebar or toolbar for layout, compact-mode and theme menus. The Settings and theme buttons expose the same choices. Preferences are stored at `%LOCALAPPDATA%\KryptonUI\preview-appearance.txt`; reads, coalesced writes and atomic replacement run on a sleeping worker. Explicit command-line options take precedence over saved preferences. Smoke modes always disable saved state.

## Tests

`commonTest` covers everything that doesn't need pixels:
- the Store's update rules;
- the Arc layout maths;
- the presenter's sections and states;
- render coalescing;
- the ABI bridge, driven through `abi.h` with a recording browser, including old-host compatibility through `struct_size`.

Fixture tests drive context-menu commands, schemes and workspace presets through the C ABI. Windows persistence tests verify background delivery, save ordering, restart barriers and malformed-file rejection without starting XAML.

Tests run against `headlessMain`, which records view models and runs posted tasks on demand.

```powershell
pwsh tools/dev.ps1 test                         # all
.\out\build\windows\bin\Debug\kr_shell_tests.exe Layout   # filter by name
```

## Design tokens

Every colour, radius, spacing, size, animation timing and font comes from [`design/tokens.json`](design/tokens.json). The build runs [`tools/gen_tokens.py`](tools/gen_tokens.py) to produce `krypton/ui/design/tokens.generated.hpp`, and commonMain exposes it as `kr::design::kTokens`. Platform code turns tokens into native brushes and fonts once.

To restyle, edit the JSON. Never hard-code a colour or size in UI code.

## The contract (`abi.h`)

The browser pushes state through `KrShellUI`; KryptonUI sends intents through
`KrBrowser`. Both sides use the plain C header. Every call runs on the UI thread;
strings and buffers are borrowed for that call and copied when retained.

[ABI v2](docs/abi-v2.md) adds size headers to payloads and byte strides to arrays,
including nested menus. Both sides must rebuild against version 2. Callback
slots remain optional and capacity-checked; version 1 modules/hosts are rejected.
Fixed value types such as `KrRect` and `KrStr` cannot grow without another bump.

`set_window_state` reports changed page bounds synchronously while native
rendering remains deferred and coalesced. The optional `unhandled_key` intent
receives native accelerator fallback from the module's input surfaces.
`fixtures/MockBrowser` exercises the same contract as the future browser adapter.

## Integrating with Krypton

The companion Krypton adapter keeps presentation and layout behavior here;
browser observers and command execution live in its own adapter files. The
host integration loads the module, checks `kr_ui_is_supported`, creates the UI,
pushes initial state once, then sends incremental changes. It applies page bounds
and supplies native popup anchors. Browser commands should defer mutations by
one task to avoid observer reentrancy during UI input.

[Windows input/frame integration](docs/windows-host-integration.md) is owned by
the module: a per-thread message hook, cached drag/resize hit testing and native
caption customization. The preview uses a custom client frame and forwards no
messages or drag regions. Existing ABI slots remain for compatibility.

Call `destroy` before tearing down each host window. After the final shell is
destroyed and the host is permanently exiting its UI thread, call the optional
`kr_ui_shutdown` export to close the XAML manager and drain a dispatcher created
by the module. A host-owned dispatcher keeps its own lifecycle. This shutdown
is terminal; the one XAML Application remains process-owned and the DLL cannot
be safely unloaded. Ordinary window closes must still permit new windows.

The adapter and eventual browser seam patch remain to be implemented against
the host source. Native visual/input acceptance remains with the user.

## Adding a platform

1. Create `modules/shell/src/<platform>Main/` and implement the three `kr::platform` actuals plus a `ShellView`.
2. Create `modules/preview/src/<platform>Main/` with a host window that loads the module through `abi.h`.
3. Teach `tools/gen_tokens.py` to emit the platform's token format if it's not C++ (Swift for macOS).
4. Make `ctest` pass and capture a preview screenshot.

commonMain doesn't change. If it has to, the abstraction is wrong. Fix the abstraction, not the platform.

## Roadmap

- Favorites tile layout, action progress and maximize hover integration.
- Custom hex color input and transparent system backdrops in the theme editor.
- Real Mica and Acrylic backdrops, matching Krypton's Windows materials work.
- Token hot-reload in the preview without a restart.
- macOS: SwiftUI module and preview host.
- Krypton-side adapter and hook patches.

## License

Except where a file or directory states otherwise, KryptonUI's original code is
licensed under the GNU General Public License, version 3. See [LICENSE](LICENSE).
Third-party code and assets retain their own licenses and notices; see
[CREDITS.md](CREDITS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
