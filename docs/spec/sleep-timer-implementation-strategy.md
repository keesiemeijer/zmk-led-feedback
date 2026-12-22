# Sleep-timer implementation strategy

## Purpose and scope

Implement the [sleep-timer rewrite](sleep-timer.md) in stages. The approved behavior is now
incorporated into the authoritative [main specification](spec.md); this document records
implementation, validation, and stage results.

The goal is a simpler module with one coherent set of warning and sleep rules. Backward compatibility is not required: remove obsolete boot-window and layer-only timeout logic and configuration rather than maintaining compatibility paths. Retain the specified user-facing features, rendering, hooks, and validation where applicable. The rewrite was incorporated into the main spec after implementation and verification, with outstanding hardware limitations recorded.

Each stage has a gate. Add or adapt focused tests alongside the behavior, and resolve failures before proceeding. If implementation reveals a behavior conflict or an unanswerable design choice, record it at the bottom of the rewrite spec and resolve it before treating that behavior as settled.

## Existing implementation and test infrastructure

- At the baseline, `src/warning_state.c` and `src/warning_state.h` implemented the 20-second boot window, connection priority, and a latched battery warning. Rewrite or simplify the existing decision logic rather than running old and new paths together.
- `src/led_feedback.c` owns connection and battery event handling, strip writes, warnings, layer and battery display work, brightness, display on/off, and the layer-only inactivity timer. Its current position-event listener is conditional on layer timeout; the new sleep timer must work even when layer feedback is disabled.
- `Kconfig` and `CMakeLists.txt` define and validate the existing configuration. The timeout must become module-wide, default to one minute, accept `0-60` whole minutes, and remain available independently of layer feedback.
- `tests/warning-state` builds the decision engine and the simulated runtime in `tests/warning-runtime`. The runtime fixture compiles the actual module handler with fake Zephyr events, work, clock, and LED output. Update or replace obsolete boot-only cases with tests of the new behavior; do not simply remove regression coverage for retained features.
- `tests/config-validation` checks module CMake validation on the host. `tests/firmware-build/validate_config.sh` and `.github/workflows/firmware-build.yml` exercise actual ZMK configuration and firmware builds. A host test or a successful build alone does not establish physical LED behavior.
- `~/github/zmk-build-workspace` is the available West workspace. Its ZMK checkout was identified as v0.3 by source inspection; recheck the revision and toolchain when running the stages. Use separate build output directories and do not overwrite the workspace, its configuration, or the user's paired-device settings.

## Stage 0: Baseline and integration boundary

1. Check the branch and worktree; preserve the separate rewrite spec and any unrelated changes. Record the current host-test results and a representative ZMK firmware build, or record the unavailable prerequisite and failure.
2. Trace the existing warning engine, connection callbacks and initial connection state, peripheral battery cache, position and layer listeners, work cancellation, display arbitration, and strip locking. Identify which code and tests are obsolete and which rendering, mappings, hooks, and behavior bindings must remain.
3. Confirm that ZMK v0.3's cached peripheral battery getter and its configuration are usable from the module. Battery reports may be unavailable or processed late. Decide during implementation whether to use that getter or retain the existing cache; either approach must use the latest available reading at the actual one-time check.
4. Record the actual initialization and scheduling boundaries, including connection callbacks racing with initialization, listener registration when layer feedback is off, and the order in which the position event and its layer/behavior actions are processed. Do not assume a keycode event captures layer or modifier presses.

Run the existing host fixtures from the module root:

```sh
cmake -S tests/config-validation -B build/config-validation
ctest --test-dir build/config-validation --output-on-failure
cmake -S tests/warning-state -B build/warning-state
cmake --build build/warning-state
ctest --test-dir build/warning-state --output-on-failure
```

For the local ZMK build, use the existing West workspace with the test dongle configuration and a fresh output directory. The following is an option if Docker and the previously used `zmkfirmware/zmk-dev-arm:4.1-branch` image are available; it mounts the workspace and module read-only and leaves output in the printed directory:

```sh
BUILD_DIR="$(mktemp -d "${TMPDIR:-/tmp}/lf-sleep-build.XXXXXX")"
printf 'Build output: %s\n' "$BUILD_DIR"
docker run --rm --entrypoint sh \
    -v "$HOME/github/zmk-build-workspace:/workspace:ro" \
    -v "$PWD:/module:ro" -v "$BUILD_DIR:/out" -w /workspace \
    zmkfirmware/zmk-dev-arm:4.1-branch -c '
        west build -s /workspace/zmk/app -d /out/firmware -b nice_nano_v2 -- \
            -DZephyr_DIR=/workspace/zephyr/share/zephyr-package/cmake \
            -DZMK_CONFIG=/module/tests/firmware-build/config \
            -DZMK_EXTRA_MODULES=/module -DSHIELD=lf_test_dongle \
            -DCONFIG_ZMK_DISPLAY=n -DCONFIG_ZMK_LED_FEEDBACK_CONNECTION=y \
            -DCONFIG_ZMK_LED_FEEDBACK_BATTERY=y \
            -DCONFIG_ZMK_LED_FEEDBACK_BATTERY_WARNING_LEVEL=15
    '
```

Inspect the generated `.config` as well as the build result. If the image or daemon is unavailable, use an existing compatible West/Zephyr toolchain or report the build as unverified; do not install or modify the shared workspace merely to establish a baseline.

**Gate:** baseline results and limitations are recorded, and the implementation and test boundaries are understood.

### Stage 0 baseline

- The worktree was on `sleep-timer`, with the rewrite spec and this strategy untracked. No existing changes were reverted.
- The host configuration suite passed all 58 tests, and the warning-state/runtime suite passed all 43 tests. Existing CMake `CMP0174` and host-compiler warnings were present.
- A `nice_nano_v2` test-dongle firmware build passed in Docker using the local ZMK v0.3 workspace, with connection warnings, battery feedback, a 15% warning threshold, and layer feedback enabled. The existing `NRF_STORE_REBOOT_TYPE_GPREGRET` deprecation warning was present. The build was not flashed or tested on hardware.
- The existing real-ZMK configuration-validation script passed in Docker against the same workspace.
- The warning engine currently owns boot-deadline and battery-latch state; the runtime owns layer work, LED writes, connection callbacks, and the layer-only timer. The current position listener is nested under layer feedback and the old timeout option, so the new module-wide timer must move outside that dependency.
- ZMK v0.3 exposes `zmk_split_central_get_peripheral_battery_level()` when battery fetching is enabled. Its cache is updated from peripheral battery events; the module currently keeps a separate event-driven cache. The implementation must account for unavailable and not-yet-processed readings.
- ZMK's event manager stops dispatching a position event when a listener captures or handles it. Combo and hold-tap behavior can capture position events. In a separate baseline test-dongle build with the existing layer timeout enabled, ELF symbol order placed the module's position subscriber before ZMK's activity and keymap subscribers. That fixture does not establish ordering or behavior for combo and hold-tap configurations, so those still need verification.

**Stage 0 result:** baseline gate met for host tests, representative firmware compilation, and initial integration-boundary review. Hardware behavior was not tested.

## Stage 1: Configuration and module-wide activity

1. Replace `CONFIG_ZMK_LED_FEEDBACK_LAYER_INACTIVITY_TIMEOUT_MINUTES` with a clearly named module-wide sleep timeout, for example `CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES`. Remove the old option and its layer-only validation and boot-gating logic without an alias. Update Kconfig help and CMake validation.
2. Implement timer initialization, disabled value `0`, default `1`, and bounds `0-60`. The timer is independent of layer, connection, and battery feature selection. Reject invalid configured values at build time instead of silently substituting a value; verify actual Kconfig behavior as well as host validation.
3. Subscribe to the appropriate position/key-down events whenever sleep is enabled, including when layer feedback is off. Key-downs, including modifier-only and layer keys, reset the timer; releases, programmatic layer changes, connection and battery events, and scheduled work do not. Position-event handling must not consume the waking key's normal behavior. Verify captured combo and hold-tap events and actual subscription order with a real ZMK fixture; direct calls to a fake listener alone cannot establish event delivery.
4. Represent sleep separately from the user's display-on/off setting. Start at module initialization, continue the timer while manually off, and let a keypress wake feedback without implicitly turning a manually off display on. Handle stale timeout work after a reset so it cannot put the display to sleep early.
5. Add configuration and deterministic activity tests for defaults and `0`, `1`, `60`, invalid `-1` and `61`, layer-disabled builds, key-down versus release, non-key events, display-off activity, timeout reset, and wake. Check deadline boundaries with a fake monotonic clock.

**Gate:** the new configuration and timer tests pass, including with layer feedback disabled. No old timeout alias or boot-dependent timer gate remains.

### Stage 1 results and limitations

- Replaced the layer-only setting with the module-wide sleep timeout. The timer starts at
  initialization, is independent of manual display off, and is reset by key-downs. At this
  stage, replayed position events were filtered by timestamp; that filter was subsequently
  removed as specified in the main specification.
- The host suites pass 58 configuration tests and 49 warning-state/runtime tests, including
  disabled sleep, layer and warning features disabled, stale timeout work, sleep deferral,
  display-off cancellation, and replayed key events.
- Real ZMK configuration checks confirmed effective values `0`, `1`, and `60`, and rejected
  `-1` and `61` with Kconfig warnings treated as errors. The test-dongle fixture includes a
  combo and a hold-tap; its combined-warning firmware links the position subscriber before
  both capturing subscribers. The complete real-ZMK validation script passed, including its
  ordering check in a layer-disabled build and rejection of the removed timeout option.
- With that fixture, real `nice_nano_v2` builds passed for both warnings enabled, battery
  enabled with layer feedback disabled, both warnings and layer feedback disabled, and sleep
  disabled. These builds used the ZMK v0.3 workspace in Docker and were not flashed.
- A ZMK v0.3 `native_posix_64` simulation exercised the actual event manager, combo, hold-tap,
  position listener, timer, and LED output using [a native fixture](../../tests/native-sleep/).
  It verified sleep, waking on a captured combo key, the combo's normal keycode, hold-tap
  capture and normal keycodes, and sleep reset by the captured key. Run its `validate.sh`
  with `ZMK_WORKSPACE`, `MODULE_SOURCE_DIR`, and a fresh `VALIDATION_BUILD_ROOT`.
- The firmware has not been flashed or tested on physical hardware.
- At Stage 1 completion, the old 20-second warning lifecycle and priority rules remained;
  the continuous connection warnings and one-time battery check had not yet been implemented.

**Stage 1 result:** gate met, including real ZMK event delivery in simulation; physical hardware
remains untested.

## Stage 2: Warning lifecycle and priority decisions

Use the existing testable warning engine where it makes the result simpler. Keep one authoritative representation of pending, active, paused, completed, and canceled work; avoid duplicating decisions between the engine and runtime.

1. Remove the boot deadline and its render-time cutoff. Track required connection state from initialization onward, including later disconnects and reconnects. Keep independent warning opt-ins, required-slot filtering and mapping, and the current connection warning appearance.
2. Replace the low-report latch with a single battery **check** after power-on. When the enabled connection-warning condition has been absent for one continuous second and feedback can be displayed, check the latest available readings once. Complete the opportunity even when no reading is low or available; later reports cannot create another warning. Preserve the threshold, zero/unavailable behavior, generic warning appearance, and configured full sequence.
3. Restart the one-second wait if the connection-warning condition recurs. Cancel the wait on sleep or display off, and start a fresh interval after waking or turning the display on. Count the interval during a transient layer indication but defer the check until that indication ends. Continuous layer indication must not block the check.
4. Encode priority and interruption explicitly: transient layer changes take priority over warnings; a started battery warning takes priority over new connection warnings; an applicable connection warning takes priority over the initial battery check. Resume an interrupted battery phase for its full duration and then finish the sequence. After layer feedback, restart a still-applicable connection warning with a red phase; do not resume one that has resolved.
5. Keep a warning logically active while hidden by layer feedback so that on-demand battery and `LF_LAYER` requests and brightness previews remain suppressed. Do not infer warning activity from whether LEDs happen to be lit.
6. Make display off cancel a started battery warning without replay, including while paused. If the sleep deadline arrives during a started or layer-paused battery warning, defer sleep until the indication and full warning finish, unless another keypress resets the timer. If the battery check becomes eligible at or after the sleep deadline and the warning has not started, sleep first.
7. Test the actual decision logic with a controllable clock: exact one-second and sleep boundaries, clear/disconnect/clear sequences, low/healthy/unavailable readings at the check, later low reports, interruption in every battery phase, repeated layer changes, a new disconnection during a battery warning, display-off cancellation, and sleep deferral. Exercise both warning options independently, zero/some/all required slots, and a non-identity mapping.

**Gate:** deterministic decision tests pass, including the specification's timing boundaries and complete visible battery sequence. Old boot-window, low-report latch, connection-preempts-battery, and deadline-spillover behavior no longer exists as a competing path.

### Stage 2 results and limitations

- Replaced the boot-window engine with continuous connection warnings and a single battery check
  after one clear second. The engine handles sleep and display-off cancellation, transient-layer
  interruptions, the full resumed battery phase, and the sleep/check boundary.
- The final host suites pass 40 warning-state/runtime tests and 58 configuration tests. The
  warning-state tests also pass with address and undefined-behavior sanitizers. Tests include
  mapping and optional devices, delayed rendering, repeated interruptions, and the full
  ten-blink sequence.
- Runtime integration was updated alongside the engine. A real ZMK v0.3 native simulation
  again verified captured combo and hold-tap key activity and the sleep timer. Final
  `nice_nano_v2` builds passed with both warnings, battery with layer feedback disabled,
  warnings and layer feedback disabled, and sleep disabled.
- Concurrency and the complete 28-scenario integration and configuration matrix remain separate
  Stage 3 and Stage 4 gates. Firmware has not been tested on physical hardware.

**Stage 2 result:** the deterministic warning-lifecycle gate is met; further integration and
hardware validation remain outstanding.

## Stage 3: Runtime integration and arbitration

1. Wire the decisions to actual ZMK connection, battery, position, layer, and control events. Keep lightweight connection tracking during sleep, but do not schedule warning checks, warning animations, or LED display work until a keypress wakes feedback. Ensure early connections are not lost and that initialization cannot overwrite newer callbacks.
2. Serialize shared state and LED writes using the existing synchronization conventions or a simpler safe arrangement. Cancel or invalidate stale scheduled work on sleep, display-off, layer interruption, warning transitions, and timer resets. Delayed handlers must not draw over newer feedback, replay canceled work, or count an invisible battery phase as shown.
3. Preserve normal layer changes, brightness controls, `LF_LAYER`, `LF_LAYER_TOG`, display controls, and on-demand battery requests. Apply the spec's priority rules, including brightness changes during a hidden warning, ignoring requests during warnings, canceling previews or requested displays when a warning begins, and restoring continuous layer feedback only when appropriate.
4. On sleep, cancel temporary layer, battery, and brightness displays without replay. On wake, process the waking key normally, respect manual display-off, use current connection and battery information, and restart any pending connection-clear wait as specified. A connection change or battery event alone must not wake feedback.
5. Adapt the fake clock/work queue and runtime fixture as necessary to exercise the actual integration rather than a duplicate model. Verify pixels and pending work, including warning dark phases, layer feedback while a warning is hidden, brightness without restarting a warning, display off while a battery warning is paused, canceled stale callbacks, and wake while a required device is still missing or has reconnected.
6. Exercise a battery warning that starts before sleep is due, is paused by a layer change, and runs past the deadline. Separately test a keypress during that deferral and a battery check first eligible exactly at the deadline. Check that subsequent connection warnings do not briefly render before a due sleep.

**Gate:** integrated runtime tests pass for these interactions and retained no-warning behavior. No LED work or warning timer continues during sleep, and only a keypress wakes it.

### Stage 3 results and limitations

- Serialized feedback state, event callbacks, and LED updates; preserved early connection,
  battery, and transient-layer events through warning initialization. A battery request that
  replaces a transient layer indication now releases the warning engine's layer pause.
- Invalidated canceled layer and battery work and guarded restarted battery displays against
  stale callbacks. Added coverage for display-off while a warning is paused, sleep deferral
  reset by a keypress, and avoiding a connection-warning flash when sleep becomes due.
- The host suite passes 49 warning-state/runtime tests on macOS and Linux, including a threaded
  callback serialization test; the same suite passes with address and undefined-behavior
  sanitizers. The 58 configuration tests also pass.
- A ZMK v0.3 native simulation with warnings disabled exercised captured combo and hold-tap
  keys, a real layer-change key, LED output, and sleep/wake. Four representative
  `nice_nano_v2` firmware profiles also build successfully. The simulation does not establish
  physical timing or test Bluetooth warning events.
- The broader configuration matrix and acceptance-scenario mapping remain Stage 4 work;
  physical hardware has not been tested.

**Stage 3 result:** runtime integration and arbitration tests pass; Stage 4 and hardware
validation remain outstanding.

## Stage 4: Configuration, firmware, and regression matrix

1. Update host and real-ZMK validation fixtures for the new timeout option, its default and boundaries, and removal of the old option. Test effective generated `.config` values and verify invalid values fail rather than being silently normalized. Keep existing applicable brightness, color, mapping, threshold, blink, and strip-length validation tests.
2. Update the firmware CI matrix and fixture as needed. Cover warnings disabled, connection only, battery monitoring without a warning, battery-only warnings, both warnings, layer feedback disabled, timeout disabled, and default timeout enabled. Retain short-strip and reordered/optional-peripheral coverage where supported by the fixture.
3. Run the host suites and the real ZMK v0.3 configuration validation and firmware builds using the local workspace. The validation script requires fresh output directories and `ZMK_WORKSPACE`, `MODULE_SOURCE_DIR`, `ZMK_CONFIG_DIR`, and `VALIDATION_BUILD_ROOT`; use the existing Docker invocation in [the earlier strategy](implementation-strategy.md#stage-3-configuration-and-validation) as a starting point if needed.
4. Check generated `.config` and devicetree values for each relevant profile. Build the actual behavior bindings and retained hooks; exercise both a representative combined-warning build and the layer-disabled build. Confirm a successful configuration-only test is not mistaken for a firmware build or runtime test.
5. Map all 28 acceptance scenarios in the rewrite spec to deterministic state/runtime tests, configuration or firmware checks, and, where needed, hardware checks. Record any uncovered cases and fix or explicitly explain the limitation.

**Gate:** targeted host suites, real configuration validation, and applicable firmware profiles pass. Report unavailable tools or profiles explicitly; do not claim unrun checks passed.

### Acceptance-scenario coverage

The following maps the numbered scenarios in [the main spec](spec.md#acceptance-tests)
to CTest cases. `S` prefixes `warning_state_`, and `R` prefixes `warning_runtime_`. `Native` is
the real-ZMK simulation in `tests/native-sleep/`; `Config` is the host and real-ZMK configuration
validation; `Firmware` is the real-ZMK build matrix. Host event tests call the actual module
listeners with simulated events, work, and pixels; they do not prove physical timing.

| Scenario | Automated evidence |
| --- | --- |
| 1 | S `continuous_connections`; R `delayed_deadline` |
| 2 | S `battery_check_once`, `clear_interval_resets` |
| 3 | S `battery_check_once`; R `battery_restart` |
| 4 | S `healthy_unavailable_and_optional`, `battery_check_once` |
| 5 | S `layer_pause_and_resume`, `interrupted_connection`; R `priority_and_restore`, `sleep_inactivity_timeout`; Native |
| 6 | R `warning_brightness_and_suppressed_requests`, `brightness_turns_on_connection_warning`, `display_controls` |
| 7 | R `sleep_during_connection_warning`, `sleep_tracks_events_without_waking`, `sleep_waits_for_battery_warning` |
| 8 | R `sleep_inactivity_timeout`, `sleep_display_off`; Native layer and modifier-only wake |
| 9 | R `sleep_tracks_events_without_waking`, `sleep_reconnection_without_waking` |
| 10 | R `battery_only_required_filter`, `mapped_required_filter`; Firmware battery-only and mapped-optional profiles |
| 11 | S `healthy_unavailable_and_optional`, `dark_connection_is_not_clear`, `clear_interval_resets` |
| 12 | R `connection_dark_phase_and_layer_toggle`, `priority_and_restore` |
| 13 | R `priority_and_restore`, `warning_brightness_and_suppressed_requests`, `interrupted_battery_display` |
| 14 | R `display_controls`, `display_off_during_paused_warning` |
| 15 | R `sleep_waits_for_battery_warning`, `sleep_deferred_reset` |
| 16 | Config timeout default, limits and invalid values; R `sleep_timeout_disabled`, `sleep_inactivity_timeout`; Firmware sleep-disabled |
| 17 | R `sleep_display_off` |
| 18 | R `sleep_during_connection_warning`, `sleep_tracks_events_without_waking`; Native layer event |
| 19 | R `display_off_restarts_battery_clear_wait`, `sleep_at_battery_check_boundary`; S `display_and_sleep_boundary` |
| 20 | R `sleep_cancels_battery_display`, `sleep_cancels_layer_and_preview` |
| 21 | R `warning_brightness_and_suppressed_requests`, `connection_dark_phase_and_layer_toggle`, `controls_during_battery_warning` |
| 22 | S `layer_pause_and_resume`, `clear_interval_resets`; R `layer_before_warning_initialization` |
| 23 | S `interrupted_connection`; R `priority_and_restore` |
| 24 | R `warning_cancels_layer_requests_and_preview` |
| 25 | R `sleep_at_battery_check_boundary` |
| 26 | R `priority_and_restore`, `controls_during_battery_warning` |
| 27 | R `sleep_waits_for_paused_battery`, `sleep_paused_warning_keypress_cancels_deferral` |
| 28 | R `sleep_waits_for_battery_warning`, `warning_brightness_and_suppressed_requests` |
| 29 | R `sleep_replayed_key`, `sleep_deferred_replayed_key`; Native combo and hold-tap behavior |

Bluetooth warning events, actual release- or delayed-behavior layer changes *during* a warning,
and physical LEDs and timing remain hardware checks. The native simulation exercises real ZMK
key and layer events with warnings disabled, not Bluetooth or physical hardware.

### Stage 4 results and limitations

- The CI firmware matrix now includes sleep disabled and reordered/optional peripherals. Its
  shared `tests/firmware-build/build_profile.sh` builds a requested profile and checks effective
  Kconfig, the strip and behavior devicetree, and the UF2. Firmware links and checks the default
  weak layer hooks in the warnings-off profile and overridden hooks in layer-enabled profiles.
- All nine full `nice_nano_v2` profiles passed locally against ZMK v0.3. The matrix includes
  connection-only, battery-only, both warnings, layer disabled, a one-LED strip with three slots,
  disabled sleep, and reordered optional peripherals. The GitHub Actions workflow itself has not
  been run here.
- The final host suites pass 58 warning-state/runtime tests and 58 configuration tests. The
  warning suite also passes on Linux and with address/undefined-behavior sanitizers. The real-ZMK
  configuration script passed all 48 cases, including effective timeout defaults and boundaries,
  rejection of invalid and removed options, and actual firmware builds where requested.
- The native ZMK simulation passed combo, hold-tap, layer-key, and modifier-only sleep/wake
  checks. The mapping above records the remaining physical-hardware and Bluetooth limitations;
  no firmware was flashed.

To run a matrix profile, set `ZMK_WORKSPACE`, `MODULE_SOURCE_DIR`, `ZMK_CONFIG_DIR`, and a fresh
`VALIDATION_BUILD_ROOT`, then run `sh tests/firmware-build/build_profile.sh both-warnings`.
The profile names are listed in the [firmware workflow](../../.github/workflows/firmware-build.yml).

**Stage 4 result:** the automated configuration and firmware gate is met. Hardware validation
and documentation reconciliation remain Stage 5.

## Stage 5: Documentation and hardware validation

1. Update the README and affected connection, battery, display, keycode, layer, and configuration documentation. Remove references to the boot-only window and layer-only timeout; explain the default one-minute sleep, `0` disable, keypress wake, manual display-off distinction, continuously eligible connection warnings, and one-time battery check.
2. Document the deliberate limitations: battery readings unavailable at the one-time check are not retried, zero is treated as unavailable, sleep waits for a started battery warning, and layer changes can temporarily interrupt warnings. Include interactions for brightness and on-demand displays.
3. Adapt [the existing hardware test plan](hardware-tests.md) or create a clearly separated rewrite test section without treating its old boot-window results as evidence for this rewrite. Use an isolated configuration and preserve pairings. Build and verify effective settings before flashing; do not force batteries to unsafe voltages to produce a low reading.
4. On representative hardware, test boot with missing and later-connected peripherals, a later disconnect, the one-second clear wait and one-time battery check, layer interruptions, display controls and brightness, sleep and keypress wake, manual display off, and battery-warning sleep deferral. Observe the actual full blink sequence and confirm current connection state after waking. Use an available nonzero low reading or a safe threshold configuration for the battery-warning check; record when a needed reading or device is unavailable.
5. Record hardware configurations, builds, observations, and any failures or untested cases. Do not claim physical timing or LED behavior from simulated tests or a successful firmware build.

**Gate:** user documentation matches the implemented behavior, automated checks remain green, and hardware observations are recorded or explicitly reported as outstanding.

### Stage 5 results and limitations

- Updated the public documentation for continuous connection warnings, the one-time battery
  check, warning priority, brightness and on-demand controls, and module-wide sleep. The
  approved rewrite was subsequently incorporated into the main specification.
- Added a separate [rewrite hardware test plan](hardware-tests.md#sleep-timer-rewrite-hardware-checks).
  Earlier boot-window tests and observations are labeled historical and do not verify this
  rewrite.
- Built both isolated Lily58 dongle profiles against ZMK v0.3 in Docker using the actual
  `keyworks_lily58_dongle` shield and `nice_nano_v2` board. Checked their effective warning,
  battery, sleep, brightness, and slot settings; the generated devicetree selects the four-LED
  SPI3/P0.06 GRB strip and includes the Lily58 keymap. Both UF2 files were generated. Each
  build reported the existing `NRF_STORE_REBOOT_TYPE_GPREGRET` deprecation warning.
- The Stage 4 automated suites and matrix passed as recorded above; Stage 5 changed
  documentation and isolated build configurations only, not implementation or test fixtures.
  `git diff --check` passes.
- No dongle or bootloader was identified during the initial read-only device check. Subsequent
  user-reported hardware runs exercised warnings, layer priority, display controls, and sleep.
  Their observations and remaining inconclusive or unreported checks are recorded in the
  [hardware test plan](hardware-tests.md#rewrite-hardware-results). The live Lily58
  configuration was not changed; the test keymap was modified in the isolated copy.

**Stage 5 result:** documentation and representative hardware observations are recorded, with
the limitations above explicitly outstanding. The approved rewrite is incorporated into the
main specification.

## Completion

- All applicable acceptance scenarios have verified coverage, and any unresolved implementation discoveries are documented in the rewrite spec.
- The obsolete boot-window and layer-only timeout paths and configuration have been removed, without backward-compatibility aliases.
- Host tests, real ZMK configuration validation, and the applicable firmware matrix pass; hardware limitations are stated honestly.
- After verification, reconcile the approved rewrite into the main spec and related documentation; this has been completed.
