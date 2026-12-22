/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 * Original file notice:
 *
 * Firmware backend support module.
 *
 * Copyright (c) 2026
 *
 * VBWR E */


#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool clock_integrity;
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
} LUNASHELL_calendar_time_t;

/**
 * Register the allocation-failure monitor before other firmware services.
 *
 * Registration is idempotent. A registration failure is returned unchanged so
 * startup code can stop before any unobserved allocation-heavy initialization.
 */
esp_err_t LUNASHELL_memory_telemetry_init(void);

/**
 * Probe and initialize hardware attached to the Waveshare BSP I2C bus.
 *
 * Returns the original initialization error from the first failing peripheral.
 * Any decision to continue after an optional-device failure belongs to the
 * caller; this platform layer never converts a partial failure into success.
 */
esp_err_t LUNASHELL_hardware_init(void);

/** Refresh the canonical hardware snapshot once. */
esp_err_t LUNASHELL_hardware_refresh(const char *reason);

typedef struct {
    /** False before the first edge, or when both edge orders are ambiguous. */
    bool state_known;
    bool pressed;
    /** Zero until a new unambiguous press edge has been acquired this boot. */
    int64_t pressed_at_us;
} LUNASHELL_power_key_sample_t;

// Exception: Returns original PMU access errors or unavailable hardware.
// ESP_OK means only that REG10[0] was written; it does not prove physical power-off.
// Customized VBUS/battery/IRQ startup sources cannot be disabled by this API.
esp_err_t LUNASHELL_hardware_request_power_off(void);

/**
 * Atomically consume AXP2101 PKEY events captured from the PMIC IRQ status.
 *
 * The hardware service owns the IRQ registers and clears them only after the
 * decoded button events have been queued for the power manager.
 */
esp_err_t LUNASHELL_hardware_take_power_key_events(
    uint32_t *short_presses,
    uint32_t *long_presses,
    LUNASHELL_power_key_sample_t *sample
);

/**
 * Start or stop the periodic Full Snapshot worker.
 *
 * The worker serializes complete hardware refreshes and publishes every result
 * through DeviceSnapshotService. It is independent from diagnostic sampling.
 */
esp_err_t LUNASHELL_hardware_start_full_snapshot_monitor(void);
esp_err_t LUNASHELL_hardware_stop_full_snapshot_monitor(void);
/** Suppress periodic Full Snapshots without changing the requested lifecycle. */
esp_err_t LUNASHELL_hardware_set_full_snapshot_performance_suspended(bool suspended);
/** Quiesce Full Snapshots for system standby without changing app lifecycle. */
esp_err_t LUNASHELL_hardware_set_full_snapshot_power_suspended(bool suspended);
/** Suspend or restore the LC76G GNSS DSP/RF subsystem through its I2C bridge. */
esp_err_t LUNASHELL_hardware_set_gps_power_suspended(bool suspended);
/** Persist one supported Full Snapshot cadence: 300-10000 ms presets only. */
esp_err_t LUNASHELL_hardware_set_full_snapshot_period_ms(uint32_t period_ms);

/**
 * Select the measured streams needed by the active diagnostic page.
 *
 * IMU and microphone sampling are independently gated so an audio page never
 * polls the IMU and the IMU page never claims the microphone. Spectrum work is
 * a separate lease so level-only pages do not execute the DFT bank.
 */
esp_err_t LUNASHELL_hardware_set_diagnostic_streams(
    bool imu_enabled,
    bool microphone_enabled,
    bool microphone_spectrum_enabled
);
/**
 * Enable or disable lightweight IMU publication for adaptive UI wake.
 *
 * The monitor publishes only measured IMU samples through DeviceSnapshotService;
 * it does not poll microphones or expose a second sensor-data path to the UI.
 */
esp_err_t LUNASHELL_hardware_set_ui_motion_monitor(bool enabled);
/**
 * Retain qualified IMU motion wake at a low 1 Hz host sampling cadence while
 * Device Standby is active. The normal 10 Hz cadence is restored on wake.
 */
esp_err_t LUNASHELL_hardware_set_ui_motion_monitor_standby(bool standby);
// enabled: Keep the existing IMU observer at 10 Hz for shake or lift in standby.
// Exception: None. Only the acquisition worker changes the sampling interval.
void LUNASHELL_hardware_set_standby_gesture_sampling(bool enabled);
/**
 * Quiesce optional diagnostic streams and auto-rotation during Device Standby
 * without changing their requested settings. Low-rate UI motion wake remains
 * enabled independently and a fresh orientation sample is required on wake.
 */
esp_err_t LUNASHELL_hardware_set_ui_sampling_power_suspended(bool suspended);
/**
 * Select the QMI8658 active or software-standby sampling profile.
 *
 * The low-power profile keeps accelerometer and gyroscope measurements valid
 * at their lowest common 31.25 Hz ODR. Disabling it restores the normal 8
 * g/500 Hz accelerometer and 512 dps/500 Hz gyroscope configuration.
 */
esp_err_t LUNASHELL_hardware_set_imu_low_power(bool enabled);
/** Configure the acquisition owner's accelerometer-only INT2 wake profile. */
esp_err_t LUNASHELL_hardware_set_imu_motion_wakeup(bool enabled);
/** Configure the active diagnostic sample period (100-2000 ms). */
esp_err_t LUNASHELL_hardware_set_diagnostic_period_ms(uint32_t period_ms);
/** Return the current diagnostic sample period in milliseconds. */
uint32_t LUNASHELL_hardware_get_diagnostic_period_ms(void);
/** Configure low-pass smoothing of calibrated IMU input (0-90 percent). */
esp_err_t LUNASHELL_hardware_set_imu_smoothing_percent(uint32_t percent);
/** Return the persisted IMU input smoothing percentage. */
uint32_t LUNASHELL_hardware_get_imu_smoothing_percent(void);

/**
 * Schedule an explicit stationary QMI8658 calibration on the platform worker.
 *
 * The request rejects moving sample sets, keeps the previous valid calibration,
 * and returns immediately once the worker accepts the calibration.
 */
esp_err_t LUNASHELL_imu_calibrate(void);

/**
 * Start one asynchronous robust calibration of the two TOF400F modules.
 *
 * The current persisted sample count, interval, and physical reference are
 * captured when the worker accepts the request.
 */
esp_err_t LUNASHELL_distance_start_calibration(void);
/** Persist 20..500 accepted samples per robust distance window. */
esp_err_t LUNASHELL_distance_set_sample_count(uint16_t sample_count);
/** Persist one supported TOF interval: 250, 500, or 1000 milliseconds. */
esp_err_t LUNASHELL_distance_set_sample_interval_ms(uint32_t interval_ms);
/** Persist the 500..1500 mm physical calibration reference, in 10 mm steps. */
esp_err_t LUNASHELL_distance_set_reference_mm(uint16_t reference_mm);
/** Quiesce distance acquisition and its UART transports for system standby. */
esp_err_t LUNASHELL_distance_set_power_suspended(bool suspended);

/** Read or write the board PCF85063. The RTC is maintained in UTC. */
// time: Receives an acquired calendar on success; only the acquisition/time owner calls this.
// sampled_at_us: Receives the exact original acquisition timestamp published in the snapshot.
esp_err_t LUNASHELL_rtc_read(LUNASHELL_calendar_time_t *time, int64_t *sampled_at_us);
esp_err_t LUNASHELL_rtc_write(const LUNASHELL_calendar_time_t *time);

/** Restore system time from RTC and prepare deferred SNTP synchronization. */
esp_err_t LUNASHELL_time_init(const char *timezone);

// No parameters: whether the time owner completed configuration (clock may be invalid).
bool LUNASHELL_time_is_initialized(void);
// No parameters: acquisition-owner hook; publishes a real system-clock observation.
esp_err_t LUNASHELL_time_refresh_snapshot(void);

// association_count: Station association that obtained the DHCP lease.
// Exception: Returns the original time service or SNTP start failure.
esp_err_t LUNASHELL_time_notify_wifi_online(uint32_t association_count);

// enabled: Apply the already persisted automatic network-time preference.
// Exception: Returns the original initialization, snapshot, or start error.
esp_err_t LUNASHELL_time_apply_auto_sync(bool enabled);

// No parameters: request a fresh NTP sample independently of automatic synchronization.
// Exception: Returns the original Wi-Fi, initialization, start or publication error.
// Success means the request was started; ClockSnapshot reports its asynchronous outcome.
esp_err_t LUNASHELL_time_request_network_sync(void);

// epoch: Authenticated PC UTC seconds in the supported RTC calendar.
// offset_minutes: Actual fixed PC UTC offset in minutes, inclusive range -840..840.
// Exception: Returns the original validation, settings, clock, RTC, or publication error.
esp_err_t LUNASHELL_time_sync_from_pc(int64_t epoch, int offset_minutes);

// No parameters: enqueue one explicit authenticated PC time synchronization.
// Exception: Returns a real admission error if no current paired PC is available.
esp_err_t LUNASHELL_codex_request_pc_time(void);

/** Apply a valid UTC GPS date/time to system time and the RTC. */
esp_err_t LUNASHELL_time_sync_from_gps(
    uint16_t year,
    uint8_t month,
    uint8_t day,
    uint8_t hour,
    uint8_t minute,
    uint8_t second
);

typedef enum {
    LUNASHELL_POWER_TIMEOUT_COMMAND_ARC = 0,
    LUNASHELL_POWER_TIMEOUT_STATUS_ARC = 1,
    LUNASHELL_POWER_TIMEOUT_DISPLAY_DIM = 2,
    LUNASHELL_POWER_TIMEOUT_SCREEN_SLEEP = 3,
    LUNASHELL_POWER_TIMEOUT_SCREEN_IDLE = 4,
} LUNASHELL_power_timeout_t;

// No parameters: log retained power diagnostics immediately after logger initialization.
void LUNASHELL_power_manager_report_boot_trace(void);

/** Start the single BOOT/PWR, inactivity, display, audio, and IMU service. */
esp_err_t LUNASHELL_power_manager_init(void);

// sleeping: Prepare a complete visible sleep frame, or the first wake frame while dark.
// The callback owns its renderer synchronization and returns the original failure.
typedef esp_err_t (*LUNASHELL_display_lifecycle_callback_t)(bool sleeping);
// callback: Single display consumer; register once before power-manager startup.
esp_err_t LUNASHELL_power_manager_register_display_lifecycle(
    LUNASHELL_display_lifecycle_callback_t callback
);
// No parameters: admit transitions only after the registered display completes startup.
// Exception: Rejects missing/unstarted owners; excluded profiles return NOT_SUPPORTED.
esp_err_t LUNASHELL_power_manager_complete_display_startup(void);
// request: Optional UI owner that queues a two-second physical BOOT hold.
// Exception: Rejects null, duplicate or late registration.
esp_err_t LUNASHELL_power_manager_register_boot_options(void (*request)(void));
// request: Optional UI owner that queues a short physical BOOT press.
// Exception: Rejects null, duplicate or late registration.
esp_err_t LUNASHELL_power_manager_register_boot_home(void (*request)(void));
// prepare: Retires Cody's offline farewell and sound before the shared panel fade.
// Exception: Rejects a missing, duplicate or late owner; excluded profiles return NOT_SUPPORTED.
esp_err_t LUNASHELL_power_manager_register_offline_farewell(esp_err_t (*prepare)(void));

/** Record activity without blocking the touch or UI callback. */
void LUNASHELL_power_manager_note_activity(void);
// prepare: Retires the complete farewell presentation and seals UI actions.
// report_error: Presents the real failure after display restoration.
// Exception: Rejects missing/duplicate callbacks or registration after startup.
esp_err_t LUNASHELL_power_manager_register_shutdown_callbacks(
    esp_err_t (*prepare)(void), esp_err_t (*report_error)(esp_err_t));
// seal: Optional speech owner's bounded admission/cancellation/retirement operation.
// Exception: Rejects null/duplicate owners; optional service may register after power startup.
esp_err_t LUNASHELL_power_manager_register_speech_shutdown(esp_err_t (*seal)(bool));
/** Refresh the active PWR countdown without blocking or changing persisted timeouts. */
void LUNASHELL_power_manager_note_power_activity(void);
// No parameters: queues one authenticated new Codex event through the power owner.
// Exception: Returns INVALID_STATE before initialization or NOT_SUPPORTED when excluded.
esp_err_t LUNASHELL_power_manager_note_codex_notification(void);

// No parameters: queues the already authenticated and explicitly confirmed CCP restart.
// Exception: Returns INVALID_STATE when the power owner is unavailable or a restart is pending.
esp_err_t LUNASHELL_power_manager_request_codex_restart(void);

// No parameters: queues a software restart confirmed on the physical device.
// Exception: Returns the original profile or maintenance admission error.
esp_err_t LUNASHELL_power_manager_request_restart(void);

// No parameters: queues the explicitly confirmed factory reset on the internal power worker.
// Exception: Admission errors never clear settings; accepted is not proof of completed erasure.
esp_err_t LUNASHELL_power_manager_request_codex_factory_reset(void);

// request_id: Receives the identity of a factory reset confirmed on the device.
// Exception: Admission errors never erase settings. A later failure is published in the power snapshot.
esp_err_t LUNASHELL_power_manager_request_factory_reset(uint32_t *request_id);

// No parameters: Wi-Fi owner forgets driver-managed credentials for an explicit factory reset.
// Exception: Returns the real stop, restore or empty-config verification failure.
esp_err_t LUNASHELL_wifi_reset_for_factory(void);

// seconds: Transient scene inactivity seconds; zero restores the configured timeout.
// Positive overrides start on scene entry and defer display dimming until standby.
// Refresh only on scene transitions or genuine operation progress, never every frame.
// Saved settings remain unchanged; ordinary touch uses the existing activity owner.
// Exception: Returns the real initialization or excluded-profile error.
esp_err_t LUNASHELL_power_manager_set_scene_standby_override(uint32_t seconds);

/** Select Leg Edition's motion/audio behavior; the shared idle timeout still applies. */
esp_err_t LUNASHELL_power_manager_set_leg_mode(bool active, bool wake_on_motion);
// enabled: Cody's non-Leg motion wake policy; does not stop orientation acquisition.
// Exception: Returns ESP_ERR_NOT_SUPPORTED when the power owner is excluded.
esp_err_t LUNASHELL_power_manager_set_shake_wake_enabled(bool enabled);
// Current power-owner gesture policy; this is not a sensor read.
bool LUNASHELL_power_manager_shake_wake_enabled(void);
/** Enable or silence the movement cues without changing the screen policy. */
esp_err_t LUNASHELL_power_manager_set_leg_sounds_enabled(bool enabled);

/** Publish the exact UI quiescence result for one standby generation. */
void LUNASHELL_power_manager_note_ui_standby_result(
    uint32_t transition_sequence,
    esp_err_t result
);

/** Persist and apply one supported inactivity timeout. */
esp_err_t LUNASHELL_power_manager_set_timeout(
    LUNASHELL_power_timeout_t timeout,
    uint32_t seconds
);

/** Read one configured timeout; transient scene overrides are excluded. */
esp_err_t LUNASHELL_power_manager_get_timeout(
    LUNASHELL_power_timeout_t timeout,
    uint32_t *seconds
);

/** Explicit Light-sleep callers own UI lifecycle; Deep-sleep requires Release
 * and confirmed transactional standby on the power-owner task. */
esp_err_t LUNASHELL_power_enter_light_sleep(uint64_t wake_after_us);
esp_err_t LUNASHELL_power_enter_deep_sleep(uint64_t wake_after_us);
/** Release retained wake pins before any peripheral initialization. */
esp_err_t LUNASHELL_power_prepare_boot(void);
/** Fade in after the first valid frame following a Deep-sleep restart. */
esp_err_t LUNASHELL_power_restore_wake_display(void);

/** Start non-blocking SD detection/mount retries. Never formats automatically. */
esp_err_t LUNASHELL_storage_init(void);

/**
 * Arm one immediate format attempt after explicit user authorization.
 *
 * The authorization is accepted only for the exact card identity from the
 * latest verified FR_NO_FILESYSTEM probe and expires when consumed.
 */
esp_err_t LUNASHELL_storage_request_format(void);
/** Ask the storage owner task for one fresh mounted-filesystem space sample. */
esp_err_t LUNASHELL_storage_request_space_refresh(void);
esp_err_t LUNASHELL_storage_set_logger_mirror(bool enabled);
/** Pause effective SD log writes while preserving the user's saved preference. */
esp_err_t LUNASHELL_storage_set_performance_suspended(bool suspended);
/**
 * Quiesce SD polling and mirroring for standby without unmounting the card.
 * Resume validates the mounted card and FAT before restoring user mirroring.
 */
esp_err_t LUNASHELL_storage_set_power_suspended(bool suspended);

/** Completion runs on the storage-owner task after it releases the pixel buffer. */
typedef void (*LUNASHELL_screenshot_completion_t)(
    uint32_t capture_id,
    esp_err_t error,
    void *context
);

/**
 * Queue one complete standalone RGB565 frame for an atomic BMP write.
 *
 * pixels: Heap-owned complete frame; ownership transfers only on ESP_OK.
 * width: Visible frame width in pixels.
 * height: Visible frame height in pixels.
 * stride: Source row stride in RGB565 pixels.
 * byte_swapped: True when source words use the panel's byte order.
 * capture_id: Caller-owned monotonic identity returned to completion.
 * completion: Required non-blocking completion callback on the storage task.
 * context: Opaque caller value returned unchanged to completion.
 */
esp_err_t LUNASHELL_storage_queue_screenshot_rgb565(
    uint16_t *pixels,
    uint16_t width,
    uint16_t height,
    uint16_t stride,
    bool byte_swapped,
    uint32_t capture_id,
    LUNASHELL_screenshot_completion_t completion,
    void *context
);

/** Initialize the standalone display and touch drivers without the UI backend. */
esp_err_t LUNASHELL_display_runtime_init(void);

/** Drain standalone rectangle writes and gate further writes during standby. */
// suspended: Whether standalone rectangle writes must remain blocked.
esp_err_t LUNASHELL_display_runtime_set_suspended(bool suspended);

/** Drain the active frame and temporarily block new DMA leases during startup. */
// quiescent: True while another startup owner needs contiguous internal DMA memory.
esp_err_t LUNASHELL_display_runtime_set_startup_quiescent(bool quiescent);

/** Query initialized standalone write availability without copying a full snapshot. */
bool LUNASHELL_display_runtime_writes_allowed(void);

/** Query the panel revision; a change requires the caller to redraw its full content. */
uint32_t LUNASHELL_display_runtime_content_revision(void);

/** Begin one bounded standalone frame; the same task must finish it. */
// budget_ms: Aggregate rendering/transfer budget, 1..1000 ms after acquiring the lock.
// parked: Receives a deliberate closed-gate rejection sampled under the frame lock.
// Exception: Non-gate failures leave parked false and retain their original error.
esp_err_t LUNASHELL_display_frame_begin(uint32_t budget_ms, bool *parked);
/** Check the frame deadline between geometry/raster stages, without resetting it. */
esp_err_t LUNASHELL_display_frame_check_deadline(void);
// pixels: Receives idle internal raster storage borrowed until submission or frame end.
// capacity_bytes: Actual usable capacity; never an assumed preferred tile size.
// Exception: Returns ownership/deadline/completion errors without lending an active slot.
esp_err_t LUNASHELL_display_frame_buffer(void **pixels, size_t *capacity_bytes);
// x_start: First included horizontal pixel coordinate.
// y_start: First included vertical pixel coordinate.
// x_end: First excluded horizontal pixel coordinate.
// y_end: First excluded vertical pixel coordinate, fitting the borrowed capacity.
// pixels: Current borrowed slot in panel RGB565 order; never modify after submission.
// Borrow again for each strip. Frame end retires the final queued DMA before return.
// Exception: Returns real geometry/owner/DMA errors; failure is published canonically.
esp_err_t LUNASHELL_display_frame_submit_rgb565(
    int x_start, int y_start, int x_end, int y_end, const void *pixels);
// frame_error: First geometry/raster/transfer error; partial frames cannot report success.
esp_err_t LUNASHELL_display_frame_end(esp_err_t frame_error);

typedef enum {
    LUNASHELL_DISPLAY_RGB565_BYTE_ORDER_NATIVE = 0,
    LUNASHELL_DISPLAY_RGB565_BYTE_ORDER_PANEL = 1,
} LUNASHELL_display_rgb565_byte_order_t;

/** Write one explicitly ordered packed RGB565 rectangle through the standalone panel. */
// x_start: First included horizontal pixel coordinate.
// y_start: First included vertical pixel coordinate.
// x_end: First excluded horizontal pixel coordinate.
// y_end: First excluded vertical pixel coordinate.
// pixels: Packed RGB565 pixels retained until the synchronous write returns.
// byte_order: Explicit source representation mapped to the BSP without guessing.
esp_err_t LUNASHELL_display_write_rgb565(
    int x_start,
    int y_start,
    int x_end,
    int y_end,
    const void *pixels,
    LUNASHELL_display_rgb565_byte_order_t byte_order
);

typedef struct {
    bool valid;
    bool pressed;
    uint16_t x;
    uint16_t y;
    esp_err_t error;
    int64_t sample_timestamp_us;
} LUNASHELL_touch_point_t;

/** Read one IRQ-triggered report. NOT_FOUND with timestamp zero means no new sample. */
// point: Receives the real touch state or an explicit invalid state and error.
esp_err_t LUNASHELL_touch_read_point(LUNASHELL_touch_point_t *point);

// timeout_ms: Maximum idle wait; NOT_FOUND means no IRQ arrived before the deadline.
esp_err_t LUNASHELL_touch_wait_for_report(uint32_t timeout_ms);

/** Persist and apply AMOLED brightness (10-100 percent). */
esp_err_t LUNASHELL_display_set_brightness_percent(uint32_t percent);
esp_err_t LUNASHELL_display_get_brightness_percent(uint32_t *percent);
esp_err_t LUNASHELL_display_apply_saved_brightness(void);
/** Enable frame writes at zero brightness without changing the saved brightness.
 * The caller must render the wake frame before fading to the active power mode. */
esp_err_t LUNASHELL_display_prepare_dark_frame(void);

/** Persist the automatic cardinal-rotation preference. */
esp_err_t LUNASHELL_display_set_auto_rotation_enabled(bool enabled);

/** Persist and apply a manual cardinal rotation while automatic rotation is disabled. */
// degrees: Exact panel and touch rotation, restricted to 0, 90, 180, or 270 degrees.
esp_err_t LUNASHELL_display_set_rotation_degrees(uint32_t degrees);

/** Return the active automatic cardinal-rotation preference. */
bool LUNASHELL_display_get_auto_rotation_enabled(void);

/** Add a true 180-degree panel/touch rotation after automatic orientation. */
esp_err_t LUNASHELL_display_set_leg_flip_enabled(bool enabled);
bool LUNASHELL_display_get_leg_flip_enabled(void);

/** Restore the persisted preference and last successfully applied rotation. */
esp_err_t LUNASHELL_display_apply_saved_auto_rotation(void);

typedef enum {
    LUNASHELL_DISPLAY_POWER_ACTIVE = 0,
    LUNASHELL_DISPLAY_POWER_DIMMED = 1,
    LUNASHELL_DISPLAY_POWER_OFF = 2,
} LUNASHELL_display_power_mode_t;

/** Apply a transient display power mode without changing persisted brightness. */
esp_err_t LUNASHELL_display_set_power_mode(LUNASHELL_display_power_mode_t mode);
// enabled: Temporary battery dimming for active brightness. The saved preset is retained.
void LUNASHELL_display_set_battery_dimming(bool enabled);

/** Fade to a transient display power mode without changing saved brightness. */
esp_err_t LUNASHELL_display_fade_to_power_mode(
    LUNASHELL_display_power_mode_t mode,
    uint32_t duration_ms
);

/**
 * Report the result of an actual speaker playback attempt.
 */
void LUNASHELL_hardware_report_speaker(bool ready, esp_err_t error);

/** Initialize the selected speaker and microphone codec paths. */
esp_err_t LUNASHELL_audio_init(void);

// samples: Immutable PCM16 in internal flash, retained until the one-time startup cue completes.
// sample_count: Exact mono sample count, not a byte count.
// sample_rate_hz: Codec-compatible startup format.
// volume_percent: Explicit 0..100 output volume.
esp_err_t LUNASHELL_audio_set_startup_cue(const int16_t *samples, size_t sample_count,
                                        uint32_t sample_rate_hz, int volume_percent);

/** Return the number of physically selected microphone channels: 0, 1, or 2. */
uint8_t LUNASHELL_audio_input_channel_count(void);


// Speech PCM can come from the optional synthesizer or a Cody conversation.
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS || ( \
    (CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT || CONFIG_LUNA_SHELL_CODY_STANDALONE) && \
    CONFIG_LUNASHELL_BUILD_ENABLE_AUDIO && CONFIG_LUNASHELL_BUILD_AUDIO_OUTPUT_DRIVER_ES8311)
#define LUNASHELL_AUDIO_HAS_SPEECH_STREAM 1
#else
#define LUNASHELL_AUDIO_HAS_SPEECH_STREAM 0
#endif

#if LUNASHELL_AUDIO_HAS_SPEECH_STREAM
// source_rate_hz: Actual mono PCM16 input rate; output preserves the current codec clock.
// request_id: Exact nonzero speech request identity retained through the session.
// volume_percent: Source attenuation before the master volume and echo reference.
// Exception: Returns busy, lifecycle, volume or codec failures; success reserves one mixer voice.
esp_err_t LUNASHELL_audio_begin_speech(uint32_t source_rate_hz, uint32_t request_id, uint8_t volume_percent);
// samples: Borrowed signed mono PCM16, consumed before return.
// sample_count: Exact PCM buffer length.
// request_id: Must match the session owned by the calling task.
// Exception: Returns exact conversion, bounded queue or worker errors.
esp_err_t LUNASHELL_audio_write_speech(const int16_t *samples, size_t sample_count, uint32_t request_id);
// request_id: Must match the session owned by the calling task.
// cause: Original synthesis/cancellation cause preserved over cleanup failures.
// Exception: Returns the original operation failure or actual drain/worker failure.
esp_err_t LUNASHELL_audio_end_speech(uint32_t request_id, esp_err_t cause);
#endif

/** Play mono signed PCM16 through the board speaker. */
esp_err_t LUNASHELL_audio_play_pcm16(
    const int16_t *samples,
    size_t sample_count,
    uint32_t sample_rate_hz,
    int volume_percent
);

// enabled: Explicit Sounds preference applied before workers or while they are active.
// No codec, volume, microphone, quiet-hours or persistence operation is performed.
// Returns ESP_OK when admission is applied; retained playback failures remain unchanged.
esp_err_t LUNASHELL_audio_set_user_sounds_enabled(bool enabled);
// No parameters: reads only the audio owner's atomic Sounds admission gate.
bool LUNASHELL_audio_user_sounds_enabled(void);
// No parameters: returns an opaque revision changed by each actual Sounds preference change.
// A pending boot retains its revision so Off/On cannot replay an older cue.
uint32_t LUNASHELL_audio_user_sounds_revision(void);
// samples: Immutable mono PCM16 for an application cue such as boot audio.
// sample_count: Exact authored sample count.
// sample_rate_hz: Authored PCM rate; existing duplex conversion remains authoritative.
// volume_percent: Explicit codec output policy used only if playback is admitted.
// user_sounds_revision: Revision captured for this one logical cue request.
// completed: True only after all PCM and cleanup succeed; false for intentional suppression.
// Exception: Returns original argument/codec/publication failures; Sounds Off is not a failure.
esp_err_t LUNASHELL_audio_play_user_cue_pcm16(const int16_t *samples, size_t sample_count,
    uint32_t sample_rate_hz, int volume_percent, uint32_t user_sounds_revision, bool *completed);

// samples: Immutable flash-owned original mono PCM16; retained for the owner lifetime.
// sample_count: 240..400 samples, bounding the authored payload to 800 bytes.
// sample_rate_hz: Exact authored rate, 16000 Hz.
// Exception: Returns format, worker preparation, or selected-route errors.
esp_err_t LUNASHELL_audio_prepare_typewriter(const int16_t *samples, size_t sample_count,
                                           uint32_t sample_rate_hz);
// newly_visible_characters: Newly displayed glyphs from a successfully retired frame.
// Queue admission is nonblocking and coalesces to one pending tap, capped at 20/s.
// Exception: Returns admission or retained asynchronous audio errors, never audible-success proof.
esp_err_t LUNASHELL_audio_notify_typewriter(uint32_t newly_visible_characters);
// No parameters: requests one short feedback click for a physical contact edge.
// Exception: Returns admission or retained playback errors without waiting for codec I/O.
esp_err_t LUNASHELL_audio_notify_touch();
// suspended: Clears pending requests before scene hide, navigation, or standby.
// Exception: Returns a notification error; this operation never waits for codec I/O.
esp_err_t LUNASHELL_audio_set_typewriter_suspended(bool suspended);

typedef enum {
    LUNASHELL_CUE_IDLE = 0,
    LUNASHELL_CUE_DISPATCHED,
    LUNASHELL_CUE_PLAYING,
    LUNASHELL_CUE_COMPLETED,
    LUNASHELL_CUE_DROPPED_BUSY,
    LUNASHELL_CUE_DROPPED_COOLDOWN,
    LUNASHELL_CUE_SUPPRESSED,
    LUNASHELL_CUE_EXPIRED,
    LUNASHELL_CUE_FAILED,
    LUNASHELL_CUE_UNAVAILABLE,
} lunashell_audio_cue_state_t;

typedef struct {
    lunashell_audio_cue_state_t state;
    esp_err_t last_error;
    uint32_t request_sequence;
    uint32_t cue_id;
} lunashell_audio_cue_status_t;

typedef struct {
    bool enabled;
    int64_t cooldown_us;
    int64_t request_expiry_us;
} lunashell_personality_audio_policy_t;

// policy: Immutable build-authored admission settings; copied before the dormant worker starts.
// Exception: Returns and publishes invalid policy, changed preparation or worker preparation failures.
esp_err_t LUNASHELL_audio_prepare_personality(const lunashell_personality_audio_policy_t *policy);
typedef enum {
    LUNASHELL_AUDIO_PERSONALITY = 0,
    LUNASHELL_AUDIO_CODEX,
    LUNASHELL_AUDIO_BOOT,
    LUNASHELL_AUDIO_PET,
    LUNASHELL_AUDIO_SYSTEM,
    LUNASHELL_AUDIO_USER_PCM,
    LUNASHELL_AUDIO_FEEDBACK_GLYPH,
    LUNASHELL_AUDIO_FEEDBACK_TOUCH,
} lunashell_audio_channel_t;

typedef enum {
    LUNASHELL_CODEX_CUE_ACTIVITY = 0,
    LUNASHELL_CODEX_CUE_NOTICE = 1,
} lunashell_codex_audio_kind_t;

typedef enum {
    LUNASHELL_AUDIO_WAVE_PCM = 0,
    LUNASHELL_AUDIO_WAVE_TRIANGLE,
    LUNASHELL_AUDIO_WAVE_SQUARE,
    LUNASHELL_AUDIO_WAVE_SAW,
    LUNASHELL_AUDIO_WAVE_NOISE,
} lunashell_audio_wave_t;

// EFFECT yields to an incoming notice or speech. NOTICE protects important
// feedback. AUTO uses the existing channel and Codex event kind.
typedef enum {
    LUNASHELL_AUDIO_MIX_AUTO = 0,
    LUNASHELL_AUDIO_MIX_EFFECT,
    LUNASHELL_AUDIO_MIX_NOTICE,
} lunashell_audio_mix_role_t;

typedef struct lunashell_audio_request_t {
    const int16_t *samples;
    size_t sample_count;
    uint32_t sample_rate_hz;
    uint32_t cue_id;
    lunashell_audio_channel_t channel;
    lunashell_codex_audio_kind_t kind;
    uint8_t repetitions;
    uint16_t gap_ms;
    lunashell_audio_wave_t wave;
    uint32_t frequency_hz;
    uint16_t gain;
    uint32_t attack_frames;
    uint32_t release_frames;
    uint32_t noise_seed;
    uint32_t user_sounds_revision;
    bool pin_terminal;
    uint32_t feedback_generation;
    int64_t requested_at_us;
#ifdef __cplusplus
    lunashell_audio_mix_role_t mix_role = LUNASHELL_AUDIO_MIX_AUTO;
#else
    lunashell_audio_mix_role_t mix_role;
#endif
} lunashell_audio_request_t;

// request: Immutable PCM or oscillator metadata; PCM stays valid until terminal status.
// status: Receives nonblocking admission; dispatched does not mean audible completion.
// Exception: Returns exact invalid input, policy or preparation error.
esp_err_t LUNASHELL_audio_submit(const lunashell_audio_request_t *request,
    lunashell_audio_cue_status_t *status);
// request_sequence: Nonzero unique identity returned by a successful admission.
// cue_id: Stable identity associated with the sequence.
// status: Receives this request's live or retained terminal state.
// Exception: Returns invalid arguments or ESP_ERR_NOT_FOUND if its bounded record expired.
esp_err_t LUNASHELL_audio_get_cue_status(uint32_t request_sequence, uint32_t cue_id,
    lunashell_audio_cue_status_t *status);
// request_sequence: Exact admitted request.
// cue_id: Stable identity associated with it.
// Exception: Returns invalid arguments or not-found; cancellation is acknowledged by terminal status.
esp_err_t LUNASHELL_audio_cancel_cue(uint32_t request_sequence, uint32_t cue_id);
// request_sequence: Exact pinned request after a terminal observation.
// cue_id: Stable identity associated with it.
// Exception: Returns invalid state for active/unpinned requests, or not-found for absent records.
esp_err_t LUNASHELL_audio_ack_cue(uint32_t request_sequence, uint32_t cue_id);
// suspended: Invalidates outstanding personality cues without replay.
// Exception: Returns the selected route's preparation failure.
esp_err_t LUNASHELL_audio_set_personality_suspended(bool suspended);
// suspended: Invalidates outstanding Codex cues independently of personality.
// Exception: Returns the selected route's preparation failure.
esp_err_t LUNASHELL_audio_set_codex_suspended(bool suspended);
// enabled: Explicit Codex session sound policy.
// Exception: Returns the selected route's preparation failure.
esp_err_t LUNASHELL_audio_set_codex_enabled(bool enabled);

/** Capture mono signed PCM16 when the selected board exposes one microphone. */
esp_err_t LUNASHELL_audio_capture_pcm16(
    int16_t *samples,
    size_t sample_count,
    uint32_t sample_rate_hz,
    float gain_db
);

/** Capture interleaved PCM16 frames from the ES7210 microphone channels. */
esp_err_t LUNASHELL_audio_capture_pcm16_channels(
    int16_t *samples,
    size_t frame_count,
    uint8_t channel_count,
    uint32_t sample_rate_hz,
    float gain_db
);

#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
/**
 * Capture selected microphone channels as interleaved PCM16 at the dedicated
 * 16 kHz voice rate. This path is owned by the voice AFE worker.
 */
esp_err_t LUNASHELL_audio_capture_voice_pcm16(
    int16_t *samples,
    size_t frame_count,
    uint8_t channel_count
);

/** Reconfigure the shared speaker/microphone route for the 16 kHz voice AFE. */
esp_err_t LUNASHELL_audio_prepare_voice_route(void);
#endif

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// quiet: Apply temporary silence to speaker output only.
// Exception: None. The mixer observes the flag at a PCM chunk boundary.
void LUNASHELL_audio_set_face_down_quiet(bool quiet);
#endif

/** Atomically suspend or restore shared codec streams and the I2S transport. */
esp_err_t LUNASHELL_audio_set_standby(bool standby);

#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
/** Start the optional ESP-SR speech-recognition AFE worker. */
esp_err_t LUNASHELL_voice_afe_init(void);

/** Return whether the dedicated 16 kHz AFE worker owns microphone capture. */
bool LUNASHELL_voice_afe_running(void);

/** Return whether the AFE is actively consuming microphone samples. */
bool LUNASHELL_voice_afe_capture_active(void);

/** Cooperatively pause or resume the AFE capture loop. */
esp_err_t LUNASHELL_voice_afe_set_standby(bool standby);
/** Add or remove the independent Performance Mode standby reason. */
esp_err_t LUNASHELL_voice_afe_set_performance_suspended(bool suspended);
/** Yield microphone ownership while the on-device audio diagnostics are open. */
esp_err_t LUNASHELL_voice_afe_set_diagnostic_suspended(bool suspended);

/**
 * Queue already-16-kHz speaker PCM as an AEC reference. The worker interleaves
 * it with microphone channels; callers retain ownership.
 */
esp_err_t LUNASHELL_voice_afe_push_speaker_pcm16(
    const int16_t *samples,
    size_t sample_count,
    uint32_t sample_rate_hz
);
#endif

typedef struct {
    /** Last completely committed target; authoritative only when state_known. */
    bool enabled;
    /** False after any ambiguous component transition until full reconciliation. */
    bool state_known;
    /** Error returned by the component that made the state ambiguous. */
    esp_err_t primary_error;
    /** First coordinator rollback error, retained until reconciliation succeeds. */
    esp_err_t rollback_error;
} LUNASHELL_performance_mode_status_t;

/** Apply the runtime UI-performance profile; the selection is session-scoped. */
esp_err_t LUNASHELL_performance_mode_set_enabled(bool enabled);
bool LUNASHELL_performance_mode_get_enabled(void);
/** Report whether every Performance Mode owner agrees with the committed state. */
void LUNASHELL_performance_mode_get_status(
    LUNASHELL_performance_mode_status_t *status
);

/** Reserve BLE controller DMA before other startup owners fragment internal RAM. */
esp_err_t LUNASHELL_radios_reserve_startup_dma(void);
/**
 * Start the Wi-Fi station lifecycle and BLE advertising with a
 * device-scoped name.
 */
esp_err_t LUNASHELL_radios_init(void);
/** Hardware closure and restoring the next BLE budget are separate outcomes. */
typedef struct {
    esp_err_t cleanup_error;
    esp_err_t dma_reservation_error;
} LUNASHELL_radio_cleanup_result_t;

LUNASHELL_radio_cleanup_result_t LUNASHELL_radios_stop(void);
esp_err_t LUNASHELL_ble_init(void);
/** Explicit telemetry-to-provisioning handoff; call from a service worker. */
esp_err_t LUNASHELL_radios_start_pairing(void);
/** Close provisioning before optionally restoring telemetry on verified Wi-Fi. */
LUNASHELL_radio_cleanup_result_t LUNASHELL_radios_end_pairing(bool restore_telemetry);

#define LUNASHELL_WIFI_MAX_NETWORKS 16
#define LUNASHELL_WIFI_SSID_MAX_LEN 32

typedef struct {
    char ssid[LUNASHELL_WIFI_SSID_MAX_LEN + 1];
    int8_t rssi;
    uint8_t channel;
    bool secured;
} LUNASHELL_wifi_network_t;

typedef struct {
    bool initialized;
    bool started;
    bool scanning;
    bool credentials_configured;
    bool connection_state_valid;
    bool connect_requested;
    bool connected;
    bool ip_acquired;
    bool reconnect_pending;
    bool rssi_valid;
    esp_err_t rssi_error;
    int64_t rssi_sampled_at_us;
    int8_t rssi;
    uint8_t channel;
    uint16_t last_disconnect_reason;
    uint32_t event_sequence;
    uint32_t connect_attempt_count;
    uint32_t association_count;
    uint32_t reconnect_attempt_count;
    uint32_t disconnect_count;
    uint32_t reconnect_delay_ms;
    esp_err_t last_error;
    bool bssid_valid;
    uint8_t bssid[6];
    char ssid[LUNASHELL_WIFI_SSID_MAX_LEN + 1];
    char ip_address[16];
    char netmask[16];
    char gateway[16];
    char mac_address[18];
} LUNASHELL_wifi_status_t;

/**
 * Initialize one event-driven ESP-IDF station lifecycle.
 *
 * A profile previously stored by ESP-IDF is connected automatically.
 */
esp_err_t LUNASHELL_wifi_init(void);
esp_err_t LUNASHELL_wifi_stop(void);

/**
 * Apply a station profile and connect. The password is never written to logs.
 *
 * When persist is true ESP-IDF stores the profile in NVS.
 */
esp_err_t LUNASHELL_wifi_connect(const char *ssid, const char *password, bool persist);

/** Authentication admitted for an explicitly selected scan result. */
typedef enum {
    LUNASHELL_WIFI_SELECTED_OPEN,
    LUNASHELL_WIFI_SELECTED_WPA2,
    LUNASHELL_WIFI_SELECTED_WPA3,
    LUNASHELL_WIFI_SELECTED_WPA2_WPA3,
} LUNASHELL_wifi_selected_security_t;

/** An exact scanned AP, retained in the station profile when persisted. */
typedef struct {
    uint8_t bssid[6];
    LUNASHELL_wifi_selected_security_t security;
} LUNASHELL_wifi_selection_t;

/**
 * Connect to one explicitly selected AP with at least its selected security.
 * Persisting the profile also pins the AP BSSID and therefore restricts roaming.
 * The password is never written to logs.
 */
esp_err_t LUNASHELL_wifi_connect_selected(const char *ssid, const char *password,
                                         bool persist, const LUNASHELL_wifi_selection_t *selection);

/**
 * Stop reconnect attempts while leaving the station driver available.
 */
esp_err_t LUNASHELL_wifi_disconnect(void);

// No parameters: shorten one existing reconnect wait after a completed wake.
// Exception: Returns timer/owner errors; never starts a new connection intent.
esp_err_t LUNASHELL_wifi_expedite_reconnect(void);

/**
 * Start one asynchronous all-channel scan.
 */
esp_err_t LUNASHELL_wifi_start_scan(void);

/**
 * Copy fixed scan results and the immutable connection state.
 */
size_t LUNASHELL_wifi_get_networks(LUNASHELL_wifi_network_t *networks, size_t capacity);
void LUNASHELL_wifi_get_status(LUNASHELL_wifi_status_t *status);
// No parameters: acquisition cadence requests a fresh measurement from the Wi-Fi owner.
// Exception: Returns original driver, locking, read or publication errors; an inactive link has no sample.
esp_err_t LUNASHELL_wifi_refresh_signal(void);

/** Start/stop secure stock ESP-IDF BLE Wi-Fi provisioning. */
typedef enum {
    LUNASHELL_PROVISIONING_STATE_IDLE = 0,
    LUNASHELL_PROVISIONING_STATE_STARTING,
    LUNASHELL_PROVISIONING_STATE_WAITING_FOR_APP,
    LUNASHELL_PROVISIONING_STATE_CREDENTIALS_RECEIVED,
    LUNASHELL_PROVISIONING_STATE_CONNECTING,
    LUNASHELL_PROVISIONING_STATE_SUCCESS,
    LUNASHELL_PROVISIONING_STATE_FAILED,
    LUNASHELL_PROVISIONING_STATE_STOPPING,
    LUNASHELL_PROVISIONING_STATE_DEINITIALIZING,
    LUNASHELL_PROVISIONING_STATE_STOPPED,
    LUNASHELL_PROVISIONING_STATE_POISONED,
    LUNASHELL_PROVISIONING_STATE_UNAVAILABLE,
} LUNASHELL_provisioning_state_t;

typedef enum {
    LUNASHELL_PROVISIONING_FAILURE_NONE = 0,
    LUNASHELL_PROVISIONING_FAILURE_AUTHENTICATION,
    LUNASHELL_PROVISIONING_FAILURE_ACCESS_POINT_NOT_FOUND,
    LUNASHELL_PROVISIONING_FAILURE_UNKNOWN,
} LUNASHELL_provisioning_failure_reason_t;

// buffer: Caller-owned BLE identity, without any provisioning secret.
// size: Destination capacity including the terminator.
// Returns the original identity preparation error.
esp_err_t LUNASHELL_provisioning_prepare_identity(char *buffer, size_t size);

esp_err_t LUNASHELL_provisioning_init(void);
esp_err_t LUNASHELL_provisioning_start(void);
esp_err_t LUNASHELL_provisioning_stop(void);
/** Release provisioning BLE ownership before starting telemetry NimBLE. */
esp_err_t LUNASHELL_provisioning_deinit_for_ble(void);
/** True while the provisioning manager owns, or is changing, BLE lifecycle. */
bool LUNASHELL_provisioning_initialized(void);
bool LUNASHELL_provisioning_active(void);
LUNASHELL_provisioning_state_t LUNASHELL_provisioning_state(void);
LUNASHELL_provisioning_failure_reason_t LUNASHELL_provisioning_failure_reason(void);
esp_err_t LUNASHELL_provisioning_connection_summary(char *buffer, size_t buffer_size);
const char *LUNASHELL_provisioning_service_name(void);
const char *LUNASHELL_provisioning_qr_payload(void);
const char *LUNASHELL_provisioning_pop(void);
/** Copy the active pairing QR without returning shared mutable storage. */
esp_err_t LUNASHELL_provisioning_copy_qr(char *buffer, size_t buffer_size, uint32_t session_id);

typedef enum {
    LUNASHELL_PAIRING_ACTION_START,
    LUNASHELL_PAIRING_ACTION_RETRY,
    LUNASHELL_PAIRING_ACTION_CANCEL,
} LUNASHELL_pairing_action_t;

/** The service owns the active Wi-Fi provisioning deadline. */
enum { LUNASHELL_PAIRING_SESSION_TIMEOUT_SECONDS = 5 * 60 };

/** Initialize the internal-stack async pairing controller; never opens BLE. */
esp_err_t LUNASHELL_pairing_service_init(void);
/** Submit one explicit action against the currently observed attempt identity. */
esp_err_t LUNASHELL_pairing_request(LUNASHELL_pairing_action_t action, uint32_t expected_attempt_id);

typedef enum {
    LUNASHELL_CODEX_LINK_ACTION_START_PAIRING,
    LUNASHELL_CODEX_LINK_ACTION_START_DISCOVERY,
    LUNASHELL_CODEX_LINK_ACTION_CANCEL,
    // Admitted only after the user confirms replacing an existing association.
    LUNASHELL_CODEX_LINK_ACTION_REPLACE_PAIRING,
    // Explicit confirmation removes only CCP association records, never Wi-Fi or preferences.
    LUNASHELL_CODEX_LINK_ACTION_FORGET_PAIRING,
} LUNASHELL_codex_link_action_t;

/** No parameters: initialize the bounded CCP1 commissioning and liveness owner. */
esp_err_t LUNASHELL_codex_link_service_init(void);
// No parameters: prompt the existing retained-link worker after wake or acquired IP.
// Exception: Returns owner/notification errors; admission never proves PC presence.
esp_err_t LUNASHELL_codex_link_notify_network_ready(void);
/** action: Explicit pairing, confirmed replacement, discovery, or cancellation request. */
/** expected_attempt_id: Exact canonical attempt observed by the caller. */
esp_err_t LUNASHELL_codex_link_request(
    LUNASHELL_codex_link_action_t action,
    uint32_t expected_attempt_id
);
/** buffer: Caller-owned destination for six characters and a terminator. */
/** buffer_size: Exact writable destination capacity. */
/** expected_attempt_id: Exact active pairing attempt observed by the caller. */
esp_err_t LUNASHELL_codex_link_copy_pairing_code(
    char *buffer,
    size_t buffer_size,
    uint32_t expected_attempt_id
);

// expected_request_id: Exact currently displayed request, bound before confirmation.
// choice_id: Stable semantic option selected and explicitly confirmed on Cody.
// Exception: Returns state, expiry, identity or mailbox admission errors; admission is not delivery.
esp_err_t LUNASHELL_codex_event_reply(const char *expected_request_id, const char *choice_id);

// expected_request_id: Exact authenticated assistant-response event identity.
// segment: Exact zero-based segment whose speech actually completed.
// Exception: Returns stale event, invalid identity or unavailable link errors.
esp_err_t LUNASHELL_codex_reply_speech_completed(const char *expected_request_id, uint16_t segment);

// No parameters: removes retained private reply speech and acknowledgement after opt-out.
// Exception: Returns the original canonical snapshot publication failure.
esp_err_t LUNASHELL_codex_clear_reply_speech(void);
// request_id: Exact canonical pending-question identity explicitly selected on Cody.
// Exception: Returns actual state, freshness, deadline or canonical publication errors.
esp_err_t LUNASHELL_codex_event_select(const char *request_id);
// expected_request_id: Exact non-question or terminal interaction explicitly dismissed.
// Exception: Rejects dismissal of an unanswered question or a newer request.
esp_err_t LUNASHELL_codex_event_dismiss(const char *expected_request_id);

// offset: Requested first row of the authenticated Events page.
// Exception: Returns admission errors without changing the visible owner page.
esp_err_t LUNASHELL_codex_inbox_page(uint8_t offset);

// request_id: Exact published ready reply selected for dismissal.
// Exception: Returns an identity/freshness error or admits one idempotent dismissal.
esp_err_t LUNASHELL_codex_inbox_dismiss(const char *request_id);

#ifdef __cplusplus
}
#endif
