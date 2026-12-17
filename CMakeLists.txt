# Specify the minimum version of CMake required
cmake_minimum_required(VERSION 3.21)
cmake_policy(SET CMP0091 NEW)

# Define project name and version
project("engine" VERSION 0.0.0)
set(CMAKE_MAP_IMPORTED_CONFIG_RELWITHDEBINFO Release)

string(REGEX REPLACE "/W[0-4]" "/w" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
string(REGEX REPLACE "/W[0-4]" "/w" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")
add_compile_options(/w /Zi)

# Memory-error checking build; use its own build folder. Drops mimalloc, which would bypass it.
option(ENGINE_ASAN "Build with AddressSanitizer" OFF)
if(ENGINE_ASAN)
    add_compile_options(/fsanitize=address)
    add_compile_definitions(ENGINE_ASAN)
endif()

# Set policies
cmake_policy(SET CMP0072 NEW)
 
# Set C++ standard  
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set build type ("RelWithDebInfo" is the real CMake name -- an unrecognized name silently adds
# no optimization flags at all).
set(CMAKE_BUILD_TYPE RelWithDebInfo)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# Add source files
file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

# Exclude the QuickHull/Tests directory
file(GLOB_RECURSE TO_REMOVE 
     "${CMAKE_SOURCE_DIR}/src/collision/QuickHull/*.cpp"
)

# Remove the unwanted files
list(REMOVE_ITEM SOURCES ${TO_REMOVE})

# Add specific files from the excluded directory if needed
list(APPEND SOURCES "${CMAKE_SOURCE_DIR}/src/collision/QuickHull/QuickHull.cpp")
list(APPEND SOURCES "${CMAKE_SOURCE_DIR}/external/stbi/stbi_define.cpp")
list(APPEND SOURCES "${CMAKE_SOURCE_DIR}/external/stbi/stbi_write_define.cpp")
list(APPEND SOURCES "${CMAKE_SOURCE_DIR}/external/tinyexr-release/tinyexr_define.cpp")
list(APPEND SOURCES "${CMAKE_SOURCE_DIR}/external/tinyexr-release/deps/miniz/miniz.cpp")

# Set paths
set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/imgui)
set(IMGUI_BACKENDS_DIR ${IMGUI_DIR}/backends)
set(STBI_INCLUDE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/external/stbi")
set(FMOD_ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/fmod/api/core/" CACHE PATH "FMOD root directory")
set(FMOD_INCLUDE_DIR "${FMOD_ROOT_DIR}/inc/")
set(FMOD_LIBRARY_DIR "${FMOD_ROOT_DIR}/lib/x64/")
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules/")
set(VCPKG_INSTALLED_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/vcpkg_installed" CACHE PATH "Vcpkg installed directory")

# Collect all ImGui .cpp files (excluding demo if you don't want it)
file(GLOB IMGUI_SOURCES
    ${IMGUI_DIR}/*.cpp
    ${IMGUI_BACKENDS_DIR}/imgui_impl_glfw.cpp
    ${IMGUI_BACKENDS_DIR}/imgui_impl_opengl3.cpp
)

# Create executable
add_executable(engine ${SOURCES})

target_precompile_headers(engine 
    PRIVATE 
        ${CMAKE_CURRENT_SOURCE_DIR}/src/core/PrecompiledHeader.hpp
)

# Build optimizations
set(CMAKE_DEPENDS_IN_PROJECT_ONLY OFF)
set_target_properties(engine PROPERTIES UNITY_BUILD OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/*.d)

find_program(CCACHE_PROGRAM ccache)

if(CCACHE_PROGRAM)
    message(STATUS "Found ccache: ${CCACHE_PROGRAM}")
    set_property(GLOBAL PROPERTY RULE_LAUNCH_COMPILE "${CCACHE_PROGRAM}")
    set_property(GLOBAL PROPERTY RULE_LAUNCH_LINK "${CCACHE_PROGRAM}")
else()
    message(STATUS "ccache not found. Consider installing it for faster rebuilds.")
endif()

find_package(glfw3 CONFIG REQUIRED)
find_package(assimp CONFIG REQUIRED)
find_package(GLEW CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(Eigen3 CONFIG REQUIRED)
find_package(mimalloc CONFIG REQUIRED)
find_package(OpenGL REQUIRED)
find_package(Tracy CONFIG REQUIRED)

find_library(FMOD_LIBRARY
    NAMES fmod_vc fmodL_vc
    PATHS "${FMOD_LIBRARY_DIR}"
    REQUIRED
)

# Create ImGui library with proper include directories
add_library(imgui STATIC ${IMGUI_SOURCES})
target_include_directories(imgui 
    PUBLIC
        ${IMGUI_DIR}
        ${IMGUI_BACKENDS_DIR}
)

# Include directories
target_include_directories(engine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include/
        ${CMAKE_CURRENT_SOURCE_DIR}/src/
        ${CMAKE_CURRENT_SOURCE_DIR}/external/

    PRIVATE
        ${FMOD_INCLUDE_DIR}
        ${STBI_INCLUDE_PATH}
)

# Link libraries
target_link_libraries(engine
    PRIVATE
        OpenGL::GL
        glfw
        assimp::assimp
        imgui
        $<$<NOT:$<BOOL:${ENGINE_ASAN}>>:mimalloc>
        GLEW::GLEW
        glm::glm
        Eigen3::Eigen
        Tracy::TracyClient
        ${FMOD_LIBRARY}
        ${CMAKE_DL_LIBS}
)

target_link_libraries(imgui PUBLIC glfw)

# No /Od here: the last /O flag on MSVC's command line wins, so a target-level /Od would
# override RelWithDebInfo's /O2 on every TU (this is exactly what kept the build unoptimized).
target_compile_options(engine PRIVATE
    /Zi   # debug symbols
)

target_link_options(engine PRIVATE
    /DEBUG
)

set(FMOD_DLL_PATH "C:/dev/Projects/engine/external/fmod/api/core/lib/x64/fmod.dll")  # adjust path

add_custom_command(TARGET engine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${FMOD_DLL_PATH}
        $<TARGET_FILE_DIR:engine>
)