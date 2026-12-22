#include "CODY_pixel_demo.hpp"

#include <algorithm>
#include <cmath>

#include "esp_log.h"
#include "muse_pixel.h"

namespace CODY {
namespace {

constexpr char kTag[] = "CODY_pixel_demo";
// The Tamagotchi branch uses these awake-time intervals for transient expressions.
constexpr uint64_t kExpressionUs = 3000000;
constexpr uint64_t kIdleVariationUs = 20000000;
// viewport: Logical artwork and tap bounds from the display adapter.
constexpr CODY2D::Rect avatar_bounds(LogicalRect viewport)
{
    return {viewport.x, viewport.y, viewport.width, viewport.height};
}

// state: Display-owned mascot frame, borrowed until all submitted strips retire.
// strip: Native RGB565 tile, already cleared by the existing UI compositor.
// first_row: Logical origin of the borrowed tile.
// first_column: Logical horizontal origin of the borrowed tile.
// Exception: Preserves the avatar raster error.
esp_err_t draw_mascot_rows(const void *state, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    const auto *view = static_cast<const PixelDemoView *>(state);
    if (view == nullptr || !view->visible) return ESP_ERR_INVALID_STATE;
    return draw_pixel_avatar_rows(view->frames[view->write_buffer], avatar_bounds(view->visual_viewport),
        strip, first_row, first_column);
}

} // namespace

// motion: Motion state owned by the physical display or a separate host preview.
// sample: Canonical or explicitly synthetic acceleration and display orientation.
// now_us: Monotonic observation time after the sample was obtained.
void advance_pixel_demo_motion(PixelDemoMotionState &motion, const PixelDemoMotion &sample, int64_t now_us)
{
    constexpr int64_t kMaximumAgeUs = 500000;
    if (!sample.valid || sample.sampled_at_us <= 0 || now_us < sample.sampled_at_us ||
        now_us - sample.sampled_at_us > kMaximumAgeUs ||
        !std::isfinite(sample.acceleration_x) || !std::isfinite(sample.acceleration_y) ||
        std::fabs(sample.acceleration_x) > 256 || std::fabs(sample.acceleration_y) > 256 ||
        (sample.rendering_rotation_degrees != 0 && sample.rendering_rotation_degrees != 90 &&
         sample.rendering_rotation_degrees != 180 && sample.rendering_rotation_degrees != 270)) {
        motion = {};
        return;
    }
    const bool angular_valid = sample.angular_valid && std::isfinite(sample.angular_velocity_x) &&
        std::isfinite(sample.angular_velocity_y) && std::isfinite(sample.angular_velocity_z) &&
        std::fabs(sample.angular_velocity_x) <= 4000 && std::fabs(sample.angular_velocity_y) <= 4000 &&
        std::fabs(sample.angular_velocity_z) <= 4000;
    motion.rendering_rotation_degrees = sample.rendering_rotation_degrees;
    if (motion.primed && sample.sampled_at_us == motion.sampled_at_us) {
        motion.surprised = motion.surprised_sample_us > 0 &&
            now_us - motion.surprised_sample_us < 700000;
        return;
    }
    if (!motion.primed || sample.sampled_at_us < motion.sampled_at_us ||
        sample.sampled_at_us - motion.sampled_at_us > kMaximumAgeUs) {
        motion = {};
        motion.baseline_x = sample.acceleration_x;
        motion.baseline_y = sample.acceleration_y;
        motion.sampled_at_us = sample.sampled_at_us;
        motion.rendering_rotation_degrees = sample.rendering_rotation_degrees;
        motion.primed = true;
        return;
    }

    const float seconds = static_cast<float>(sample.sampled_at_us - motion.sampled_at_us) / 1000000.0f;
    const float baseline_blend = -std::expm1(-seconds / 1.2f);
    motion.baseline_x += (sample.acceleration_x - motion.baseline_x) * baseline_blend;
    motion.baseline_y += (sample.acceleration_y - motion.baseline_y) * baseline_blend;
    // The existing board mapping is panel X = IMU Y and panel Y = IMU X.
    // Keep offsets in panel coordinates so a rotation never corrupts the filter.
    const float panel_x = sample.acceleration_y - motion.baseline_y;
    const float panel_y = sample.acceleration_x - motion.baseline_x;
    const float gyro_x = angular_valid ? sample.angular_velocity_x : 0.0f;
    const float gyro_y = angular_valid ? sample.angular_velocity_y : 0.0f;
    const float gyro_z = angular_valid ? sample.angular_velocity_z : 0.0f;
    const float angular_speed = std::sqrt(gyro_x * gyro_x + gyro_y * gyro_y + gyro_z * gyro_z);
    if (angular_speed >= 90.0f || std::hypot(panel_x, panel_y) >= 5.0f) {
        // Repeated motion extends the expression; an old sample never does.
        motion.surprised_sample_us = sample.sampled_at_us;
    }
    motion.surprised = motion.surprised_sample_us > 0 &&
        now_us - motion.surprised_sample_us < 700000;
    const float blend = -std::expm1(-seconds / 0.15f);
    const float target_x = std::clamp(3.0f * std::tanh(-panel_x / 3.0f) -
        2.0f * std::tanh(gyro_y / 80.0f), -4.0f, 4.0f);
    const float target_y = std::clamp(3.0f * std::tanh(-panel_y / 3.0f) -
        2.0f * std::tanh(gyro_x / 80.0f), -4.0f, 4.0f);
    motion.offset_x += (target_x - motion.offset_x) * blend;
    motion.offset_y += (target_y - motion.offset_y) * blend;
    motion.sampled_at_us = sample.sampled_at_us;
}

// style: Artwork composition receiving bounded motion and gaze offsets.
// motion: Previously advanced display-owner motion state.
void apply_pixel_demo_motion(MuseVisualStyle &style, const PixelDemoMotionState &motion)
{
    float motion_x = motion.offset_x;
    float motion_y = motion.offset_y;
    switch (motion.rendering_rotation_degrees) {
    case 90: motion_x = motion.offset_y; motion_y = -motion.offset_x; break;
    case 180: motion_x = -motion.offset_x; motion_y = -motion.offset_y; break;
    case 270: motion_x = -motion.offset_y; motion_y = motion.offset_x; break;
    default: break;
    }
    style.pose.body_x = std::clamp(style.pose.body_x + motion_x, -8.0f, 8.0f);
    style.pose.body_y = std::clamp(style.pose.body_y + motion_y, -8.0f, 8.0f);
    style.pose.gaze_x = std::clamp(style.pose.gaze_x + motion_x * 0.15f, -1.0f, 1.0f);
    style.pose.gaze_y = std::clamp(style.pose.gaze_y + motion_y * 0.15f, -1.0f, 1.0f);
}

// view: Display-owned motion response, independent of the showcase clock.
// sample: Validated canonical acceleration and applied display orientation.
// now_us: Monotonic observation time after the snapshot read.
void observe_pixel_demo_motion(PixelDemoView &view, const PixelDemoMotion &sample, int64_t now_us)
{
    advance_pixel_demo_motion(view.motion, sample, now_us);
}

esp_err_t set_pixel_demo_viewport(PixelDemoView &view, LogicalRect viewport)
{
    if (viewport.width < kPixelAvatarGridSize || viewport.width != viewport.height ||
        viewport.width > CODY2D::kMaxDimension ||
        static_cast<uint32_t>(viewport.x) + viewport.width > 65535U ||
        static_cast<uint32_t>(viewport.y) + viewport.height > 65535U) {
        ESP_LOGE(kTag, "Mascot viewport rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    view.visual_viewport = viewport;
    return ESP_OK;
}

// view: Last successfully retired indexed frame, including its actual viewport.
// point: Acquired logical touch coordinate.
// Exception: None. Hidden artwork, particles and empty cells are outside the target.
bool pixel_demo_head_at(const PixelDemoView &view, CODY2D::Point point)
{
    const auto &area = view.retired_viewport;
    if (!view.visible || !view.retired_valid || !area.contains(point.x, point.y)) return false;
    const int x = (point.x - area.x) * kPixelAvatarGridSize / area.width;
    const int y = (point.y - area.y) * kPixelAvatarGridSize / area.height;
    const auto ink = view.frames[1U - view.write_buffer].cells[y * kPixelAvatarGridSize + x];
    // The upper coat shares its inks with the feet. Face and cheek inks move with Muse.
    return (y <= 33 && ink >= MUSE_PX_FUR_DARK && ink <= MUSE_PX_RIM) ||
        (ink >= MUSE_PX_FACE_DARK && ink <= MUSE_PX_MOUTH);
}

// view: Display-owned state and two borrowed indexed frames.
// active_us: Existing awake clock, excluding standby.
// content: Mascot-only scene callback and its centered draw bounds.
// activity: Current Home work pose admitted by the display owner, or standalone showcase.
// acting: Optional local pet expression; its timing and state come from the display owner.
// audio_level: Normalized current playback level supplied by the display owner.
// audio_driven: Whether actual playback and silence own the speaking animation.
// Exception: Rejects a negative or reversed clock.
esp_err_t prepare_pixel_demo(PixelDemoView &view, int64_t active_us, SceneContent &content, PixelDemoActivity activity,
    const PixelDemoActing *acting, float audio_level, bool audio_driven)
{
    if (active_us < 0 || (view.visible && active_us < view.observed_active_us)) {
        ESP_LOGE(kTag, "Mascot clock rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    if (view.visible) {
        const auto delta = static_cast<uint64_t>(active_us - view.observed_active_us);
        view.elapsed_us += delta;
        if (view.manual && view.manual_playing) view.manual_elapsed_us += delta;
    }
    view.observed_active_us = active_us;
    view.visible = true;

    auto pose = acting ? acting->pose : view.showcase.sample(view.elapsed_us / 1000U);
    if (view.manual) {
        uint32_t pose_ms = static_cast<uint32_t>(std::min<uint64_t>(view.manual_elapsed_us / 1000U, UINT32_MAX));
        if (view.manual_pose == PixelAvatarPose::Sleep) pose_ms = std::min(pose_ms, uint32_t{1020});
        const auto emotion = activity == PixelDemoActivity::ConnectionLost ? MuseEmotion::Sadness : MuseEmotion::None;
        pose = {view.manual_pose, pose_ms, view.manual_working, view.manual_symbol, emotion};
    } else if (!acting && activity != PixelDemoActivity::Showcase && view.elapsed_us >= kPixelDemoWakingUs) {
        const auto pose_ms = static_cast<uint32_t>(view.elapsed_us / 1000U);
        if (activity == PixelDemoActivity::Thinking || activity == PixelDemoActivity::Typing) {
            pose = {PixelAvatarPose::Thinking, pose_ms, activity == PixelDemoActivity::Typing, MuseSymbol::None};
        } else if (pose.pose == PixelAvatarPose::Thinking || pose.working) {
            // The artistic showcase must not pose as live work on ordinary Home.
            pose = {PixelAvatarPose::Idle, pose_ms, false, MuseSymbol::None};
        }
    }
    uint32_t reaction_ms = kPixelAvatarReactionMs;
    if (view.reaction_active) {
        const uint64_t elapsed_ms = (view.elapsed_us - view.reaction_started_us) / 1000U;
        reaction_ms = static_cast<uint32_t>(std::min<uint64_t>(elapsed_ms, kPixelAvatarReactionMs));
        view.reaction_active = reaction_ms < kPixelAvatarReactionMs;
    }
    const uint64_t tap_age_us = view.elapsed_us - view.reaction_started_us;
    if (view.tap_expression_active && tap_age_us >= kExpressionUs) {
        view.tap_expression_active = false;
    }
    auto style = view.visual_style;
    if (view.suppress_particles) style.particles.count = 0;
    if (acting) {
        style.face = acting->face;
        style.pose = acting->body;
        if (acting->resting) style.particles.count = 0;
    }
    if (!acting || !acting->resting) {
        apply_pixel_demo_motion(style, view.motion);
        if (acting) {
            // On a tilt the uphill mitten lifts as the body leans against gravity.
            style.pose.left_hand_y = std::clamp(style.pose.left_hand_y - std::max(0.0f, style.pose.body_x), -8.0f, 8.0f);
            style.pose.right_hand_y = std::clamp(style.pose.right_hand_y + std::min(0.0f, style.pose.body_x), -8.0f, 8.0f);
        }
    }
    const bool showing_tap = !acting && !view.manual && view.tap_expression_active;
    view.prepared_surprise = !acting && view.motion.surprised && !showing_tap && !view.reaction_active && !view.manual &&
        pose.pose != PixelAvatarPose::Waking && pose.pose != PixelAvatarPose::Sleep &&
        (style.face.left_eye == MuseEyeStyle::Automatic || style.face.right_eye == MuseEyeStyle::Automatic ||
         style.face.mouth == MuseMouthStyle::Automatic);
    // A real touch or motion reaction owns one coherent face and icon while visible.
    // The showcase clock continues independently while the reaction is shown.
    if (showing_tap) {
        pose = {PixelAvatarPose::Idle, static_cast<uint32_t>(tap_age_us / 1000U), false,
            MuseSymbol::Heart, MuseEmotion::Joy};
    } else if (view.prepared_surprise) {
        pose = {PixelAvatarPose::Idle, 0, false, MuseSymbol::Exclamation, MuseEmotion::Fear};
    }
    style.symbol.symbol = pose.symbol;
    style.emotion = pose.emotion;
    view.prepared_symbol = pose.symbol;
    view.prepared_working = pose.working;
    view.prepared_emotion = pose.emotion;
    view.prepared_tap_sequence = showing_tap ? view.tap_sequence : 0;

    // The incidental thoughtful mouth belongs to plain idle.
    const uint64_t since_interaction = view.elapsed_us - view.last_interaction_us;
    const bool neutral_idle = !acting && !view.manual && pose.emotion == MuseEmotion::None &&
        pose.pose == PixelAvatarPose::Idle && !pose.working && pose.symbol == MuseSymbol::None;
    if (neutral_idle && since_interaction >= kIdleVariationUs &&
        since_interaction % kIdleVariationUs < kExpressionUs &&
        style.face.mouth == MuseMouthStyle::Automatic) {
        style.face.mouth = MuseMouthStyle::Thoughtful;
    }
    if (view.manual && !view.manual_playing && view.retired_valid && !view.manual_needs_compose) {
        view.frames[view.write_buffer] = view.frames[1U - view.write_buffer];
        // The copied pixels retain their original semantics until a new frame is composed.
        view.prepared_symbol = view.retired_symbol;
        view.prepared_working = view.retired_working;
        view.prepared_surprise = view.retired_surprise;
        view.prepared_emotion = view.retired_emotion;
        view.prepared_tap_sequence = view.retired_tap_sequence;
    } else {
        compose_pixel_avatar(view.frames[view.write_buffer], pose.pose,
            static_cast<uint32_t>((view.manual ? view.manual_elapsed_us : view.elapsed_us) / 1000U), pose.pose_ms,
            reaction_ms, audio_level, pose.working, style, audio_driven);
    }

    if (acting && acting->dim) {
        // Halve each native RGB565 channel while retaining contrast in the pixel grid.
        auto &frame = view.frames[view.write_buffer];
        for (auto &color : frame.palette) color = (color >> 1) & 0x7befU;
        for (auto &color : frame.dim_palette) color = (color >> 1) & 0x7befU;
    }
    if (view.override_background) {
        view.frames[view.write_buffer].palette[0] = view.background_color;
        view.frames[view.write_buffer].dim_palette[0] = view.background_color;
    }
    const auto viewport = avatar_bounds(view.visual_viewport);
    const DamageRect mascot_bounds{viewport.x, viewport.y,
        static_cast<uint16_t>(viewport.x + viewport.width),
        static_cast<uint16_t>(viewport.y + viewport.height)};
    if (!view.retired_valid) {
        view.damage.rectangles[0] = viewport;
        view.damage.count = 1;
    } else if (view.retired_viewport.x != view.visual_viewport.x ||
               view.retired_viewport.y != view.visual_viewport.y ||
               view.retired_viewport.width != view.visual_viewport.width ||
               view.retired_viewport.height != view.visual_viewport.height) {
        // Clear both the prior presentation and the new one; changed cells
        // alone cannot describe a translated or resized artwork.
        const auto old = avatar_bounds(view.retired_viewport);
        const auto left = std::min(old.x, viewport.x);
        const auto top = std::min(old.y, viewport.y);
        const auto right = std::max<uint32_t>(old.x + old.width, viewport.x + viewport.width);
        const auto bottom = std::max<uint32_t>(old.y + old.height, viewport.y + viewport.height);
        view.damage.rectangles[0] = {left, top, static_cast<uint16_t>(right - left),
            static_cast<uint16_t>(bottom - top)};
        view.damage.count = 1;
    } else {
        plan_pixel_avatar_damage(view.frames[1U - view.write_buffer],
            view.frames[view.write_buffer], viewport, view.damage);
    }
    content.bounds = mascot_bounds;
    content.state = &view;
    content.draw_rows = draw_mascot_rows;
    return ESP_OK;
}

// view: Fully retired mascot frame whose grid becomes the damage baseline.
void retire_pixel_demo(PixelDemoView &view)
{
    if (view.prepared_emotion == MuseEmotion::None) {
        view.retired_emotion_sequence = 0;
    } else if (!view.retired_valid || view.prepared_emotion != view.retired_emotion ||
        view.prepared_tap_sequence != view.retired_tap_sequence) {
        if (++view.expression_sequence == 0) ++view.expression_sequence;
        view.retired_emotion_sequence = view.expression_sequence;
    }
    view.retired_emotion = view.prepared_emotion;
    view.retired_tap_sequence = view.prepared_tap_sequence;
    view.retired_symbol = view.prepared_symbol;
    view.retired_working = view.prepared_working;
    view.retired_surprise = view.prepared_surprise;
    view.manual_needs_compose = false;
    view.retired_viewport = view.visual_viewport;
    view.write_buffer = static_cast<uint8_t>(1U - view.write_buffer);
    view.retired_valid = true;
    view.damage.count = 0;
}

// view: Hidden or invalidated mascot; retain the clock and discard touch ownership.
void hide_pixel_demo(PixelDemoView &view)
{
    view.visible = false;
    view.retired_valid = false;
    view.reaction_active = false;
    view.tap_expression_active = false;
    view.touch_candidate = false;
    view.retired_emotion = MuseEmotion::None;
    view.retired_emotion_sequence = 0;
    view.retired_tap_sequence = 0;
    view.motion = {};
}

// view: Serialized contact owner; no hardware or semantic state is changed here.
// point: Logical position from a successful acquired report.
// pressed: Current acquired contact state.
// pressed_edge: First sample of a new physical contact.
// sampled_at_us: Original acquisition timestamp, independent of animation time.
// display_revision: Mapping generation of the completely displayed page.
// Returns true once for a recognized tap, without starting its visual reaction.
bool observe_pixel_demo_touch(PixelDemoView &view, CODY2D::Point point,
    bool pressed, bool pressed_edge, int64_t sampled_at_us, uint32_t display_revision)
{
    if (pressed_edge) {
        view.touch_origin = point;
        view.touch_started_us = sampled_at_us;
        view.touch_sampled_us = sampled_at_us;
        view.touch_revision = display_revision;
        view.touch_candidate = view.visible && view.retired_valid && sampled_at_us > 0 &&
            (view.fixed_touch_bounds ? view.viewport : view.retired_viewport).contains(point.x, point.y);
        if (view.touch_candidate) view.last_interaction_us = view.elapsed_us;
        return false;
    }
    if (!view.touch_candidate) return false;
    const int64_t elapsed_us = sampled_at_us - view.touch_started_us;
    const int dx = point.x - view.touch_origin.x;
    const int dy = point.y - view.touch_origin.y;
    if (!view.visible || !view.retired_valid || view.touch_revision != display_revision ||
        sampled_at_us <= view.touch_sampled_us || elapsed_us > 450000 ||
        (pressed && dx * dx + dy * dy > 144)) {
        view.touch_candidate = false;
        return false;
    }
    view.touch_sampled_us = sampled_at_us;
    if (pressed) return false;

    view.touch_candidate = false;
    return elapsed_us >= 30000;
}

// view: Visible mascot whose semantic tap was accepted before presentation.
void start_pixel_demo_reaction(PixelDemoView &view)
{
    if (!view.visible || !view.retired_valid) return;
    if (++view.tap_sequence == 0) ++view.tap_sequence;
    view.reaction_started_us = view.elapsed_us;
    view.reaction_active = true;
    view.tap_expression_active = true;
}

} // namespace CODY
