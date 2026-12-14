#include "native_engine.h"
#include "native_pico_synth.h"

#include "LUNASHELL_speech_state.hpp"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs.h"
#include "esp_vfs_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "picotts.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>

namespace {
constexpr char kTag[] = "LUNASHELL_pico";
constexpr char kMount[] = "/cody-pico";
constexpr pico_Char kTextAnalysisPath[] = "/cody-pico/ta.bin";
constexpr pico_Char kSignalGeneratorPath[] = "/cody-pico/sg.bin";
constexpr pico_Char kVoice[] = "cody-en-GB";
// The public SVOX loader copies ROM resources into the arena. The pinned
// port documents 2.5 MB for the engine with resources loaded this way.
constexpr size_t kArenaBytes = 2'500'000;
static_assert(LUNASHELL::kSpeechMaximumTextBytes <= LUNA_TTS_PICO_MAX_TEXT_BYTES);

// The version-pinned dependency's CMake embeds these two standard IDF binary
// objects for the selected voice. Cody opens them through the public SVOX file API.
extern const uint8_t text_analysis_start[] asm("_binary_picotts_ta_bin_start");
extern const uint8_t text_analysis_end[] asm("_binary_picotts_ta_bin_end");
extern const uint8_t signal_generator_start[] asm("_binary_picotts_sg_bin_start");
extern const uint8_t signal_generator_end[] asm("_binary_picotts_sg_bin_end");

struct FlashFile {
    const char *path;
    const uint8_t *bytes;
    const uint8_t *end;
    off_t position = 0;
    bool open = false;

    // No parameters. Returns the size of this generated linker region.
    off_t size() const
    {
        return static_cast<off_t>(reinterpret_cast<uintptr_t>(end) - reinterpret_cast<uintptr_t>(bytes));
    }
};

struct ResourceMount {
    TaskHandle_t owner = nullptr;
    std::array<FlashFile, 2> files{{
        {"/ta.bin", text_analysis_start, text_analysis_end},
        {"/sg.bin", signal_generator_start, signal_generator_end}
    }};
};

ResourceMount s_mount;
bool s_mounted;
void *s_arena;
pico_System s_system;
pico_Engine s_engine;
pico_Resource s_text_analysis;
pico_Resource s_signal_generator;
bool s_voice_defined;

// No parameters. Called by the speech worker between resource lifetimes.
bool resource_files_closed()
{
    return std::none_of(s_mount.files.begin(), s_mount.files.end(),
        [](const FlashFile &file) { return file.open; });
}

// context: Read-only resource mount owned by Cody's speech worker.
// descriptor: Mount-local open file index.
// Exception: Sets EBADF for invalid descriptors or access from another task.
FlashFile *open_file(void *context, int descriptor)
{
    auto &mount = *static_cast<ResourceMount *>(context);
    if (xTaskGetCurrentTaskHandle() == mount.owner && descriptor >= 0 &&
        static_cast<size_t>(descriptor) < mount.files.size() && mount.files[descriptor].open) {
        return &mount.files[descriptor];
    }
    errno = EBADF;
    return nullptr;
}

// context: Read-only resource mount owned by Cody's speech worker.
// path: Driver-relative name, restricted to the two embedded voice files.
// flags: POSIX open flags, allowing read only.
// mode: Unused because file creation is always denied.
// Exception: Sets the POSIX reason for rejected operations.
int open_resource(void *context, const char *path, int flags, int mode)
{
    (void)mode;
    auto &mount = *static_cast<ResourceMount *>(context);
    if (xTaskGetCurrentTaskHandle() != mount.owner || (flags & O_ACCMODE) != O_RDONLY ||
        (flags & (O_CREAT | O_TRUNC | O_APPEND))) {
        errno = EACCES;
        return -1;
    }
    for (size_t i = 0; i < mount.files.size(); ++i) {
        auto &file = mount.files[i];
        if (std::strcmp(path, file.path) != 0) continue;
        if (file.open) {
            errno = EBUSY;
            return -1;
        }
        file.position = 0;
        file.open = true;
        return static_cast<int>(i);
    }
    errno = ENOENT;
    return -1;
}

// context: Read-only resource mount owned by Cody's speech worker.
// descriptor: Mount-local open file index.
// destination: Writable buffer borrowed by this read.
// bytes: Requested bytes, clipped to the end of the flash resource.
// Exception: Returns -1 for invalid descriptors.
ssize_t read_resource(void *context, int descriptor, void *destination, size_t bytes)
{
    auto *file = open_file(context, descriptor);
    if (!file) return -1;
    const size_t count = std::min(bytes, static_cast<size_t>(file->size() - file->position));
    if (count != 0) {
        std::memcpy(destination, file->bytes + file->position, count);
        file->position += static_cast<off_t>(count);
    }
    return static_cast<ssize_t>(count);
}

// context: Read-only resource mount owned by Cody's speech worker.
// descriptor: Mount-local open file index.
// offset: Signed offset from the selected origin.
// origin: POSIX seek origin.
// Exception: Rejects offsets outside the embedded file.
off_t seek_resource(void *context, int descriptor, off_t offset, int origin)
{
    auto *file = open_file(context, descriptor);
    if (!file) return -1;
    const off_t size = file->size();
    off_t base = 0;
    switch (origin) {
    case SEEK_SET: break;
    case SEEK_CUR: base = file->position; break;
    case SEEK_END: base = size; break;
    default: errno = EINVAL; return -1;
    }
    if (offset < -base || offset > size - base) {
        errno = EINVAL;
        return -1;
    }
    file->position = base + offset;
    return file->position;
}

// context: Read-only resource mount owned by Cody's speech worker.
// descriptor: Mount-local open file index.
// info: Receives the file kind and exact flashed length for stdio.
// Exception: Rejects invalid descriptors.
int stat_resource(void *context, int descriptor, struct stat *info)
{
    auto *file = open_file(context, descriptor);
    if (!file) return -1;
    *info = {};
    info->st_mode = S_IFREG | S_IRUSR;
    info->st_size = file->size();
    return 0;
}

// context: Read-only resource mount owned by Cody's speech worker.
// descriptor: Mount-local open file index.
// Exception: Rejects invalid or already closed descriptors.
int close_resource(void *context, int descriptor)
{
    auto *file = open_file(context, descriptor);
    if (!file) return -1;
    file->open = false;
    return 0;
}

constexpr esp_vfs_fs_ops_t kFlashOps{
    .write_p = nullptr,
    .lseek_p = seek_resource,
    .read_p = read_resource,
    .pread_p = nullptr,
    .pwrite_p = nullptr,
    .open_p = open_resource,
    .close_p = close_resource,
    .fstat_p = stat_resource,
    .fcntl_p = nullptr,
    .ioctl_p = nullptr,
    .fsync_p = nullptr,
#ifdef CONFIG_VFS_SUPPORT_DIR
    .dir = nullptr,
#endif
#ifdef CONFIG_VFS_SUPPORT_TERMIOS
    .termios = nullptr,
#endif
#if CONFIG_VFS_SUPPORT_SELECT
    .select = nullptr,
#endif
};

// path: SVOX path within the read-only flash resource mount.
// resource: Retains the loaded voice bank until explicit teardown.
// Exception: Preserves the original loading, name lookup or binding status.
int add_voice_resource(const pico_Char *path, pico_Resource &resource)
{
    auto status = pico_loadResource(s_system, path, &resource);
    pico_Retstring name{};
    if (status == PICO_OK) status = pico_getResourceName(s_system, resource, name);
    if (status == PICO_OK) {
        status = pico_addResourceToVoiceDefinition(s_system, kVoice, reinterpret_cast<const pico_Char *>(name));
    }
    return status;
}

// No parameters. Retires every initialized stage on the same worker before
// freeing its arena. Returns the first cleanup failure after all stages run.
int retire_engine()
{
    int failure = PICO_OK;
    const auto retain_first = [&failure](const char *operation, int status) {
        if (status == PICO_OK) return;
        ESP_LOGE(kTag, "%s failed (%d)", operation, status);
        if (failure == PICO_OK) failure = status;
    };
    if (s_engine) retain_first("Dispose engine", pico_disposeEngine(s_system, &s_engine));
    if (s_voice_defined) retain_first("Release voice", pico_releaseVoiceDefinition(s_system, kVoice));
    // Pico's resource manager keeps each stdio file open until unload. Release
    // both handles before terminating the arena or the next greeting cannot open them.
    if (s_signal_generator) retain_first("Unload signal generator", pico_unloadResource(s_system, &s_signal_generator));
    if (s_text_analysis) retain_first("Unload text analysis", pico_unloadResource(s_system, &s_text_analysis));
    if (s_system) retain_first("Terminate voice system", pico_terminate(&s_system));
    if (!resource_files_closed()) retain_first("Close voice resources", ESP_ERR_INVALID_STATE);
    s_engine = nullptr;
    s_system = nullptr;
    s_signal_generator = nullptr;
    s_text_analysis = nullptr;
    s_voice_defined = false;
    heap_caps_free(s_arena);
    s_arena = nullptr;
    return failure;
}
}

// No parameters. Prepares one synchronous utterance on the mixer owner.
// Exception: Returns the original resource, allocation or engine failure.
int luna_tts_engine_initialize(void)
{
    if (s_system || !resource_files_closed()) return ESP_ERR_INVALID_STATE;
    if (!s_mounted) {
        // The tiny, read-only VFS entry belongs to the speech worker for this boot.
        s_mount.owner = xTaskGetCurrentTaskHandle();
        const auto error = esp_vfs_register_fs(kMount, &kFlashOps,
            ESP_VFS_FLAG_STATIC | ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_READONLY_FS, &s_mount);
        if (error != ESP_OK) return error;
        s_mounted = true;
    }
    s_arena = heap_caps_malloc(kArenaBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int status = s_arena ? pico_initialize(s_arena, kArenaBytes, &s_system) : ENOMEM;
    if (status == PICO_OK) {
        status = pico_createVoiceDefinition(s_system, kVoice);
        s_voice_defined = status == PICO_OK;
    }
    if (status == PICO_OK) status = add_voice_resource(kTextAnalysisPath, s_text_analysis);
    if (status == PICO_OK) status = add_voice_resource(kSignalGeneratorPath, s_signal_generator);
    if (status == PICO_OK) status = pico_newEngine(s_system, kVoice, &s_engine);
    if (status != PICO_OK) {
        ESP_LOGE(kTag, "Initialize English voice failed (%d)", status);
        // Retirement logs its own failure while the original cause reaches the request owner.
        retire_engine();
    }
    return status == PICO_EXC_OUT_OF_MEM ? ENOMEM : status;
}

// status: Original Pico or ESP-IDF initialization failure.
// Exception: Retry only transient allocation or open failures with no live resource files.
int luna_tts_pico_can_retry(int status)
{
    return resource_files_closed() &&
        (status == ENOMEM || status == ESP_ERR_NO_MEM || status == PICO_EXC_CANT_OPEN_FILE);
}

// voice_path: Identity of the already validated English voice selection.
// text: Validated UTF-8 owned by the speech worker.
// bytes: Exact number of input bytes including the NUL.
// rate: Cody's words-per-minute preference, translated to a relative Pico speed.
// pitch: Cody's 0..100 preference, translated to Pico pitch about its neutral setting.
// range: eSpeak-only pitch variation. Pico uses the pronunciation model's normal variation.
// callback: Reads one bounded PCM buffer on the caller's task and admits cancellation.
// Exception: Returns an original synthesis, malformed output or no-progress status.
int luna_tts_engine_synthesize(const char *voice_path, const char *text, size_t bytes,
                              int rate, int pitch, int range,
                              int (*callback)(short *, int, void *))
{
    (void)range;
    if (!s_engine) return ESP_ERR_INVALID_STATE;
    if (!voice_path || std::strcmp(voice_path, "en-GB") != 0) return ESP_ERR_NOT_SUPPORTED;
    const int status = luna_tts_pico_synthesize(s_engine, text, bytes, rate, pitch, callback, esp_timer_get_time);
    switch (status) {
    case EINVAL: return ESP_ERR_INVALID_ARG;
    case EMSGSIZE: return ESP_ERR_INVALID_SIZE;
    case EIO: return ESP_ERR_INVALID_RESPONSE;
    case ECANCELED: return ESP_ERR_INVALID_STATE;
    case ETIMEDOUT: return ESP_ERR_TIMEOUT;
    default: return status;
    }
}

// No parameters. Pico's English voice produces native mono PCM16 at this rate.
int luna_tts_engine_sample_rate(void)
{
    return PICOTTS_SAMPLE_FREQ_HZ;
}

// No parameters. Discards any buffered input and releases the per-utterance arena.
// Exception: Returns the first cleanup failure, if any.
int luna_tts_pico_retire(void)
{
    return retire_engine();
}
