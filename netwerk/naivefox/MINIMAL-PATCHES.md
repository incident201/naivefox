# NaiveFox minimization-only Firefox patch inventory

NaiveFox is a research project created entirely with AI. This covers all
project-specific code and documentation; upstream dependencies retain their
original authorship and licenses.

This is the refresh checklist for changes carried only by
`naivefox-full-source`. The shared NaiveFox integration patches are catalogued
in `UPSTREAM-PATCHES.md`.
Do not record transient commit SHAs or measured results here; reports and Git
history provide that evidence.

For every Firefox refresh, inspect each listed area even when Git reports no
textual conflict. Prefer an upstream-supported lean path when one becomes
available, and remove the downstream guard instead of preserving it by habit.

| ID | Minimal contract | Primary refresh watchpoints | Required focused gates |
|---|---|---|---|
| `NF-UPSTREAM-010` | Keep real parent-process Necko channel creation while excluding browser loading-node, cache, and dictionary services. | `netwerk/base/nsNetUtil.cpp`, `RequestContextService.cpp`, `netwerk/protocol/http/nsHttpChannel.cpp`, `nsHttpHandler.cpp` | Direct HTTPS fetch; H2/H3/Auto CONNECT; profile and staged startup. |
| `NF-UPSTREAM-011` | Supply only the Windows file, DNS, event-loop, IPC, locale, shutdown, and packaging glue needed by the single-process app. | `mozconfig-windows-x86_64`, `app.mozbuild`, Windows branches under `ipc`, `mozglue`, `netwerk`, `security`, and `xpcom` | Cross-build; PE/package audit; native Windows runtime, H2/H3, config, lifecycle churn, and Unicode logging. |
| `NF-UPSTREAM-012` | Remove GTK/GDK/Cairo/Pango/ATK/X11 linkage from the headless Linux library while retaining the GLib event loop. | `toolkit/library/moz.build`, `ipc/chromium/src/base/message_pump_glib.cc`, `caps/BasePrincipal.*` | Dynamic dependency audit; staged runtime; H2/H3/Auto and listener suites. |
| `NF-UPSTREAM-013` | Export HarfBuzz public types without compiling the font-shaping implementation. | `app.mozbuild`; HarfBuzz public header names used by Unicode code | Link-input audit; Unicode/network startup smoke. |
| `NF-UPSTREAM-014` | Exclude unused Abseil and profiler unwinder/Breakpad implementation edges. | `caps/moz.build`, `toolkit/library/moz.build`, profiler declarations, `app.mozbuild` | Link-closure assertions; startup/shutdown; network integration. |
| `NF-UPSTREAM-015` | Replace the full profiler and JsonCPP dependency path with the project compatibility ABI. Rust crates that record profiler markers, such as `gecko_tracing`, expose them behind a default `profiler` feature that the product root disables. | `core/ProfilerNaiveFoxStub.cpp`, `core/moz.build`, profiler public ABI and Rust marker bindings, `xpcom/rust/gecko_tracing` | `tools/verify-shims.py`; link-closure assertions; startup/shutdown. |
| `NF-UPSTREAM-016` | Preserve the trailing EOF byte required by the Rust preferences parser on the lean unknown-size stream path. | `modules/libpref/Preferences.cpp` and parser buffer ownership changes | Persistent, temporary, absent-home, repeated-startup, and config preference tests on Linux and Windows. |
| `NF-UPSTREAM-017` | Generate only retained Glean schemas and own the target-correct Rust feature closure; product telemetry remains disabled. | Glean mozbuild/parser inputs, Necko/Neqo/NSS Cargo manifests, `Cargo.lock` | Linux/Windows Cargo closure, generated-header audit, H2/H3/Auto networking. |
| `NF-UPSTREAM-018` | Use an isolated NaiveFox Rust workspace and product ping root rather than Firefox-wide incidental feature ownership; explicitly link `mozglue-static` and propagate `MOZ_MEMORY` so Rust/C++ share GeckoAlloc. | root and toolkit Rust manifests, `python/mozbuild/mozbuild/rust_commands.py` (workspace-hack feature), mozbuild emitter, Glean parser, `mozglue/static/rust` allocator | Deterministic metadata on all targets; clean standalone build; closure report consistency; staged `--runtime-smoke` nested-array ownership probe; live Windows H3. |
| `NF-UPSTREAM-019` | Declare Winsock support at the Neqo crate that directly consumes it. | `netwerk/socket/neqo_glue/Cargo.toml` and upstream `winapi`/socket feature changes | Windows Cargo resolution and cross-link; native H3/UDP acceptance. |
| `NF-UPSTREAM-020` | Export SpiderMonkey public headers needed by retained types while suppressing the JS engine and satisfying only the narrow compatibility ABI. | `js/src/moz.build`, `js/src/frontend/Stencil.cpp`, `SpiderMonkeyCompat.cpp`, JS public headers | Closure contains no `js_static`, frontend, Wasm, or execution objects; startup and networking suites pass. |
| `NF-UPSTREAM-021` | Let the test-enabled NaiveFox graph use Mozilla gtest without linking browser FOG/XRE startup. Ordinary Firefox gtest remains unchanged. | `testing/gtest/mozilla/GTestRunner.cpp`, `NaiveFoxRunner.cpp`, `core/moz.build` | `mach gtest 'NaiveFoxTunnelSessionLifecycle.*'` on the test-enabled minimal graph. |
| `NF-UPSTREAM-022` | Retain the native NDK/Bionic pieces needed by the Android ARM64 NaiveFox product while excluding GeckoView, JNI/Java application services, and browser/mobile graph edges. Native DNS resolver enumeration that requires Java returns an empty list, so DDR verification fails closed. | Exact existing-Firefox file set below. | Clean Android configure/build/stage; dependency and four-symbol export audit; static harness; online-device H2/H3 embedded startup, traffic, stop, and XPCOM shutdown. |
| `NF-UPSTREAM-026` | Keep upstream Necko, NSS and XPCOM changes buildable in the lean process without enabling DOM actors or browser services. | Firefox files and in-process IPDL records listed in `UPSTREAM-PATCHES.md`; product `PWebTransport.h`; `app.mozbuild` exports. | Schema checks in `verify-shims.py`; three-target product builds and closure; staged Linux, H2/H3 and certificate checks; native Windows and Android runtime. |
| `NF-UPSTREAM-027` | Answer Unicode property queries from ICU4X when ICU4C is excluded. A new upstream ICU4C-only query gets a lean equivalent or an explicit unsupported result recorded in `KNOWN-ISSUES.md`. | `intl/components/src/UnicodeProperties.h`, `intl/icu4x_unicode_glue`, `netwerk/dns/nsIDNService.cpp` callers | Closure contains `icu4x_unicode_glue` and no ICU4C objects; IDNA and locale startup smoke; shim and closure assertions. |

## Profile-keystore exclusion

`NF-UPSTREAM-016` in `UPSTREAM-PATCHES.md` owns the lean cache-encryption
boundary in `netwerk/cache2/CacheCrypto.cpp`. Review it together with the
`toolkit/toolkit.mozbuild` Lockstore/MLS exclusion and native CacheFile fail-closed
handling whenever upstream changes cache key initialization. Cache encryption
is unsupported without the profile keystore; enabling its preference must not
silently permit plaintext persistence.

## NF-UPSTREAM-022 Android native target watchpoints

The exact existing Firefox files carried for this target are:

```text
config/recurse.mk
intl/locale/android/OSPreferences_android.cpp
ipc/chromium/moz.build
ipc/chromium/src/base/message_loop.cc
memory/mozalloc/mozalloc_abort.cpp
mozglue/moz.build
netwerk/base/Tickler.h
netwerk/base/nsIOService.cpp
netwerk/base/nsIOService.h
netwerk/base/nsSocketTransport2.cpp
netwerk/dns/nsHostResolver.cpp
netwerk/dns/PlatformDNSAndroid.cpp
netwerk/protocol/http/nsHttpChannel.cpp
netwerk/protocol/http/nsHttpHandler.cpp
netwerk/protocol/res/nsResProtocolHandler.cpp
netwerk/protocol/res/nsResProtocolHandler.h
netwerk/system/android/moz.build
netwerk/system/android/nsAndroidNetworkLinkService.cpp
python/mozbuild/mozbuild/config_status.py
security/manager/ssl/EnterpriseRoots.cpp
security/manager/ssl/TLSClientAuthCertSelection.cpp
security/manager/ssl/nsNSSCertificateDB.cpp
security/manager/ssl/nsNSSIOLayer.cpp
toolkit/moz.configure
xpcom/base/nsConsoleService.cpp
xpcom/base/nsSystemInfo.cpp
xpcom/base/nsSystemInfo.h
xpcom/components/ManifestParser.cpp
xpcom/io/nsLocalFileUnix.cpp
xpcom/threads/MozPromise.h
```

`netwerk/moz.build` remains owned by `NF-UPSTREAM-001`, and
`toolkit/library/libxul-naivefox.symbols` remains owned by
`NF-UPSTREAM-004`; they are intentionally not duplicated in this list.

Refresh obligations:

- every fallback or graph exclusion stays scoped to the NaiveFox Android
  product, and ordinary Firefox/GeckoView Android behavior stays unchanged;
- the retained path uses Mozilla's NDK/Bionic facilities without linking Java,
  JNI application wrappers, Gradle, GeckoView, mobile application, or browser
  resources into the measured closure;
- Android services unavailable without Java, including enterprise-root import,
  platform client-certificate signing, permission UI, and network metadata,
  remain unavailable or conservative. NSS certificate and hostname validation
  must never be weakened;
- clean Android configure/build/stage, resolved ELF `DT_NEEDED`, and the exact
  four-symbol C ABI are mandatory. The static NDK harness is a build gate, not
  device acceptance; H2 and H3 traffic plus cross-thread stop and crash-free
  XPCOM shutdown must run with the staged ARM64 runtime on an online device;
  an x86_64 emulator with a verified ARM64 native bridge is accepted as
  documented in `MINIMAL.md`;
- Linux and Windows product builds, integration suites, and staged-runtime
  verification remain unchanged.

Project-owned shims are reviewed separately in `SHIMS.md`. Source-export
discovery and report mechanics are maintenance tooling, not Firefox patches;
their reproducible workflow is in `MINIMAL.md`.
