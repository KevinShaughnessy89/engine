#include "MainMenu.hpp"

#include <glm/gtc/noise.hpp>
#include <tracy/Tracy.hpp>

#include "core/PrecompiledHeader.hpp"
#include "imgui_internal.h"

namespace {
// Wordmark dimensions, in units of the letter height.
constexpr float letterWidth = 0.8f;
constexpr float letterGap = 0.45f;
constexpr float letterStroke = 0.085f;
constexpr float wordmarkWidth = 5.0f * letterWidth + letterStroke + 5.0f * letterGap;

ImU32 toColor(const glm::vec3& rgb, float alpha) {
    return IM_COL32(static_cast<int>(rgb.r), static_cast<int>(rgb.g), static_cast<int>(rgb.b),
                    static_cast<int>(255.0f * std::clamp(alpha, 0.0f, 1.0f)));
}

// position is the vertical middle of the text, at its left edge or its centre.
void drawSpacedText(ImDrawList* drawList, ImFont* font, const char* text, ImVec2 position,
                    float size, float tracking, ImU32 color, bool centered = false) {
    ZoneScoped;
    const auto advance = [&](const char* c) {
        return font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, c + 1).x + tracking;
    };
    float x = position.x;
    if (centered) {
        float width = -tracking;
        for (const char* c = text; *c; ++c) width += advance(c);
        x -= width * 0.5f;
    }
    for (const char* c = text; *c; ++c) {
        drawList->AddText(font, size, ImVec2(x, position.y - size * 0.5f), color, c, c + 1);
        x += advance(c);
    }
}

// "ENGINE", drawn as shapes rather than text so it stays sharp at any size.
void drawWordmark(ImDrawList* drawList, ImVec2 origin, float height) {
    ZoneScoped;
    // Corners run clockwise from the top left, which ImGui needs for anti-aliased fills.
    struct Stroke {
        ImVec2 corners[4];
        bool accent;
    };
    std::vector<Stroke> strokes;
    float penX = 0.0f;
    const auto addStroke = [&](float topLeft, float topRight, float bottomRight, float bottomLeft,
                               float top, float bottom, bool accent = false) {
        const auto toScreen = [&](float x, float y) {
            return ImVec2(origin.x + (penX + x) * height, origin.y + y * height);
        };
        strokes.push_back({{toScreen(topLeft, top), toScreen(topRight, top),
                            toScreen(bottomRight, bottom), toScreen(bottomLeft, bottom)},
                           accent});
    };
    const auto addBar = [&](float left, float top, float right, float bottom, bool accent = false) {
        addStroke(left, right, right, left, top, bottom, accent);
    };

    const float middleTop = 0.5f - letterStroke * 0.5f;
    const float middleBottom = 0.5f + letterStroke * 0.5f;
    for (const char letter : {'E', 'N', 'G', 'I', 'N', 'E'}) {
        switch (letter) {
            case 'E':  // no stem, just three floating bars
                addBar(0.0f, 0.0f, letterWidth, letterStroke);
                addBar(0.0f, middleTop, letterWidth * 0.75f, middleBottom, true);
                addBar(0.0f, 1.0f - letterStroke, letterWidth, 1.0f);
                break;
            case 'N': {
                const float diagonal = letterStroke * 1.45f;
                addBar(0.0f, 0.0f, letterStroke, 1.0f);
                addStroke(0.0f, diagonal, letterWidth, letterWidth - diagonal, 0.0f, 1.0f);
                addBar(letterWidth - letterStroke, 0.0f, letterWidth, 1.0f);
                break;
            }
            case 'G':
                addBar(0.0f, 0.0f, letterWidth, letterStroke);
                addBar(0.0f, 0.0f, letterStroke, 1.0f);
                addBar(0.0f, 1.0f - letterStroke, letterWidth, 1.0f);
                addBar(letterWidth - letterStroke, middleTop, letterWidth, 1.0f);
                addBar(letterWidth * 0.5f, middleTop, letterWidth, middleBottom);
                break;
            case 'I':
                addBar(0.0f, 0.0f, letterStroke, 1.0f);
                break;
        }
        penX += (letter == 'I' ? letterStroke : letterWidth) + letterGap;
    }

    // Stacked translucent lines fake a soft glow without a blur pass.
    for (const Stroke& s : strokes) {
        const ImVec2* c = s.corners;
        const auto midpoint = [](const ImVec2& a, const ImVec2& b) {
            return ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        };
        const bool horizontal = c[1].x - c[0].x > c[3].y - c[0].y;
        const ImVec2 start = horizontal ? midpoint(c[0], c[3]) : midpoint(c[0], c[1]);
        const ImVec2 end = horizontal ? midpoint(c[1], c[2]) : midpoint(c[3], c[2]);
        for (int layer = 1; layer <= 6; ++layer) {
            drawList->AddLine(start, end, IM_COL32(50, 150, 255, s.accent ? 16 : 9),
                              letterStroke * height * (1.0f + 0.9f * static_cast<float>(layer)));
        }
    }

    for (const Stroke& s : strokes) {
        const int firstVertex = drawList->VtxBuffer.Size;
        drawList->AddConvexPolyFilled(s.corners, 4,
                                      s.accent ? IM_COL32(70, 215, 255, 255) : IM_COL32_WHITE);
        if (s.accent) continue;
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(
            drawList, firstVertex, drawList->VtxBuffer.Size, origin,
            ImVec2(origin.x, origin.y + height), IM_COL32(245, 250, 255, 255),
            IM_COL32(105, 175, 245, 255));
    }
}

// Night sky down to the given height, with the ringed planet and its moon.
void drawSpaceBackdrop(ImDrawList* drawList, ImVec2 display, float bottom, glm::vec2 planet,
                       float planetRadius, float time) {
    ZoneScoped;
    const glm::vec3 cyan(70.0f, 215.0f, 255.0f);
    const glm::vec3 ice(190.0f, 228.0f, 255.0f);
    const ImU32 skyTop = IM_COL32(3, 5, 11, 255);
    const ImU32 skyBottom = IM_COL32(10, 24, 46, 255);
    drawList->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(display.x, bottom), skyTop,
                                      skyTop, skyBottom, skyBottom);
    for (int i = 1; i <= 110; ++i) {
        // Multiples of irrational numbers scatter the stars evenly, and identically every frame.
        const float x = glm::fract(i * 0.7548777f + time * 0.0012f) * display.x;
        const float y = glm::fract(i * 0.5698403f) * bottom;
        const float size = 0.5f + 0.9f * glm::fract(i * 0.3819660f);
        const float twinkle = 0.55f + 0.45f * std::sin(time * (0.6f + size) + i * 2.4f);
        const float edgeFade = 1.0f - y / bottom;
        drawList->AddCircleFilled(ImVec2(x, y), size * std::max(1.0f, display.y / 900.0f),
                                  toColor(ice, 0.8f * twinkle * edgeFade), 8);
    }

    // PLANET
    const glm::vec2 awayFromLight = glm::normalize(glm::vec2(0.8f, 0.6f));
    const auto orbitPoint = [&](float angle, float radius) {
        const glm::vec2 flat(std::cos(angle) * radius, std::sin(angle) * radius * 0.2f);
        const float tilt = -0.32f;
        return ImVec2(planet.x + flat.x * std::cos(tilt) - flat.y * std::sin(tilt),
                      planet.y + flat.x * std::sin(tilt) + flat.y * std::cos(tilt));
    };
    const float moonAngle = time * 0.45f;
    // Orbits pass behind the planet in the first pass and in front of it in the second.
    for (const bool front : {false, true}) {
        const int segments = 64;
        for (const float ringScale : {1.5f, 1.62f, 1.8f}) {
            ImVec2 points[segments + 1];
            for (int i = 0; i <= segments; ++i) {
                const float angle = glm::pi<float>() * (static_cast<float>(i) / segments);
                points[i] = orbitPoint(front ? angle : angle + glm::pi<float>(),
                                       planetRadius * ringScale);
            }
            drawList->AddPolyline(points, segments + 1, toColor(cyan, front ? 0.6f : 0.25f), 0,
                                  std::max(1.0f, planetRadius * 0.012f));
        }
        if ((std::sin(moonAngle) > 0.0f) == front) {
            const ImVec2 moon = orbitPoint(moonAngle, planetRadius * 2.3f);
            for (int layer = 4; layer >= 1; --layer) {
                drawList->AddCircleFilled(moon, planetRadius * (0.05f + 0.035f * layer),
                                          toColor(cyan, 0.07f));
            }
            drawList->AddCircleFilled(moon, planetRadius * 0.05f, toColor(ice, 1.0f));
        }
        if (front) continue;

        for (int layer = 8; layer >= 1; --layer) {
            drawList->AddCircleFilled(ImVec2(planet.x, planet.y),
                                      planetRadius * (1.0f + 0.035f * layer),
                                      toColor(glm::vec3(50.0f, 150.0f, 255.0f), 0.022f));
        }
        // Nested discs touching at the dark edge shade the sphere down from a lit crescent.
        const int shades = 40;
        for (int i = 0; i < shades; ++i) {
            const float t = static_cast<float>(i) / (shades - 1);
            const float radius = planetRadius * (1.0f - 0.5f * t);
            const glm::vec2 center = planet + awayFromLight * (planetRadius - radius);
            drawList->AddCircleFilled(
                ImVec2(center.x, center.y), radius,
                toColor(glm::mix(ice, glm::vec3(7.0f, 15.0f, 30.0f), std::sqrt(t)), 1.0f));
        }
    }
}

// The glowing progress line shared by the splash and loading screens, fading out at both ends.
void drawHairline(ImDrawList* drawList, ImVec2 center, float halfWidth, float halfThickness,
                  int alpha) {
    ZoneScoped;
    const ImU32 bright = IM_COL32(70, 215, 255, alpha);
    const ImU32 clear = IM_COL32(70, 215, 255, 0);
    const float top = center.y - halfThickness;
    const float bottom = center.y + halfThickness;
    drawList->AddRectFilledMultiColor(ImVec2(center.x - halfWidth, top), ImVec2(center.x, bottom),
                                      clear, bright, bright, clear);
    drawList->AddRectFilledMultiColor(ImVec2(center.x, top), ImVec2(center.x + halfWidth, bottom),
                                      bright, clear, clear, bright);
}
}  // namespace

GameState MainMenu::renderMainMenu() {
    ZoneScoped;
    ImGuiIO& io = ImGui::GetIO();
    io.MouseDrawCursor = true;
    const ImVec2 display = io.DisplaySize;
    ImDrawList* background = ImGui::GetBackgroundDrawList();
    const float deltaTime = std::min(io.DeltaTime, 0.05f);
    menuTime += deltaTime;

    // The view leans gently towards the cursor.
    glm::vec2 lean(0.0f);
    if (ImGui::IsMousePosValid()) {
        lean = glm::clamp(glm::vec2(io.MousePos.x / display.x, io.MousePos.y / display.y) * 2.0f -
                              1.0f,
                          -1.0f, 1.0f);
    }
    menuLean += (lean - menuLean) * (1.0f - std::exp(-3.0f * deltaTime));

    // SPACE: only visible through the corridor windows, so the planet sits behind the right wall.
    const glm::vec2 planet(display.x * 0.5f + display.y * (0.42f - 0.02f * menuLean.x),
                           display.y * (0.49f - 0.02f * menuLean.y));
    drawSpaceBackdrop(background, display, display.y, planet, display.y * 0.14f, menuTime);

    // CORRIDOR: an octagonal tube, y pointing down, drawn far to near.
    const float nearZ = 0.3f;
    const float farZ = 20.0f;
    const float segmentLength = 1.5f;
    const float halfWidth = 1.6f;
    const float halfHeight = 1.25f;
    const float wallHalfHeight = 0.75f;
    const float ceilingHalfWidth = 1.05f;
    const float windowHalfHeight = 0.62f;
    const float focalLength = display.y * 0.6f;
    const float travelled = menuTime * 0.9f;
    const glm::vec2 camera(0.16f * std::sin(menuTime * 0.31f) + 0.22f * menuLean.x,
                           0.07f * std::sin(menuTime * 0.47f) + 0.14f * menuLean.y);
    const glm::vec2 outline[8] = {
        {-ceilingHalfWidth, -halfHeight}, {ceilingHalfWidth, -halfHeight},
        {halfWidth, -wallHalfHeight},     {halfWidth, wallHalfHeight},
        {ceilingHalfWidth, halfHeight},   {-ceilingHalfWidth, halfHeight},
        {-halfWidth, wallHalfHeight},     {-halfWidth, -wallHalfHeight}};
    // Ceiling first, then clockwise; the floor is darkest.
    const float faceBrightness[8] = {0.9f, 1.35f, 1.0f, 0.75f, 0.55f, 0.75f, 1.0f, 1.35f};
    const glm::vec3 cyan(70.0f, 215.0f, 255.0f);
    const glm::vec3 ice(190.0f, 228.0f, 255.0f);
    const glm::vec3 hull(17.0f, 27.0f, 46.0f);
    const glm::vec3 haze(30.0f, 82.0f, 125.0f);

    const auto project = [&](const glm::vec2& point, float z) {
        return ImVec2(display.x * 0.5f + (point.x - camera.x) / z * focalLength,
                      display.y * 0.5f + (point.y - camera.y) / z * focalLength);
    };
    const auto hazeAmount = [&](float z) { return std::pow(z / farZ, 1.2f); };
    // A strip of the tube between two outline points and two depths.
    const auto fillStrip = [&](const glm::vec2& a, const glm::vec2& b, float z0, float z1,
                               ImU32 fill) {
        background->AddQuadFilled(project(a, z0), project(b, z0), project(b, z1), project(a, z1),
                                  fill);
    };

    // Anti-aliased fills would leave visible seams between neighbouring panels.
    const ImDrawListFlags savedFlags = background->Flags;
    background->Flags &= ~ImDrawListFlags_AntiAliasedFill;

    ImVec2 farEnd[8];
    for (int i = 0; i < 8; ++i) farEnd[i] = project(outline[i], farZ);
    background->AddConvexPolyFilled(farEnd, 8, toColor(haze, 1.0f));

    const int firstSegment = static_cast<int>(std::floor((travelled + nearZ) / segmentLength));
    const int lastSegment = static_cast<int>(std::floor((travelled + farZ) / segmentLength));
    for (int segment = lastSegment; segment >= firstSegment; --segment) {
        const float segmentZ = segment * segmentLength - travelled;
        const auto depthAt = [&](float fraction) {
            return std::clamp(segmentZ + fraction * segmentLength, nearZ, farZ);
        };
        const float z0 = depthAt(0.0f);
        const float z1 = depthAt(1.0f);
        const float hazed = hazeAmount((z0 + z1) * 0.5f);
        // Light ripples down the corridor, away from the camera.
        const float pulse =
            std::pow(0.5f + 0.5f * std::sin(segment * 0.8f - menuTime * 2.2f), 6.0f);
        const bool hasWindows = segment % 4 != 0;

        for (int face = 0; face < 8; ++face) {
            const glm::vec2& a = outline[face];
            const glm::vec2& b = outline[(face + 1) % 8];
            const ImU32 fill = toColor(glm::mix(hull * faceBrightness[face], haze, hazed), 1.0f);
            const bool isWall = face == 2 || face == 6;
            if (!isWall || !hasWindows) {
                fillStrip(a, b, z0, z1, fill);
                continue;
            }
            const glm::vec2 windowTop(a.x, -windowHalfHeight);
            const glm::vec2 windowBottom(a.x, windowHalfHeight);
            const float windowNear = depthAt(0.12f);
            const float windowFar = depthAt(0.94f);
            fillStrip(glm::vec2(a.x, -wallHalfHeight), windowTop, z0, z1, fill);
            fillStrip(windowBottom, glm::vec2(a.x, wallHalfHeight), z0, z1, fill);
            fillStrip(windowTop, windowBottom, z0, windowNear, fill);
            fillStrip(windowTop, windowBottom, windowFar, z1, fill);
            // Distant windows mist over, so the corridor still dissolves into its far end.
            fillStrip(windowTop, windowBottom, windowNear, windowFar,
                      toColor(glm::mix(cyan, haze, hazed), 0.05f + 0.95f * hazed));
            const ImVec2 frame[4] = {project(windowTop, windowNear), project(windowTop, windowFar),
                                     project(windowBottom, windowFar),
                                     project(windowBottom, windowNear)};
            background->AddPolyline(frame, 4, toColor(cyan, 0.35f * (1.0f - hazed)),
                                    ImDrawFlags_Closed, 1.0f);
        }

        // Ceiling light, and its dim reflection on the floor.
        const float lightNear = depthAt(0.25f);
        const float lightFar = depthAt(0.8f);
        const float lightHalfWidth = 0.34f;
        fillStrip({-lightHalfWidth, -halfHeight}, {lightHalfWidth, -halfHeight}, lightNear,
                  lightFar, toColor(ice, 0.75f + 0.25f * pulse));
        fillStrip({-lightHalfWidth, halfHeight}, {lightHalfWidth, halfHeight}, lightNear, lightFar,
                  toColor(cyan, 0.1f + 0.12f * pulse));

        // Glowing strips along the floor edges.
        for (const int corner : {4, 5}) {
            const ImVec2 start = project(outline[corner], z0);
            const ImVec2 end = project(outline[corner], z1);
            const float width = std::max(1.0f, 0.012f * focalLength / z1);
            background->AddLine(start, end, toColor(cyan, 0.1f + 0.15f * pulse), width * 5.0f);
            background->AddLine(start, end, toColor(cyan, 0.55f + 0.45f * pulse), width);
        }

        // The rib standing at the near end of this segment.
        if (segmentZ <= nearZ) continue;
        ImVec2 inner[8];
        for (int i = 0; i < 8; ++i) inner[i] = project(outline[i] * 0.93f, segmentZ);
        const float ribHaze = hazeAmount(segmentZ);
        for (int i = 0; i < 8; ++i) {
            const int next = (i + 1) % 8;
            background->AddQuadFilled(
                project(outline[i], segmentZ), project(outline[next], segmentZ), inner[next],
                inner[i],
                toColor(glm::mix(hull * faceBrightness[i] * 0.6f, haze, ribHaze), 1.0f));
        }
        background->AddPolyline(inner, 8,
                                toColor(cyan, (0.25f + 0.65f * pulse) * (1.0f - 0.7f * ribHaze)),
                                ImDrawFlags_Closed,
                                std::max(1.0f, 0.008f * focalLength / segmentZ));
    }
    background->Flags = savedFlags;

    const ImVec2 vanishingPoint = project(glm::vec2(0.0f), farZ);
    for (int layer = 1; layer <= 10; ++layer) {
        background->AddCircleFilled(vanishingPoint, display.y * 0.016f * layer,
                                    toColor(cyan, 0.03f));
    }

    // Darkens the left side so the title and buttons stay readable.
    const ImU32 shade = IM_COL32(3, 6, 13, 235);
    const ImU32 clear = IM_COL32(3, 6, 13, 0);
    background->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), ImVec2(display.x * 0.65f, display.y),
                                        shade, clear, clear, shade);

    // TITLE
    const float left = display.x * 0.07f;
    const float titleHeight = std::min(display.x * 0.38f / wordmarkWidth, display.y * 0.1f);
    const float titleHalfWidth = wordmarkWidth * titleHeight * 0.5f;
    const ImVec2 titleOrigin(left, display.y * 0.24f);
    drawWordmark(background, titleOrigin, titleHeight);
    drawHairline(background, ImVec2(left + titleHalfWidth, titleOrigin.y + titleHeight * 1.75f),
                 titleHalfWidth, std::max(0.5f, titleHeight * 0.012f), 160);

    // BUTTONS
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->Pos);
    ImGui::SetNextWindowSize(display);
    ImGui::Begin("Main Menu", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoNavFocus);
    ImDrawList* foreground = ImGui::GetWindowDrawList();

    GameState returnType = GameState::MAIN_MENU;
    const char* labels[2] = {"ENTER GAME", "EXIT GAME"};
    const GameState targets[2] = {GameState::LOADING, GameState::QUIT};
    const float textSize = std::max(15.0f, display.y * 0.032f);
    const ImVec2 buttonSize(titleHalfWidth * 2.0f, textSize * 2.4f);
    for (int i = 0; i < 2; ++i) {
        const ImVec2 corner(left, display.y * 0.5f + i * buttonSize.y * 1.2f);
        ImGui::SetCursorScreenPos(corner);
        if (ImGui::InvisibleButton(labels[i], buttonSize)) returnType = targets[i];

        const float target = ImGui::IsItemHovered() ? 1.0f : 0.0f;
        float& hover = buttonHover[i];
        hover += (target - hover) * (1.0f - std::exp(-14.0f * deltaTime));

        const ImVec2 farCorner(corner.x + buttonSize.x, corner.y + buttonSize.y);
        const ImU32 glow = toColor(cyan, 0.22f * hover);
        const ImU32 glowEnd = toColor(cyan, 0.0f);
        foreground->AddRectFilledMultiColor(corner, farCorner, glow, glowEnd, glowEnd, glow);
        // The accent bar grows from a short tick to the full button height.
        const float barHalfHeight = buttonSize.y * (0.16f + 0.34f * hover);
        const float middleY = corner.y + buttonSize.y * 0.5f;
        foreground->AddRectFilled(
            ImVec2(corner.x, middleY - barHalfHeight),
            ImVec2(corner.x + std::max(2.0f, textSize * 0.1f), middleY + barHalfHeight),
            toColor(cyan, 0.5f + 0.5f * hover));
        drawSpacedText(foreground, titleFont, labels[i],
                       ImVec2(corner.x + textSize * (0.9f + 0.45f * hover), middleY), textSize,
                       textSize * 0.3f, toColor(glm::mix(ice, glm::vec3(255.0f), hover),
                                                0.75f + 0.25f * hover));
    }
    ImGui::End();

    if (returnType == GameState::LOADING) io.MouseDrawCursor = false;
    return returnType;
}

void MainMenu::runEntrySplash() {
}

void MainMenu::renderEntrySplash(float progress) {
    ZoneScoped;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();

    const ImU32 backgroundTop = IM_COL32(3, 5, 11, 255);
    const ImU32 backgroundBottom = IM_COL32(9, 17, 32, 255);
    drawList->AddRectFilledMultiColor(ImVec2(0.0f, 0.0f), display, backgroundTop, backgroundTop,
                                      backgroundBottom, backgroundBottom);

    const float height = std::min(display.x * 0.62f / wordmarkWidth, display.y * 0.16f);
    const ImVec2 origin((display.x - wordmarkWidth * height) * 0.5f,
                        display.y * 0.46f - height * 0.5f);

    drawWordmark(drawList, origin, height);

    // A hairline that grows outwards from the centre as startup progresses.
    const ImVec2 lineCenter(display.x * 0.5f, origin.y + height * 1.75f);
    const float halfThickness = std::max(0.5f, height * 0.012f);
    const float fullHalfWidth = wordmarkWidth * height * 0.5f;
    drawHairline(drawList, lineCenter, fullHalfWidth, halfThickness, 45);
    drawHairline(drawList, lineCenter, fullHalfWidth * std::clamp(progress, 0.0f, 1.0f),
                 halfThickness, 255);

    ImGui::Render();
    // Init steps may leave their own framebuffer bound.
    GLint previousFramebuffer = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousFramebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, previousFramebuffer);
    glfwPollEvents();
}

GameState MainMenu::renderLoadingScreen(float loadingProgress) {
    ZoneScoped;
    ImGuiIO& io = ImGui::GetIO();
    io.MouseDrawCursor = false;
    const ImVec2 display = io.DisplaySize;
    ImDrawList* drawList = ImGui::GetBackgroundDrawList();

    // Clamped so a slow chunk upload pauses the flight instead of making it jump.
    const float deltaTime = std::min(io.DeltaTime, 0.05f);
    loadingTime += deltaTime;
    if (loadingProgress < shownProgress) shownProgress = loadingProgress;
    shownProgress += (loadingProgress - shownProgress) * (1.0f - std::exp(-8.0f * deltaTime));

    const glm::vec3 cyan(70.0f, 215.0f, 255.0f);
    const glm::vec3 ice(190.0f, 228.0f, 255.0f);
    const glm::vec3 ground(5.0f, 10.0f, 20.0f);
    const float horizonY = display.y * 0.58f;

    // SKY
    const glm::vec2 planet(display.x * 0.69f, display.y * 0.31f);
    drawSpaceBackdrop(drawList, display, horizonY, planet, display.y * 0.15f, loadingTime);

    // HORIZON
    drawList->AddRectFilledMultiColor(ImVec2(0.0f, horizonY - display.y * 0.2f),
                                      ImVec2(display.x, horizonY), toColor(cyan, 0.0f),
                                      toColor(cyan, 0.0f), toColor(cyan, 0.2f),
                                      toColor(cyan, 0.2f));
    drawList->AddRectFilled(ImVec2(0.0f, horizonY), display, toColor(ground, 1.0f));

    // TERRAIN: a wireframe flown over at constant speed, drawn far to near so hills occlude.
    const float spacing = 0.6f;
    const float nearZ = 0.5f;
    const float farZ = 18.0f;
    const float cameraHeight = 1.1f;
    const float focalLength = display.y * 0.9f;
    const float travelled = loadingTime * 1.3f;
    const int firstRow = static_cast<int>(std::ceil((travelled + nearZ) / spacing));
    const int rowCount = static_cast<int>((farZ - nearZ) / spacing);
    const int halfColumns =
        static_cast<int>(std::ceil(farZ * display.x * 0.5f / focalLength / spacing)) + 1;
    const int columnCount = halfColumns * 2 + 1;
    const float lineWidth = std::max(1.0f, display.y / 900.0f);

    std::vector<ImVec2> farPoints(columnCount);
    std::vector<ImVec2> nearPoints(columnCount);
    const ImDrawListFlags savedFlags = drawList->Flags;
    for (int row = rowCount - 1; row >= 0; --row) {
        const float worldZ = (firstRow + row) * spacing;
        const float z = worldZ - travelled;
        for (int column = 0; column < columnCount; ++column) {
            const float x = (column - halfColumns) * spacing;
            const float ridge =
                1.0f - std::abs(glm::perlin(glm::vec2(x * 0.28f + 7.3f, worldZ * 0.28f)));
            const float bumps = glm::perlin(glm::vec2(x * 0.9f, worldZ * 0.9f + 3.7f));
            // Keeps a flat valley under the camera.
            const float mountains = glm::smoothstep(1.2f, 5.5f, std::abs(x));
            const float height = mountains * ridge * ridge * 2.4f + bumps * 0.16f;
            nearPoints[column] = ImVec2(display.x * 0.5f + x / z * focalLength,
                                        horizonY + (cameraHeight - height) / z * focalLength);
        }
        if (row < rowCount - 1) {
            const float fade = 1.0f - glm::smoothstep(farZ * 0.6f, farZ - spacing * 2.0f, z);
            const ImU32 fillColor = toColor(ground, fade);
            const ImU32 lineColor = toColor(cyan, 0.5f * fade);
            // Anti-aliased fills would leave visible seams between neighbouring cells.
            drawList->Flags &= ~ImDrawListFlags_AntiAliasedFill;
            for (int column = 0; column + 1 < columnCount; ++column) {
                if (farPoints[column + 1].x < 0.0f && nearPoints[column + 1].x < 0.0f) continue;
                if (farPoints[column].x > display.x && nearPoints[column].x > display.x) break;
                drawList->AddQuadFilled(farPoints[column], farPoints[column + 1],
                                        nearPoints[column + 1], nearPoints[column], fillColor);
            }
            drawList->Flags = savedFlags;
            for (int column = 0; column + 1 < columnCount; ++column) {
                if (farPoints[column + 1].x < 0.0f && nearPoints[column + 1].x < 0.0f) continue;
                if (farPoints[column].x > display.x && nearPoints[column].x > display.x) break;
                drawList->AddLine(nearPoints[column], nearPoints[column + 1], lineColor, lineWidth);
                drawList->AddLine(farPoints[column], nearPoints[column], lineColor, lineWidth);
            }
        }
        std::swap(farPoints, nearPoints);
    }

    // CAPTION
    drawList->AddRectFilledMultiColor(ImVec2(0.0f, display.y * 0.68f), display,
                                      toColor(ground, 0.0f), toColor(ground, 0.0f),
                                      toColor(ground, 1.0f), toColor(ground, 1.0f));
    const float captionSize = std::max(14.0f, display.y * 0.032f);
    drawSpacedText(drawList, titleFont, "LOADING WORLD",
                   ImVec2(display.x * 0.5f, display.y * 0.85f), captionSize, captionSize * 0.55f,
                   toColor(ice, 1.0f), true);

    const ImVec2 lineCenter(display.x * 0.5f, display.y * 0.9f);
    const float halfThickness = std::max(0.5f, display.y * 0.0015f);
    drawHairline(drawList, lineCenter, display.x * 0.31f, halfThickness, 45);
    drawHairline(drawList, lineCenter, display.x * 0.31f * shownProgress, halfThickness, 255);

    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(shownProgress * 100.0f + 0.5f));
    const float percentSize = std::max(11.0f, display.y * 0.02f);
    drawSpacedText(drawList, titleFont, percent, ImVec2(display.x * 0.5f, display.y * 0.94f),
                   percentSize, percentSize * 0.25f, toColor(cyan, 0.85f), true);

    if (loadingProgress == 1.f)
        return GameState::RUNNING;
    else
        return GameState::LOADING;
}

void MainMenu::init(GLFWwindow* window) {
    ZoneScoped;
    ImGui::CreateContext();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 420");

    ImGuiIO& io = ImGui::GetIO();
    ImGui::StyleColorsDark();
    io.Fonts->AddFontFromFileTTF("C:/dev/Projects/engine/assets/gui/Inter_18pt-Regular.ttf", 18.0f);
    // Added after Inter, as the first font becomes the default.
    titleFont = io.Fonts->AddFontFromFileTTF(
        "C:/dev/Projects/engine/assets/gui/Orbitron.ttf", 32.0f);
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.FrameRounding = 4.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding = ImVec2(12, 12);
    style.ItemSpacing = ImVec2(8, 6);

    this->window = window;
}

void MainMenu::close() {
    ZoneScoped;
    std::cout << "CLOSE CALLED" << std::endl;
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}
