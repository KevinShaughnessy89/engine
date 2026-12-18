#define TRACY_ENABLE

#ifndef ENGINE_ASAN
#include <mimalloc-new-delete.h>
#endif

#include <ios>

#include "Game.hpp"
#include "core/Core.hpp"
#include "core/InputHandler.hpp"
#include "core/PrecompiledHeader.hpp"

int main(int argc, char** argv) {
    std::ios::sync_with_stdio(false);
    Game game;
    Input.addKeyObserver(&game);
    game.init();
    game.run();

    return 0;
}
