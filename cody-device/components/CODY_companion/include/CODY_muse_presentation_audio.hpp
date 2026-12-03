#pragma once

#include "CODY_muse_style.hpp"

namespace CODY {

struct MusePresentationCue {
    MuseSymbol symbol = MuseSymbol::None;
    MuseEmotion emotion = MuseEmotion::None;
};

// Each display owner keeps one observation and at most one retry per visible
// signal. Equal face and symbol presentations share the face's sound.
struct MusePresentationAudio {
    MuseSymbol symbol = MuseSymbol::None;
    MuseEmotion emotion = MuseEmotion::None;
    uint32_t emotion_sequence = 0;
    int64_t symbol_due_us = 0;
    int64_t emotion_due_us = 0;
};

// symbol: Manga icon visible in the successfully retired frame.
// emotion: Authored expression visible in the same frame.
// Exception: None.
inline bool muse_face_shares_symbol(MuseSymbol symbol, MuseEmotion emotion)
{
    switch (emotion) {
    case MuseEmotion::Joy: return symbol == MuseSymbol::Heart;
    case MuseEmotion::Fear: return symbol == MuseSymbol::Exclamation || symbol == MuseSymbol::Sweat;
    case MuseEmotion::Sadness: return symbol == MuseSymbol::Tension;
    case MuseEmotion::Crying: return symbol == MuseSymbol::Sweat;
    case MuseEmotion::None: case MuseEmotion::Count: return false;
    }
    return false;
}

// audio: Display-owned state reset when its presentation layer is retired.
// symbol: Current retired manga icon.
// emotion: Current retired authored expression.
// sequence: Identity of the visible expression, zero if absent.
// deadline_us: Latest admissible retry time for a newly visible signal.
// Exception: None. Repeated observations preserve their original deadline.
inline void observe_muse_presentation_audio(MusePresentationAudio &audio, MuseSymbol symbol,
    MuseEmotion emotion, uint32_t sequence, int64_t deadline_us)
{
    if (sequence == 0) emotion = MuseEmotion::None;
    if (audio.emotion != emotion || audio.emotion_sequence != sequence) {
        audio.emotion = emotion;
        audio.emotion_sequence = sequence;
        audio.emotion_due_us = emotion != MuseEmotion::None ? deadline_us : 0;
    }
    if (audio.symbol != symbol) {
        audio.symbol = symbol;
        audio.symbol_due_us = symbol != MuseSymbol::None ? deadline_us : 0;
    }
    if (muse_face_shares_symbol(symbol, emotion)) audio.symbol_due_us = 0;
}

// audio: Current retired presentation and its outstanding sound requests.
// now_us: Monotonic time used to reject a stale retry.
// Exception: None. A face cue takes precedence when it is pending.
inline MusePresentationCue next_muse_presentation_cue(const MusePresentationAudio &audio, int64_t now_us)
{
    if (audio.emotion_due_us > now_us) return {MuseSymbol::None, audio.emotion};
    if (audio.symbol_due_us > now_us) return {audio.symbol, MuseEmotion::None};
    return {};
}

// audio: Current retired presentation.
// cue: Exact sound whose admission is terminal for this presentation.
// Exception: None. Busy results keep their deadline and are left outstanding.
inline void consume_muse_presentation_cue(MusePresentationAudio &audio, MusePresentationCue cue)
{
    if (cue.emotion != MuseEmotion::None) audio.emotion_due_us = 0;
    if (cue.symbol != MuseSymbol::None) audio.symbol_due_us = 0;
}

} // namespace CODY
