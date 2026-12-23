#pragma once
// MI64 Recomp: the game's code is recompiled from the player's ROM on the device (src/main/live.cpp).
#include <string>
namespace mi64 {
    bool recompile_game(std::string& error);
}
