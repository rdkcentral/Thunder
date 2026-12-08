# Thunder Release Notes R4.4.9

## Introduction

This document describes the changes introduced in Thunder R4.4.9 (compared to the R4.4.8 release).

The changes described here are present on the [R4_4-RDK branch](https://github.com/rdkcentral/Thunder/tree/R4_4-RDK) and represent all commits since the R4.4.8 release notes ([#2343](https://github.com/rdkcentral/Thunder/pull/2343)), see the [compare view](https://github.com/rdkcentral/Thunder/compare/ce5f8fb9a...R4_4-RDK).

---

## Thunder

### Features

#### Feature: Configurable Watchdog for the ResourceMonitor and the WorkerPool

A new `Core::WatchDog` module (`Source/core/WatchDog.h/.cpp`) has been added. It runs a single supervising thread to which `Core::IWatchable` objects register. Two built-in users are provided: the `ResourceMonitor` (stuck callback detection) and the Thunder `WorkerPool` (no progress while workers are occupied or accepted work is outstanding).

When a watchdog expires, Thunder either logs the expiry or, if configured, aborts so a core dump of the stalled state can be collected.

The watchdogs are compiled in with CMake options and are **disabled by default**, both at build time and at run time:

| CMake option | Default | Effect |
|---|---|---|
| `THUNDER_CORE_RESOURCE_MONITOR_WATCHDOG` | `OFF` | Compiles in watchdog supervision of the ResourceMonitor. |
| `THUNDER_CORE_WORKERPOOL_WATCHDOG` | `OFF` | Compiles in watchdog supervision of the WorkerPool. |
| `RESOURCE_MONITOR_WATCHDOG_TIMEOUT` | `0` | Default of the generated config (ms, `0` disables it). |
| `RESOURCE_MONITOR_WATCHDOG_ABORT` | `OFF` | Default of the generated config: abort on expiry. |
| `WORKERPOOL_WATCHDOG_TIMEOUT` | `0` | Default of the generated config (ms, `0` disables it). |
| `WORKERPOOL_WATCHDOG_ABORT` | `OFF` | Default of the generated config: abort on expiry. |

The `RESOURCE_MONITOR_WATCHDOG_*` and `WORKERPOOL_WATCHDOG_*` options are only available when the corresponding `THUNDER_CORE_*_WATCHDOG` option is on.

When compiled in, the watchdogs can also be set in the Thunder configuration file:

| Config option | Type | Default | Description |
|---|---|---|---|
| `resourcemonitorwatchdogtimeout` | integer | `0` | ResourceMonitor callback timeout in milliseconds. `0` disables it. |
| `resourcemonitorwatchdogabort` | bool | `false` | Abort WPEFramework when the ResourceMonitor watchdog expires; otherwise log the expiry. |
| `workerpoolwatchdogtimeout` | integer | `0` | WorkerPool no-progress timeout in milliseconds. `0` disables it. |
| `workerpoolwatchdogabort` | bool | `false` | Abort WPEFramework when the WorkerPool watchdog expires; otherwise log the stall. |

Unit tests for the watchdog, the ResourceMonitor and the WorkerPool watchdog were added, and the option documentation was added to `docs/introduction/config.md`.

---

### General bug fixes

#### Fix: ABBA deadlock between `RPC::Administrator` and `ProxyStub::UnknownProxy`

Backport of Thunder PR [#1602](https://github.com/rdkcentral/Thunder/pull/1602). A deadlock was possible when one thread held the `RPC::Administrator` lock and waited for the lock of a proxy, while another thread held the proxy lock and called into the Administrator. A consistent lock order is now enforced:

- The `RPC::Administrator` lock is always taken before the lock of a proxy.
- A proxy never calls into the Administrator while holding its own lock (`RemoteInterface`, `Interface`, `Complete(impl, id, how)`).
- The channel passed in by a proxy is validated by the Administrator under its own lock (`ProxyInstance`, `AddRef`, `Release`, `RegisterInterface`, `UnregisterInterface`).
- `RegisterUnknown`/`UnregisterUnknown` were split (callee locked), `Invalidate`/`LinkId`/`QueryInterface` are now private and for the Administrator only, and the stubs/factories administration uses `std::unordered_map`.

#### Fix: Plugin registration (`PluginHost::PluginSmartInterfaceType`) is now synchronous by default

`PluginSmartInterfaceType::Open()` (`Source/plugins/Types.h`) gained an `OpenMode` parameter (`SYNCHRONOUS`, `ASYNCHRONOUS`). The default is now **`SYNCHRONOUS`**: the registration with the plugin is done in the context of the `Open()` call instead of being submitted as a worker pool job. `ASYNCHRONOUS` restores the previous behaviour. Also, the shell is now unregistered before the administration lock is taken in the monitor, preventing a lock inversion.

#### Fix: `WorkerPool` `Revoke()` of a job from within a worker

`Core::ThreadPool::Revoke()` skipped waiting for any job when called from a worker thread, even if that worker was not running the job being revoked. It now only skips the wait if the calling worker is actually executing that job (new `Minion::IsExecutingJob()`); otherwise the revoke continues and waits for the job as expected.

#### Fix: Deadlock/recursion when reporting on lock wait times

`Core::CriticalSection::Lock()` reports a warning when waiting too long for a lock. The reporting itself takes locks (in `WarningReporting` and the Messaging unit), which could result in recursion/deadlock. A new `CriticalSection::RawLock()` (plain lock without duration reporting) was introduced and is used internally by `WarningReportingControl` and `MessageUnit` when determining output targets. A unit test for the external output routing of lock warnings was added.

---

### Improvements

- **COM-RPC timeout diagnostics:** the message logged for a COM-RPC timeout now contains the process name of the remote process in addition to its PID (`RemotePid: <pid> ProcessName: <name>`), making it easier to identify the unresponsive plugin process.
- **Default Messaging configuration:** `WPEFramework.conf.in` no longer enables `Information`/`Warning` tracing for the specific modules `Plugin_PluginInitializerService`, `Plugin_LocationSync` and `Plugin_Messenger`. Instead, generic `Information` and `Warning` tracing categories are enabled (for all modules), so all helpers and plugins route their messages through Thunder Messaging.
- **Build:** the minimum required CMake version has been raised to **3.15** (top level, `cmake/config.cmake`, `FindGBM`, `FindLibCRUN`, `FindMemcr`, `localtracer`, `privilegedrequest` and `PluginActivator`).
- **Cleanup:** the debug-only `WATCHDOG_ENABLED` define in `SocketPort.cpp` was removed.
- **Version:** the Thunder (WPEFramework) version was updated to 4.4.9 (`VERSION_PATCH` in `CMakeLists.txt` and `PluginHost::Patch` in `Source/WPEFramework/Module.h`).

---

### Deprecations

None.

---

### Breaking Changes

- **`PluginSmartInterfaceType::Open()` is synchronous by default.** Code relying on the registration being completed later (asynchronously) from a worker pool job must pass `OpenMode::ASYNCHRONOUS`. See above.
- **COM-RPC (`RPC::Administrator` / `ProxyStub::UnknownProxy`) internals changed.** Some members of `IUnknown.h` / `Administrator.h` are now private or were split (e.g. `Invalidate`, `LinkId`, `QueryInterface`, `RegisterUnknown`/`UnregisterUnknown`). Public interface signatures remain unchanged, but any out-of-tree code that used these internals must be updated. Thunder and plugin libraries should be rebuilt against R4.4.9.

Other than the items above, Thunder R4.4.9 does not introduce breaking changes relative to R4.4.8. The new watchdogs are disabled by default.

---

## Commits included

| Commit | Description |
|---|---|
| [64a13f568](https://github.com/rdkcentral/Thunder/commit/64a13f568) | Backport RawLock ([#2355](https://github.com/rdkcentral/Thunder/pull/2355)) |
| [a68c23081](https://github.com/rdkcentral/Thunder/commit/a68c23081) | Adding Processname along with PID ([#2353](https://github.com/rdkcentral/Thunder/pull/2353)) |
| [e7795794f](https://github.com/rdkcentral/Thunder/commit/e7795794f) | RDKEMW-27440: Route entservices-helpers through Messaging ([#2352](https://github.com/rdkcentral/Thunder/pull/2352)) |
| [f1b504ea1](https://github.com/rdkcentral/Thunder/commit/f1b504ea1) | New Watchdog module in Core; ResourceMonitor and WorkerPool gain configurable watchdog ([#2359](https://github.com/rdkcentral/Thunder/pull/2359)) |
| [77de35b9f](https://github.com/rdkcentral/Thunder/commit/77de35b9f) | Turn Watchdog off by default |
| [39cd5b3f8](https://github.com/rdkcentral/Thunder/commit/39cd5b3f8) | Updating WPEFramework version |
| [cdd13715a](https://github.com/rdkcentral/Thunder/commit/cdd13715a) | Backport of Thunder PR 1602: resolve the ABBA deadlock between RPC::Administrator and ProxyStub::UnknownProxy ([#2356](https://github.com/rdkcentral/Thunder/pull/2356)) |
| [482bdc8ea](https://github.com/rdkcentral/Thunder/commit/482bdc8ea) | Updating minimum cmake version required to 3.15 |
| [491986d34](https://github.com/rdkcentral/Thunder/commit/491986d34) | Sync plugin registration by default / Revoke fix ([#2378](https://github.com/rdkcentral/Thunder/pull/2378)) |
