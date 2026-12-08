#pragma once

// Which HUD hardware this firmware is built for. The watch is the default;
// the [env:cyd] PlatformIO build defines WDG_BOARD_CYD.
//
// The Bluetooth name is how the phone app tells the two apart: it pairs with
// "WDG HUD" for the watch and "WDG HUD CYD" for the CYD, as chosen in the app.
#ifdef WDG_BOARD_CYD
#define WDG_BLE_NAME "WDG HUD CYD"
#else
#define WDG_BLE_NAME "WDG HUD"
#endif
