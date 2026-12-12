/* SDL3 pixel-format adapter for HPL1. */
#ifndef HPL_SDL_PIXELFORMAT_H
#define HPL_SDL_PIXELFORMAT_H
#include "Graphics/PixelFormat.h"
#include <SDL3/SDL.h>
namespace hpl {
class cSDLPixelFormat : public iPixelFormat
{
public:
    cSDLPixelFormat() : iPixelFormat("SDL"), mSDLPixelFmt32(SDL_PIXELFORMAT_RGBA32) {}
    SDL_PixelFormat GetSDLPixelFormat32() const { return mSDLPixelFmt32; }
private:
    SDL_PixelFormat mSDLPixelFmt32;
};
}
#endif
