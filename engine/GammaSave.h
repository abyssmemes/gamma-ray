#pragma once
// Called by the CoP storage manager before compression and after decompression.
namespace GammaSave {
    ENGINE_API bool write(IWriter& stream);
    ENGINE_API void read(IReader& stream);
    ENGINE_API void newGame();
    ENGINE_API bool loading();
}
