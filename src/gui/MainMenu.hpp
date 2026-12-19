#pragma once
#include "core/PrecompiledHeader.hpp"

#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_opengl3.h>
#include <imgui.h>



enum class GameState { ENTRY, INIT, MAIN_MENU, RUNNING, LOADING, QUIT };
class GLFWwindow;

class MainMenu {
   public:
    MainMenu() = default;
    GameState renderMainMenu();
    GLFWwindow* window;
    void runEntrySplash();
    // Draws and presents one whole frame, so it works while Game::init() blocks the main loop.
    void renderEntrySplash(float progress);
    GameState renderLoadingScreen(float loadingProgress);
    void init(GLFWwindow* window);
    void close();

   private:
    ImFont* titleFont = nullptr;
    float menuTime = 0.0f;
    glm::vec2 menuLean{0.0f};  // eased cursor offset from the screen centre, -1 to 1
    float buttonHover[2] = {};  // eased 0 to 1 highlight of each menu button
    float loadingTime = 0.0f;
    float shownProgress = 0.0f;  // eased towards the real loading progress
};
