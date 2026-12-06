#pragma once
#include <cstddef>
#include <cstdint>
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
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
    MuseQuestionA = 0x43430030U,
    MuseQuestionB = 0x43430031U,
    MuseQuestionC = 0x43430032U,
    MuseExclamationA = 0x43430033U,
    MuseExclamationB = 0x43430034U,
    MuseExclamationC = 0x43430035U,
    MuseIdeaA = 0x43430036U,
    MuseIdeaB = 0x43430037U,
    MuseIdeaC = 0x43430038U,
    MuseThinkingA = 0x43430039U,
    MuseThinkingB = 0x4343003AU,
    MuseThinkingC = 0x4343003BU,
    MuseHeartA = 0x4343003CU,
    MuseHeartB = 0x4343003DU,
    MuseHeartC = 0x4343003EU,
    MuseSweatA = 0x4343003FU,
    MuseSweatB = 0x43430040U,
    MuseSweatC = 0x43430041U,
    MuseTensionA = 0x43430042U,
    MuseTensionB = 0x43430043U,
    MuseTensionC = 0x43430044U,
    MuseSleepA = 0x43430045U,
    MuseSleepB = 0x43430046U,
    MuseSleepC = 0x43430047U,
    MuseJoyA = 0x43430048U,
    MuseJoyB = 0x43430049U,
    MuseFearA = 0x4343004AU,
    MuseFearB = 0x4343004BU,
    MuseSadnessA = 0x4343004CU,
    MuseSadnessB = 0x4343004DU,
    MuseCryingA = 0x4343004EU,
    MuseCryingB = 0x4343004FU,
};
namespace CodexAudioAssets {
struct Clip {
    CodexAudioCue cue;
    const int16_t *samples;
    size_t sample_count;
    uint32_t sample_rate_hz;
};
#if !defined(CONFIG_LUNA_SHELL_CODY_STANDALONE) || !CONFIG_LUNA_SHELL_CODY_STANDALONE
inline constexpr size_t clip_count = 66;
#else
inline constexpr size_t clip_count = 46;
#endif
extern const Clip clips[clip_count];
} // namespace CodexAudioAssets
} // namespace CODY
