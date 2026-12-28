#include "pad_names.h"

#include "platform.h"

#include <SDL.h>
#include <cstdlib>
#include <cstring>

namespace {
const char* preview() {
    static const char* const text = std::getenv("RECOMP_PAD_TEXT");
    return text;
}
}  // namespace

PadStyle rt_pad_style() {
#if defined(MMU_PLAYSTATION)
    return PadStyle::PlayStation;
#elif defined(MMU_SWITCH)
    return PadStyle::Nintendo;
#else
    return preview() && !std::strcmp(preview(), "playstation") ? PadStyle::PlayStation : PadStyle::Nintendo;
#endif
}

bool rt_pad_prompts() {
#if defined(MMU_ANY_CONSOLE)
    return true;
#else
    return preview() != nullptr;
#endif
}

PadStyle rt_menu_pad_style() {
#if !defined(MMU_ANY_CONSOLE)
    if (!preview()) {
        static int seen = -1;
        static PadStyle style = PadStyle::Nintendo;
        const int count = SDL_NumJoysticks();
        if (count != seen) {
            seen = count;
            style = PadStyle::Nintendo;
            for (int i = 0; i < count; ++i) {
                const SDL_GameControllerType type = SDL_GameControllerTypeForIndex(i);
                if (type == SDL_CONTROLLER_TYPE_PS3 || type == SDL_CONTROLLER_TYPE_PS4 ||
                    type == SDL_CONTROLLER_TYPE_PS5)
                    style = PadStyle::PlayStation;
            }
        }
        return style;
    }
#endif
    return rt_pad_style();
}

const PadNames& rt_pad_names(PadStyle style) {
    static const PadNames nintendo = {"A", "B", "X", "L", "ZL", "ZR"};
    static const PadNames playstation = {PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, "L1", "L2", "R2"};
    return style == PadStyle::PlayStation ? playstation : nintendo;
}
