#pragma once
namespace GammaThreadTrace {
// A static label on the outermost profiled callback. No addresses are logged.
ENGINE_API void mark(const char* name);
}
