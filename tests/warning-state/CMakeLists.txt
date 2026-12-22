cmake_minimum_required(VERSION 3.20)
project(led_feedback_warning_state C)

enable_testing()

add_executable(warning_state_test warning_state_test.c ../../src/warning_state.c)
target_include_directories(warning_state_test PRIVATE ../../src)
set_target_properties(warning_state_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_state_test PRIVATE -Wall -Wextra -Werror -pedantic)
endif()

foreach(case IN ITEMS
	invalid_config continuous_connections short_strip_warning battery_check_once dark_connection_is_not_clear
	healthy_unavailable_and_optional
	layer_pause_and_resume interrupted_connection display_and_sleep_boundary clear_interval_resets
	full_battery_sequence delayed_and_repeated_interruptions disabled_warning_options)
	add_test(NAME "warning_state_${case}" COMMAND warning_state_test "${case}")
endforeach()

set(fake_include_dir "${CMAKE_CURRENT_BINARY_DIR}/fake-include")
foreach(header IN ITEMS
		zephyr/bluetooth/bluetooth.h
		zephyr/bluetooth/conn.h
		zephyr/device.h
		zephyr/drivers/led_strip.h
		zephyr/init.h
		zephyr/kernel.h
		zmk/ble.h
		zmk/event_manager.h
		zmk/events/battery_state_changed.h
		zmk/events/layer_state_changed.h
		zmk/events/position_state_changed.h
		zmk/keymap.h)
	get_filename_component(header_dir "${fake_include_dir}/${header}" DIRECTORY)
	file(MAKE_DIRECTORY "${header_dir}")
	file(WRITE "${fake_include_dir}/${header}" "#include <fake_zephyr.h>\n")
endforeach()

add_executable(warning_runtime_test ../warning-runtime/runtime_test.c ../warning-runtime/test_hooks.c ../../src/warning_state.c)
target_include_directories(warning_runtime_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
set_target_properties(warning_runtime_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_runtime_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
foreach(case IN ITEMS priority_and_restore display_controls controls_during_battery_warning
	warning_brightness_and_suppressed_requests connection_dark_phase_and_layer_toggle brightness_turns_on_connection_warning
	warning_cancels_layer_requests_and_preview display_off_restarts_battery_clear_wait
	brightness_stops_at_bounds early_connection layer_before_warning_initialization early_battery_and_disconnect_order
	stale_layer_and_battery_callbacks stale_battery_callback_after_restart battery_only_feedback
	interrupted_battery_display battery_request_releases_transient_layer
	display_off_during_paused_warning battery_restart delayed_deadline display_off_before_init layer_hooks
	sleep_inactivity_timeout sleep_waits_for_battery_warning sleep_deferred_reset sleep_deferred_replayed_key
	sleep_deferred_display_off
	sleep_waits_for_paused_battery sleep_paused_warning_keypress_cancels_deferral
	sleep_after_battery_skips_connection_flash sleep_at_battery_check_boundary
	sleep_display_off sleep_cancels_battery_display sleep_cancels_layer_and_preview
	sleep_during_connection_warning sleep_tracks_events_without_waking
	sleep_reconnection_without_waking sleep_replayed_key)
	add_test(NAME "warning_runtime_${case}" COMMAND warning_runtime_test "${case}")
endforeach()
foreach(case IN ITEMS connection_phase_exact_deadline delayed_connection_render
	suppressed_connection_preserves_battery)
	add_test(NAME "warning_runtime_${case}"
		COMMAND warning_runtime_test "${case}")
endforeach()

add_executable(warning_runtime_battery_only_test ../warning-runtime/runtime_test.c ../warning-runtime/test_hooks.c ../../src/warning_state.c)
target_include_directories(warning_runtime_battery_only_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
target_compile_definitions(warning_runtime_battery_only_test PRIVATE
	CONFIG_ZMK_LED_FEEDBACK_CONNECTION=0 CONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS=1)
set_target_properties(warning_runtime_battery_only_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_runtime_battery_only_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
add_test(NAME warning_runtime_battery_only_required_filter
	COMMAND warning_runtime_battery_only_test battery_only_required_filter)

add_executable(warning_runtime_mapped_test ../warning-runtime/runtime_test.c ../warning-runtime/test_hooks.c ../../src/warning_state.c)
target_include_directories(warning_runtime_mapped_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
target_compile_definitions(warning_runtime_mapped_test PRIVATE
	CONFIG_ZMK_LED_FEEDBACK_REQUIRED_PERIPHERALS=1 CONFIG_ZMK_LED_FEEDBACK_SLOT_ORDER="2,1")
set_target_properties(warning_runtime_mapped_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_runtime_mapped_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
add_test(NAME warning_runtime_mapped_required_filter
	COMMAND warning_runtime_mapped_test mapped_required_filter)

add_executable(warning_runtime_timeout_disabled_test ../warning-runtime/runtime_test.c ../warning-runtime/test_hooks.c ../../src/warning_state.c)
target_include_directories(warning_runtime_timeout_disabled_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
target_compile_definitions(warning_runtime_timeout_disabled_test PRIVATE
	CONFIG_ZMK_LED_FEEDBACK_SLEEP_TIMEOUT_MINUTES=0)
set_target_properties(warning_runtime_timeout_disabled_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_runtime_timeout_disabled_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
add_test(NAME warning_runtime_sleep_timeout_disabled
	COMMAND warning_runtime_timeout_disabled_test sleep_timeout_disabled)

add_executable(sleep_without_features_test ../warning-runtime/sleep_without_features_test.c)
target_include_directories(sleep_without_features_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
target_compile_definitions(sleep_without_features_test PRIVATE
	CONFIG_ZMK_LED_FEEDBACK_CONNECTION=0 CONFIG_ZMK_LED_FEEDBACK_BATTERY=0
	CONFIG_ZMK_LED_FEEDBACK_LAYER=0)
set_target_properties(sleep_without_features_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(sleep_without_features_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
add_test(NAME warning_runtime_sleep_without_features COMMAND sleep_without_features_test)

find_package(Threads REQUIRED)
add_executable(warning_runtime_threaded_test ../warning-runtime/runtime_test.c ../warning-runtime/test_hooks.c ../../src/warning_state.c)
target_include_directories(warning_runtime_threaded_test PRIVATE ../warning-runtime "${fake_include_dir}" ../../include ../../src)
target_compile_definitions(warning_runtime_threaded_test PRIVATE LF_FAKE_THREADS)
target_link_libraries(warning_runtime_threaded_test PRIVATE Threads::Threads)
set_target_properties(warning_runtime_threaded_test PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
	target_compile_options(warning_runtime_threaded_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function)
endif()
add_test(NAME warning_runtime_callbacks_serialize_with_display
	COMMAND warning_runtime_threaded_test callbacks_serialize_with_display)
