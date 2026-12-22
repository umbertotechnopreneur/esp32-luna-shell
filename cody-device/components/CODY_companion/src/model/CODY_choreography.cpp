/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_choreography.hpp"
#include "CODY_voice_levels.hpp"

namespace CODY {

// pet: Single local expression and measured energy selected for the visible Home.
// now_us: Monotonic frame time after acquisition.
// Exception: None. All offsets stay within the existing Muse art controls.
PixelDemoActing ChoreographyService::home(const StandalonePetView &pet, int64_t now_us)
{
    using Expression = StandalonePetExpression;
    using Energy = StandalonePetEnergy;
    PixelDemoActing art{};
    const int64_t age = std::max<int64_t>(0, now_us - pet.expression_started_at_us) / 1000;
    art.pose.pose_ms = static_cast<uint32_t>(std::min<int64_t>(age, UINT32_MAX));
    switch (pet.expression) {
    case Expression::Calm:
    case Expression::WantsAffection:
        if (pet.energy == Energy::Hungry) {
            art.pose.symbol = MuseSymbol::Tension;
            art.face.mouth = MuseMouthStyle::Thoughtful;
            art.body.eye_openness = 0.72f;
        } else if (pet.energy == Energy::Feeding) {
            art.face.mouth = MuseMouthStyle::Grin;
            art.body.right_hand_y = -2.0f;
        } else if (pet.expression == Expression::WantsAffection) {
            art.pose.symbol = MuseSymbol::Question;
            art.body.gaze_y = -0.4f;
        }
        break;
    case Expression::Content:
        art.pose.symbol = MuseSymbol::Heart;
        art.pose.emotion = MuseEmotion::Joy;
        art.face.left_eye = art.face.right_eye = MuseEyeStyle::Happy;
        art.body.body_x = 1.2f;
        break;
    case Expression::Startled:
        art.pose.pose = PixelAvatarPose::Error;
        art.pose.symbol = MuseSymbol::Sweat;
        art.pose.emotion = MuseEmotion::Fear;
        art.body.left_hand_y = art.body.right_hand_y = -4.0f;
        break;
    case Expression::Playful: {
        const float t = std::min(1.0f, art.pose.pose_ms / 560.0f);
        art.body.body_y = -24.0f * t * (1.0f - t);
        art.body.left_hand_y = art.body.right_hand_y = art.body.body_y * 0.6f;
        art.face.mouth = MuseMouthStyle::Grin;
        art.pose.symbol = MuseSymbol::Exclamation;
        break;
    }
    case Expression::Dozing:
    case Expression::Sleeping:
        art.resting = true;
        art.dim = pet.night && pet.expression == Expression::Sleeping;
        art.body.motion = 0.35f;
        art.body.breathing_speed = 0.8f;
        art.body.eye_openness = 0.35f;
        art.pose.symbol = MuseSymbol::Sleep;
        if (pet.expression == Expression::Sleeping) {
            art.pose.pose = PixelAvatarPose::Sleep;
            art.pose.pose_ms = 1020; // Hold the eyes-closed frame before the power-off fade.
            art.face.left_eye = art.face.right_eye = MuseEyeStyle::Closed;
        }
        break;
    case Expression::Waking:
        art.pose.pose = PixelAvatarPose::Waking;
        break;
    }
    return art;
}

// state: Voice turn and playback ownership.
// error: First visible failure, including locally rejected actions.
// Exception: None. Passive review retains a neutral portrait.
static MuseShowcasePose voice_pose(const RecordedVoiceState &state, esp_err_t error)
{
    using Phase = RecordedVoicePhase;
    using Pose = PixelAvatarPose;
    using Symbol = MuseSymbol;
    if (error != ESP_OK || state.phase == Phase::Error || state.phase == Phase::Idle)
        return {Pose::Error, 0, false, Symbol::Sweat};
    switch (state.phase) {
    case Phase::LiveConnecting:
        if (!state.resuming_live) return {Pose::Thinking, 0, false, Symbol::Thinking};
        [[fallthrough]];
    case Phase::Recording:
        return {Pose::Listening, 0, false, Symbol::None};
    case Phase::Live:
        return {state.announcing ? Pose::Reply : Pose::Listening, 0, false, Symbol::None};
    case Phase::Introducing:
    case Phase::Previewing:
        return {state.announcing ? Pose::Reply : Pose::Idle, 0, false, Symbol::None};
    case Phase::Transcribing:
    case Phase::Sending:
        return {Pose::Thinking, 0, state.phase == Phase::Transcribing, Symbol::Thinking};
    case Phase::Speaking:
        return {Pose::Reply, 0, false, Symbol::None};
    case Phase::Draft:
        return {Pose::Idle, 0, false, Symbol::Question};
    default:
        return {Pose::Idle, 0, false, Symbol::None};
    }
}

// state: Borrowed voice generation and phase.
// visible_error: Failure shown alongside the portrait.
// audio: Current projection shared with the recording ribbon.
// read_error: Original observation error.
// now_us: Clock sampled after acquisition.
// Exception: None. The pose clock restarts only on a new turn or action.
VoiceCue ChoreographyService::voice(const RecordedVoiceState &state, esp_err_t visible_error,
    const LUNASHELL::AudioSnapshot &audio, esp_err_t read_error, int64_t now_us)
{
    VoiceCue cue{};
    auto &pose = cue.art.pose;
    pose = voice_pose(state, visible_error);
    if (started_us_ < 0 || now_us < started_us_ || generation_ != state.generation ||
        pose_ != pose.pose || working_ != pose.working) {
        started_us_ = now_us;
        generation_ = state.generation;
        pose_ = pose.pose;
        working_ = pose.working;
    }
    pose.pose_ms = static_cast<uint32_t>(std::min<int64_t>((now_us - started_us_) / 1000, UINT32_MAX));
    uint32_t mean = 0;
    if (pose_ == PixelAvatarPose::Reply) {
        const auto &playback = audio.playback;
        if (read_error == ESP_OK && current_voice_level(playback, now_us) &&
            playback.state == LUNASHELL::PlaybackState::Playing && playback.level_valid &&
            playback.mean_level <= 32768U) mean = playback.mean_level;
    } else if (pose_ == PixelAvatarPose::Listening) {
        const auto start = state.phase == RecordedVoicePhase::Recording ?
            now_us - static_cast<int64_t>(state.elapsed_ms) * 1000 : started_us_;
        mean = microphone_mean(audio, read_error, now_us, start);
    }
    cue.level = static_cast<float>(mean) / (mean + 800.0f);
    return cue;
}

} // namespace CODY
