#pragma once
#include <cstddef>
#include <cstdint>
namespace CODY {
enum class CodexAudioCue : uint32_t {
    None = 0,
    Working = 0x43430001U,
    Reading = 0x43430002U,
    Editing = 0x43430003U,
    Running = 0x43430004U,
    ResponseReady = 0x43430005U,
    Paused = 0x43430006U,
    Interrupted = 0x43430007U,
    SessionEnded = 0x43430008U,
    ConnectionLost = 0x43430009U,
    ConnectionRestored = 0x4343000AU,
    Question = 0x4343000BU,
    AnswerReceived = 0x4343000CU,
    ChecksPassed = 0x4343000DU,
    ChecksFailed = 0x4343000EU,
    ApprovalRequired = 0x4343000FU,
    QuestionReminder = 0x43430010U,
    BookmarkSaved = 0x43430011U,
    QuestionsOpen = 0x43430018U,
    ActivityOpen = 0x43430019U,
    BatteryLow = 0x43430020U,
    Charging = 0x43430021U,
    WifiConnected = 0x43430022U,
    WifiLost = 0x43430023U,
    PcConnected = 0x43430024U,
    PcLost = 0x43430025U,
    ProvisioningFailed = 0x43430026U,
    VoiceStart = 0x43430027U,
    VoiceSend = 0x43430028U,
    VoiceQueued = 0x43430029U,
    VoiceUnconfirmed = 0x4343002AU,
    VoiceFailure = 0x4343002BU,
    VoiceCancelled = 0x4343002CU,
    BatteryHalf = 0x4343002DU,
    BatteryCritical = 0x4343002EU,
};
namespace CodexAudioAssets {
struct Clip {
    CodexAudioCue cue;
    const int16_t *samples;
    size_t sample_count;
    uint32_t sample_rate_hz;
};
inline constexpr size_t clip_count = 34;
extern const Clip clips[clip_count];
} // namespace CodexAudioAssets
} // namespace CODY
