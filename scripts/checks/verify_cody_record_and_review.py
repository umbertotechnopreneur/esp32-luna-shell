"""Exercise Cody Standalone Record & review with its native display and mixer."""
from ctypes import POINTER, c_bool, c_char_p, c_int, c_int16, c_size_t, c_uint32, create_string_buffer
import time
from uuid import uuid4

from verify_cody_standalone_live import ROOT, Scenario

OUTPUT = ROOT / "artifacts" / "simulator" / "record-and-review"
IDLE, INTRO, RECORDING, DRAFT, PREVIEWING, TRANSCRIBING, TRANSCRIPT, SENDING, SPEAKING, ANSWER = range(10)
INVALID_STATE = 0x103
FIELDS = ("phase", "speaking", "error", "duration", "generation", "transcriptions",
          "audio_turns", "text_turns", "frames", "checksum", "mixer_active", "retired_frames")
ANSWER_TEXT = "The recording arrived. Here's my spoken reply."
TRANSCRIPT_TEXT = "Ciao, Sof\u00ec."


class ReviewScenario(Scenario):
    def state(self):
        data = (c_uint32 * len(FIELDS))()
        text = create_string_buffer(1024)
        self.review("state", (POINTER(c_uint32), c_size_t, c_char_p, c_size_t),
                    (data, len(data), text, len(text)))
        return dict(zip(FIELDS, data, strict=True), text=text.value.decode("utf-8", errors="strict"))

    def review(self, suffix, arguments, values, returns=c_int):
        function = getattr(self.api, "cody_host_standalone_review_" + suffix)
        function.argtypes, function.restype = list(arguments), returns
        result = function(*values)
        if result:
            raise RuntimeError(f"Standalone review simulator {suffix}: {result:#x}")

    def phase(self, phase, description, **values):
        state = self.wait(description, lambda state: state["phase"] == phase and
                          all(state[field] == value for field, value in values.items()))
        # The real touch owner admits controls against a retired frame.
        time.sleep(.16)
        return state

    def wifi(self, connected):
        self.review("wifi", (c_bool,), (connected,))

    def release_reply(self):
        self.review("reply_ready", (c_bool,), (True,), None)

    def record_draft(self, prefix):
        self.tap(277, 385)
        self.wait("Cody's local greeting", lambda s: s["phase"] == INTRO and s["speaking"])
        self.capture(f"{prefix}-greeting", INTRO, speaking=True)
        self.invoke("feed", (c_int16, c_bool, c_uint32), (2710, True, 320))
        self.phase(RECORDING, "recording after Cody's greeting", duration=0, error=0)
        checksum = 2166136261
        blocks = 70
        for block in range(blocks):
            sample = 3400 if block % 2 else -2100
            self.invoke("feed", (c_int16, c_bool, c_uint32), (sample, True, 320))
            for _ in range(320):
                checksum = ((checksum ^ (sample & 0xffff)) * 16777619) & 0xffffffff
        self.phase(RECORDING, "recorded duration reflected before Stop", duration=20 * blocks)
        self.tap(302, 395)
        self.phase(DRAFT, "recording stopped with its local draft", duration=20 * blocks, error=0)
        self.capture(f"{prefix}-draft", DRAFT)
        return 320 * blocks, checksum

    def listen(self, x, y, return_to, frames, *, interrupt=False):
        self.tap(x, y)
        self.wait("native mixer plays reviewed PCM", lambda s: s["phase"] == PREVIEWING and s["speaking"])
        if interrupt:
            self.capture("audio-listen", PREVIEWING, speaking=True)
            self.tap(233, 395)
            self.phase(return_to, "Stop restores the review screen", error=0)
        else:
            self.phase(return_to, "complete local playback restores review", retired_frames=frames, error=0)


def exercise(directory):
    scenario = ReviewScenario(directory)
    scenario.wifi(False)
    frames, checksum = scenario.record_draft("audio")
    scenario.listen(169, 342, DRAFT, frames, interrupt=True)
    scenario.listen(169, 342, DRAFT, frames)
    scenario.tap(302, 395)
    scenario.phase(DRAFT, "offline Send preserves the draft", audio_turns=0, error=INVALID_STATE,
                   duration=frames // 16)

    scenario.wifi(True)
    scenario.tap(302, 395)
    scenario.phase(SENDING, "one deliberate audio send", audio_turns=1, frames=frames,
                   checksum=checksum, transcriptions=0, text_turns=0, error=0)
    scenario.release_reply()
    scenario.wait("the reviewed turn speaks through the mixer", lambda s: s["phase"] == SPEAKING and s["speaking"])
    scenario.capture("audio-reply-speaking", SPEAKING, speaking=True)
    scenario.phase(ANSWER, "spoken response retired with visible transcript",
                   text=ANSWER_TEXT, retired_frames=65 * 320, audio_turns=1, error=0)
    scenario.capture("audio-answer", ANSWER)
    scenario.tap(233, 395)
    scenario.phase(IDLE, "Done returns to Muse", generation=0, mixer_active=0)

    frames, checksum = scenario.record_draft("transcript")
    scenario.tap(302, 342)
    scenario.phase(TRANSCRIPT, "explicit transcription returns UTF-8 text", transcriptions=1,
                   frames=frames, checksum=checksum, text=TRANSCRIPT_TEXT, audio_turns=1, text_turns=0, error=0)
    scenario.listen(329, 114, TRANSCRIPT, frames)
    scenario.phase(TRANSCRIPT, "local replay preserves the transcript and recorded audio",
                   text=TRANSCRIPT_TEXT, duration=frames // 16, transcriptions=1, audio_turns=1)
    scenario.capture("transcript-reviewed", TRANSCRIPT)
    scenario.review("reply_ready", (c_bool,), (False,), None)
    scenario.tap(302, 395)
    scenario.phase(SENDING, "one explicit text turn", text_turns=1, audio_turns=1, error=0)
    scenario.device.touch(True, 233, 395)
    time.sleep(.12)
    scenario.release_reply()
    scenario.wait("reply starts while Cancel is held", lambda s: s["phase"] == SPEAKING and s["speaking"])
    scenario.capture("transcript-speaking-during-cancel", SPEAKING, speaking=True)
    scenario.device.touch(False, 233, 395)
    scenario.phase(IDLE, "Cancel held over the first reply audio returns Home",
                   generation=0, mixer_active=0, audio_turns=1, text_turns=1, transcriptions=1, error=0)
    scenario.capture("transcript-canceled-home", IDLE)


def main():
    directory = OUTPUT / uuid4().hex
    directory.mkdir(parents=True)
    exercise(directory)
    print(f"Record & review passed with synthetic network and native mixer output: {directory}")


if __name__ == "__main__":
    main()
