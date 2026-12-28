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

#if !defined(MMU_ANY_CONSOLE)
static int first_controller() {
    for (int i = 0, n = SDL_NumJoysticks(); i < n; ++i)
        if (SDL_IsGameController(i)) return i;
    return -1;
}
#endif

bool rt_pad_connected() {
#if defined(MMU_ANY_CONSOLE)
    return true;
#else
    return preview() || first_controller() >= 0;
#endif
}

PadStyle rt_menu_pad_style() {
#if !defined(MMU_ANY_CONSOLE)
    if (!preview()) {
        const int i = first_controller();
        switch (i < 0 ? SDL_CONTROLLER_TYPE_UNKNOWN : SDL_GameControllerTypeForIndex(i)) {
        case SDL_CONTROLLER_TYPE_PS3: case SDL_CONTROLLER_TYPE_PS4: case SDL_CONTROLLER_TYPE_PS5:
            return PadStyle::PlayStation;
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return PadStyle::Nintendo;
        default:
            return PadStyle::Xbox;
        }
    }
#endif
    return rt_pad_style();
}

const PadNames& rt_pad_names(PadStyle style) {
    static const PadNames nintendo = {"A", "B", "X", "L", "ZL", "ZR"};
    static const PadNames playstation = {PAD_CROSS, PAD_CIRCLE, PAD_TRIANGLE, "L1", "L2", "R2"};
    static const PadNames xbox = {"A", "B", "Y", "LB", "LT", "RT"};
    return style == PadStyle::PlayStation ? playstation : style == PadStyle::Xbox ? xbox : nintendo;
}
