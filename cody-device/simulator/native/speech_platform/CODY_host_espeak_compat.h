#pragma once

#include <stdio.h>

// The native Windows simulator targets a little-endian host.
#define le16toh(value) (value)
#define le32toh(value) (value)
#define strcasecmp _stricmp
#define strerror_r(error, buffer, count) strerror_s(buffer, count, error)

// data/size: Immutable bytes already validated by the firmware asset registry.
// Returns a binary stream at offset zero, or nullptr with errno on failure.
FILE *cody_host_espeak_open_asset(const void *data, size_t size);
