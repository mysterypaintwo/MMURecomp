// What the controller's buttons are called, for every message that names one.
//
// The four PlayStation symbols are single characters in these strings; both
// text drawers know them: rt_text_draw (native_text.cpp, the game's 8x8 font)
// and the port menu (port_menu.cpp).
#pragma once

enum class PadStyle { Nintendo, PlayStation, Xbox };  // Xbox: computers only

#define PAD_CROSS "\x01"
#define PAD_CIRCLE "\x02"
#define PAD_SQUARE "\x03"
#define PAD_TRIANGLE "\x04"

struct PadNames {
    const char* confirm;  // Nintendo: right button, the others: bottom button
    const char* back;     // the other one of the two
    const char* north;    // top button
    const char* l1;
    const char* l2;
    const char* r2;
};

// Consoles: their own controller. Computers: Nintendo, or what
// RECOMP_PAD_TEXT=switch|playstation says (preview of the console's texts).
PadStyle rt_pad_style();
// True where the game's keyboard prompts are replaced by button names.
bool rt_pad_prompts();
// For the port's own menu: on computers this follows the connected controller
// (Xbox names for any controller that is not Nintendo's or PlayStation's).
PadStyle rt_menu_pad_style();
bool rt_pad_connected();  // consoles: always
const PadNames& rt_pad_names(PadStyle style);
