#include "CODY_host_espeak_compat.h"
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>

FILE *cody_host_espeak_open_asset(const void *data, size_t size)
{
    // The Windows CRT has no fmemopen. Keep its stream private and delete it
    // with the last handle. Only immutable voice asset bytes reach this file.
    wchar_t path[L_tmpnam_s];
    errno_t error = _wtmpnam_s(path, L_tmpnam_s);
    int descriptor = -1;
    if (error == 0)
        error = _wsopen_s(&descriptor, path, _O_BINARY | _O_RDWR | _O_CREAT | _O_EXCL |
            _O_NOINHERIT | _O_TEMPORARY, _SH_DENYRW, _S_IREAD | _S_IWRITE);
    if (error != 0) {
        errno = error;
        return NULL;
    }
    FILE *stream = _fdopen(descriptor, "w+b");
    if (stream == NULL) {
        error = errno;
        _close(descriptor);
    } else if (fwrite(data, 1, size, stream) == size && fseek(stream, 0, SEEK_SET) == 0) {
        return stream;
    } else {
        error = errno;
        fclose(stream);
    }
    errno = error == 0 ? EIO : error;
    return NULL;
}
