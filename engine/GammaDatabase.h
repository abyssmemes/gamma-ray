#pragma once

namespace GammaCore {
// Read-only, immutable after mount. Independent reads may run concurrently.
struct Database;
Database* open_database(const wchar_t* root) noexcept;
void close_database(Database*) noexcept;
unsigned file_size(const Database*, const char* key) noexcept;
bool read_file(const Database*, const char* key, unsigned char* dst, unsigned size) noexcept;
}
