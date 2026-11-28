// Controller Pak storage (see guest_pak.cpp).

#ifndef SCARS_GUEST_PAK_H
#define SCARS_GUEST_PAK_H

#include <cstdint>

namespace scars {

// True when the pak is reported present (SCARS_CONTROLLER_PAK=1).
bool guest_pak_enabled();

// The 32 KiB pak image, loaded on first use. The file system layer works on this
// directly and calls guest_pak_commit() when it has changed something.
uint8_t* guest_pak_data();

// Mark the image dirty and write it back to disk.
void guest_pak_commit();

// Writes the in-memory pak image back to disk if it changed. Writes flush
// immediately as well; this exists for a future periodic/idle flush.
void guest_pak_flush();

} // namespace scars

#endif // SCARS_GUEST_PAK_H
