#include "native_pico_synth.h"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

// samples: PCM samples produced by the shared Pico adapter.
// sample_count: Number of signed 16-bit samples in the current block.
// context: Unused by the stdout sink.
// Exception: Returns a stop request if writing the complete block fails.
int write_samples(short *samples, int sample_count, void *context)
{
    (void)context;
    if (sample_count == 0) return 0;
    return std::fwrite(samples, sizeof(*samples), sample_count, stdout) == static_cast<size_t>(sample_count) ? 0 : 1;
}

// samples: Unused PCM storage for this cancellation probe.
// sample_count: The first actual audio block must stop synthesis.
// context: Unused by the cancellation probe.
// Exception: None.
int stop_at_audio(short *samples, int sample_count, void *context)
{
    (void)samples;
    (void)context;
    return sample_count != 0;
}

// No parameters. Exception: None. Elapsed microseconds from the host monotonic clock.
int64_t monotonic_us()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

}

// argc: Includes the program name and exactly two English resource filenames.
// argv: The public SVOX file loader reads the text analysis and signal generator resources.
// Exception: Reports resource, engine or synthesis errors to stderr and returns a failure code.
int main(int argc, char **argv)
{
    if (argc != 3) return 1;
#ifdef _WIN32
    if (_setmode(_fileno(stdout), _O_BINARY) < 0) return 1;
#endif
    constexpr pico_Char voice_name[] = "cody-en-gb";
    constexpr char greeting[] = "Hi, I'm Cody. I'm happy you're here.";
    std::vector<unsigned char> memory(3 * 1024 * 1024);
    pico_System system{};
    pico_Engine engine{};
    auto status = pico_initialize(memory.data(), static_cast<pico_Uint32>(memory.size()), &system);
    if (status == PICO_OK) status = pico_createVoiceDefinition(system, voice_name);
    for (const auto *filename : std::array{argv[1], argv[2]}) {
        if (status != PICO_OK) break;
        pico_Resource resource{};
        pico_Retstring resource_name{};
        status = pico_loadResource(system, reinterpret_cast<const pico_Char *>(filename), &resource);
        if (status == PICO_OK) status = pico_getResourceName(system, resource, resource_name);
        if (status == PICO_OK)
            status = pico_addResourceToVoiceDefinition(system, voice_name, reinterpret_cast<const pico_Char *>(resource_name));
    }
    if (status == PICO_OK) status = pico_newEngine(system, voice_name, &engine);
    if (status == PICO_OK)
        status = luna_tts_pico_synthesize(engine, greeting, sizeof(greeting), 145, 40, write_samples, monotonic_us);
    if (status == PICO_OK) status = pico_resetEngine(engine, PICO_RESET_SOFT);
    if (status == PICO_OK) {
        status = luna_tts_pico_synthesize(engine, greeting, sizeof(greeting), 145, 40, stop_at_audio, monotonic_us);
        if (status != ECANCELED) {
            std::fprintf(stderr, "Pico greeting did not cancel on the first audio block (%ld)\n", static_cast<long>(status));
            if (status == PICO_OK) status = EIO;
        } else {
            status = PICO_OK;
        }
    }
    if (engine != nullptr) {
        const auto cleanup = pico_disposeEngine(system, &engine);
        if (status == PICO_OK) status = cleanup;
    }
    if (system != nullptr) {
        const auto cleanup = pico_terminate(&system);
        if (status == PICO_OK) status = cleanup;
    }
    if (status != PICO_OK) std::fprintf(stderr, "English Pico greeting failed (%ld)\n", static_cast<long>(status));
    return status == PICO_OK && std::fflush(stdout) == 0 ? 0 : 1;
}
