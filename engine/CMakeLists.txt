cmake_minimum_required(VERSION 3.21)
project(CR2U LANGUAGES C CXX)
# (the iOS bundle's version - numbers alone, as Apple asks: CI passes the tag's)
set(CR_VERSION "0.8.3" CACHE STRING "The app's version (x.y.z)")
if(WIN32)
    enable_language(RC) # (the .exe's icon: cmake/app-icon.cmake)
endif()
if(APPLE)
    enable_language(OBJCXX) # (MetalFX's upscaler: gfx/vk_metalfx.mm)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# The sources are UTF-8, and so must the text they hold stay. MSVC otherwise reads them in the
# system's code page and stores narrow literals in it: the Windows release's Graphics list showed
# "Swap ? and" (no ○ in Windows-1252, × a lone byte that swallowed the ":" after it), and the iPad's
# and the Vita's staff-roll symbols (assets/release.cpp) came out as "?" too. GCC and Clang (MinGW
# included) already take and keep UTF-8.
add_compile_options("$<$<COMPILE_LANG_AND_ID:C,MSVC>:/utf-8>" "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/utf-8>")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(THIRD_PARTY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# Squirrel 2.2.4 (unmodified; zlib licence): the script machine the game embeds. Built with 32-bit
# SQInteger (no _SQ64) on every host - the compiled scripts store their counts and integers in 4
# bytes, and Squirrel 2's loader reads them as SQInteger
file(GLOB SQUIRREL_SOURCES ${THIRD_PARTY_DIR}/squirrel2/squirrel/*.cpp ${THIRD_PARTY_DIR}/squirrel2/sqstdlib/*.cpp)
if(IOS) # (its system library - system(), getenv: unavailable on iOS - is registered by nothing here)
    list(FILTER SQUIRREL_SOURCES EXCLUDE REGEX "sqstdsystem\\.cpp$")
endif()
add_library(squirrel2 STATIC ${SQUIRREL_SOURCES})
target_include_directories(squirrel2 PUBLIC ${THIRD_PARTY_DIR}/squirrel2/include)
if(MINGW)
    target_include_directories(squirrel2 BEFORE PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/script/mingw) # (64-bit SQInteger)
endif()
target_include_directories(squirrel2 PRIVATE ${THIRD_PARTY_DIR}/squirrel2/squirrel)
target_compile_options(squirrel2 PRIVATE $<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w -fno-strict-aliasing>
    $<IF:$<CXX_COMPILER_ID:MSVC>,/FI${CMAKE_CURRENT_SOURCE_DIR}/src/script/squirrel_prefix.h,-include ${CMAKE_CURRENT_SOURCE_DIR}/src/script/squirrel_prefix.h>)

# The port's own interface text in other languages (platform/ui_text.hpp): lang/<code>.po built in (cr2uitext, below)
file(GLOB UI_TEXT_CATALOGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lang/*.po)
# (the catalogs' list as a file, rewritten only when it changes: a .po removed reruns the embedding too -
# a removed input alone does not make the output stale, and the catalog stayed built in)
string(REPLACE ";" "\n" ui_text_list "${UI_TEXT_CATALOGS}")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ui_text_catalogs.list CONTENT "${ui_text_list}\n" @ONLY)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/ui_text_catalogs.cpp
    COMMAND ${CMAKE_COMMAND} -DLANG_DIR=${CMAKE_CURRENT_SOURCE_DIR}/lang -DOUT=${CMAKE_CURRENT_BINARY_DIR}/ui_text_catalogs.cpp
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_lang.cmake
    DEPENDS ${UI_TEXT_CATALOGS} ${CMAKE_CURRENT_BINARY_DIR}/ui_text_catalogs.list ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_lang.cmake
    COMMENT "Interface text catalogs (lang/*.po)")

# Core library: everything that is not an app entry point, so tools can reuse it
add_library(cr2core STATIC
    src/assets/mvgl.cpp
    src/assets/vita_pfs.cpp
    src/crypto/crypto.cpp
    src/assets/image.cpp
    src/assets/geom.cpp
    src/assets/smooth.cpp
    src/assets/skeleton.cpp
    src/assets/maptable.cpp
    src/assets/release.cpp
    src/assets/hd_texture.cpp
    src/assets/gltf_figure.cpp
    src/assets/text.cpp
    src/field/fieldmap.cpp
    src/field/collision.cpp
    src/field/navigation.cpp
    src/field/character.cpp
    src/field/gimmicks.cpp
    src/field/fieldscript.cpp
    src/event/scene.cpp
    src/event/runtime.cpp
    src/gfx/material.cpp
    src/gfx/text.cpp
    src/script/vm.cpp
    src/script/gamestate.cpp
    src/script/gamesave.cpp
    src/battle/battledata.cpp
    src/battle/rules.cpp
    src/battle/motion.cpp
    src/battle/camera.cpp
    src/battle/script.cpp
    src/battle/command.cpp
    src/battle/special.cpp
    src/battle/glass.cpp
    src/field/treasure.cpp
    src/audio/sounddata.cpp
    src/audio/streams.cpp
    third_party/stb/stb_vorbis.c
    third_party/gltf_libs.c
)
# The iPad's music (AAC in CAF): FAAD2 - the system's when pkg-config finds it, else the copy in
# third_party/faad2 (FAAD2 2.11.1's libfaad, CR1:U's). CR2_BUNDLED_FAAD2=ON forces the bundled one.
option(CR2_BUNDLED_FAAD2 "Build the bundled FAAD2 even if the system has one" OFF)
if(NOT CR2_BUNDLED_FAAD2)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(FAAD2 QUIET IMPORTED_TARGET faad2)
    endif()
endif()
if(FAAD2_FOUND)
    target_link_libraries(cr2core PUBLIC PkgConfig::FAAD2)
    target_compile_definitions(cr2core PUBLIC CR2_HAVE_FAAD2=1)
    message(STATUS "iPad music: FAAD2 ${FAAD2_VERSION} (system)")
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/faad2/libfaad/decoder.c)
    file(GLOB CR2_FAAD_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/faad2/libfaad/*.c)
    add_library(cr2_faad2 STATIC ${CR2_FAAD_SOURCES})
    target_include_directories(cr2_faad2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/faad2/include
                               PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/faad2/libfaad)
    # (FAAD2's own CMakeLists' fixed configuration: floating point, DRC, no DRM)
    target_compile_definitions(cr2_faad2 PRIVATE APPLY_DRC HAVE_INTTYPES_H=1 HAVE_MEMCPY=1 HAVE_STRING_H=1
                               STDC_HEADERS=1 PACKAGE_VERSION="2.11.1")
    if(NOT MSVC)
        target_compile_definitions(cr2_faad2 PRIVATE HAVE_STRINGS_H=1 HAVE_SYS_STAT_H=1 HAVE_SYS_TYPES_H=1)
    endif()
    include(CheckSymbolExists)
    if(NOT MSVC)
        set(CMAKE_REQUIRED_LIBRARIES m)
    endif()
    check_symbol_exists(lrintf "math.h" CR2_HAVE_LRINTF)
    unset(CMAKE_REQUIRED_LIBRARIES)
    if(CR2_HAVE_LRINTF)
        target_compile_definitions(cr2_faad2 PRIVATE HAVE_LRINTF=1)
    endif()
    if(MSVC)
        target_compile_options(cr2_faad2 PRIVATE /w)
    else()
        target_compile_options(cr2_faad2 PRIVATE -w)
        find_library(CR2_MATH_LIBRARY m)
        if(CR2_MATH_LIBRARY)
            target_link_libraries(cr2_faad2 PUBLIC ${CR2_MATH_LIBRARY})
        endif()
    endif()
    set_target_properties(cr2_faad2 PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(cr2core PUBLIC cr2_faad2)
    target_compile_definitions(cr2core PUBLIC CR2_HAVE_FAAD2=1)
    message(STATUS "iPad music: FAAD2 2.11.1 (bundled)")
else()
    message(STATUS "iPad music: no FAAD2, not played")
endif()
# The Vita's music (ATRAC9 in SXD): LibAtrac9's C decoder (CR1:U's copy), built here
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libatrac9/src/libatrac9.c)
    file(GLOB CR2_ATRAC9_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libatrac9/src/*.c)
    add_library(cr2_atrac9 STATIC ${CR2_ATRAC9_SOURCES})
    target_include_directories(cr2_atrac9 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party/libatrac9/src)
    # (its header marks the functions dllimport under MSVC unless COMPILING_DLL: a static library here)
    target_compile_definitions(cr2_atrac9 PUBLIC COMPILING_DLL)
    if(MSVC)
        target_compile_options(cr2_atrac9 PRIVATE /w)
    else()
        target_compile_options(cr2_atrac9 PRIVATE -w)
        find_library(CR2_ATRAC9_MATH m)
        if(CR2_ATRAC9_MATH)
            target_link_libraries(cr2_atrac9 PUBLIC ${CR2_ATRAC9_MATH})
        endif()
    endif()
    set_target_properties(cr2_atrac9 PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(cr2core PUBLIC cr2_atrac9)
    target_compile_definitions(cr2core PUBLIC CR2_HAVE_ATRAC9=1)
    message(STATUS "Vita music: LibAtrac9 (bundled)")
endif()
# stb_vorbis (public domain, vendored - CR1:U's copy): the Android release's music (Ogg Vorbis)
set_source_files_properties(third_party/stb/stb_vorbis.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
# cgltf 1.13 (MIT), stb_image 2.30 and stb_image_write 1.16 (public domain / MIT), vendored: the
# model bridge's glTF reading, its pictures' decoding and the exports' PNGs (assets/gltf_figure.cpp)
set_source_files_properties(third_party/gltf_libs.c PROPERTIES COMPILE_OPTIONS "$<IF:$<C_COMPILER_ID:MSVC>,/w,-w>")
target_include_directories(cr2core SYSTEM PRIVATE third_party)
target_include_directories(cr2core PUBLIC src)
target_include_directories(cr2core PRIVATE third_party/hevag) # (the HE-VAG filter table: vgmstream's, ISC)
target_link_libraries(cr2core PUBLIC squirrel2)
if(APPLE) # (gfx/text.cpp: the system's fonts by name from CoreText - iOS has none at fixed paths)
    target_link_libraries(cr2core PUBLIC "-framework CoreText" "-framework CoreFoundation")
endif()
# The Android release's APK (its library: the maps' table; its fonts): zlib (the system's) inflates
# them; without it, only an unpacked APK's
# zlib and the like: the system's, else (Windows, macOS, Android - CR_FETCH_DEPS) built here from
# their sources, static
option(CR_FETCH_DEPS "Build zlib (and FreeType) from source where the system has none" ON)
find_package(ZLIB QUIET)
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
    set(CR_FETCH_EXCLUDE EXCLUDE_FROM_ALL)
endif()
if(NOT ZLIB_FOUND AND CR_FETCH_DEPS)
    include(FetchContent)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5) # (zlib's asks for CMake 2.4, which CMake 4 refuses)
    FetchContent_Declare(zlib GIT_REPOSITORY https://github.com/madler/zlib.git GIT_TAG v1.3.1 GIT_SHALLOW TRUE ${CR_FETCH_EXCLUDE})
    # The excluded dependency's example is not built or part of the port's tests.
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "Build zlib example programs" FORCE)
    FetchContent_MakeAvailable(zlib)
    set_target_properties(zlibstatic PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${zlib_SOURCE_DIR};${zlib_BINARY_DIR}")
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
    set(ZLIB_FOUND TRUE)
    set(ZLIB_LIBRARY zlibstatic) # (the find module's own names too: FreeType's build reads them)
    set(ZLIB_LIBRARIES zlibstatic)
    set(ZLIB_INCLUDE_DIR "${zlib_SOURCE_DIR};${zlib_BINARY_DIR}")
    set(ZLIB_INCLUDE_DIRS "${zlib_SOURCE_DIR};${zlib_BINARY_DIR}")
    set(ZLIB_VERSION_STRING "1.3.1 (built here)")
endif()
if(NOT ZLIB_FOUND)
    message(FATAL_ERROR "The Vita save importer requires zlib. Install zlib or enable CR_FETCH_DEPS.")
endif()
if(ZLIB_FOUND)
    target_link_libraries(cr2core PUBLIC ZLIB::ZLIB)
    target_compile_definitions(cr2core PUBLIC CR2_HAVE_ZLIB=1) # (public: the viewer's setup unpacks an .ipa)
    message(STATUS "APK: zlib ${ZLIB_VERSION_STRING}")
else()
    message(STATUS "APK: zlib not found - an unpacked APK only")
endif()
# The game's text: FreeType (the system's) draws the release's fonts (gfx/text.cpp); without it,
# no text
find_package(Freetype QUIET)
if(NOT FREETYPE_FOUND AND CR_FETCH_DEPS)
    include(FetchContent)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
    set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
    FetchContent_Declare(freetype GIT_REPOSITORY https://github.com/freetype/freetype.git GIT_TAG VER-2-13-3 GIT_SHALLOW TRUE ${CR_FETCH_EXCLUDE})
    set(SKIP_INSTALL_ALL ON)
    set(cr_zlib_found ${ZLIB_FOUND})
    set(ZLIB_FOUND FALSE) # (FreeType links zlib whenever it is found, FT_DISABLE_ZLIB or not)
    FetchContent_MakeAvailable(freetype)
    set(ZLIB_FOUND ${cr_zlib_found})
    add_library(Freetype::Freetype ALIAS freetype)
    set(FREETYPE_FOUND TRUE)
    set(FREETYPE_VERSION_STRING "2.13.3 (built here)")
endif()
if(FREETYPE_FOUND)
    target_link_libraries(cr2core PUBLIC Freetype::Freetype)
    target_compile_definitions(cr2core PRIVATE CR2_HAVE_FREETYPE=1)
    message(STATUS "Text: FreeType ${FREETYPE_VERSION_STRING}")
else()
    message(STATUS "Text: FreeType not found - no text")
endif()

if(NOT IOS) # (the command-line tool: a desktop's)
    add_executable(cr2tool tools/cr2tool.cpp)
    target_link_libraries(cr2tool PRIVATE cr2core)
endif()

# The viewer: SDL3 and OpenGL 3.3. SDL3 is built from source on every platform, from SDL's development branch at 59ccf612
# (2026-11-14, SDL 3.5.0): the Flydigi Vader 4 Pro, wired and through its receiver, isn't found with 3.4.20 - not
# with its HIDAPI Flydigi driver off either (CRO-U #4) -, and works with that commit, as the metastigma fork has it
# and its user verified (metastigma/CRO-U-metastigma#42, #45): SDL's Flydigi XInput detection and ignored-devices
# fixes after 3.4.20. Windows since 2026-11-14, every platform since 2026-11-20, so all controllers get the same
# SDL; the system's package isn't used (Linux distributions carry 3.4). Android's Java glue comes from the same
# commit (android/SDL, which needs compileSdk 36). Back to a release once one carries the fixes
include(FetchContent)
FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG 59ccf612c1ee00e3845947503ead7da3f46f6615)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(SDL3)
# Vulkan back end: the loader + headers and glslc (shaders are compiled to SPIR-V at build time
# and embedded). Without them the game builds with OpenGL only.
# iOS: MoltenVK linked into the app (a MoltenVK release's static xcframework - CR_MOLTENVK, the folder
# holding its MoltenVK/static and MoltenVK/include), no loader: SDL finds vkGetInstanceProcAddr in the
# program itself (SDL_uikitvulkan.m); glslc the build machine's
set(CR_MOLTENVK "" CACHE PATH "a MoltenVK release's MoltenVK folder (iOS: MoltenVK/static, MoltenVK/include; macOS: its dylib bundled)")
if(IOS AND CR_MOLTENVK)
    set(mvk_lib ${CR_MOLTENVK}/MoltenVK/static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a)
    if(EXISTS ${mvk_lib})
        add_library(Vulkan::Vulkan STATIC IMPORTED)
        set_target_properties(Vulkan::Vulkan PROPERTIES IMPORTED_LOCATION ${mvk_lib}
            INTERFACE_INCLUDE_DIRECTORIES ${CR_MOLTENVK}/MoltenVK/include
            INTERFACE_LINK_LIBRARIES "-framework Metal;-framework IOSurface;-framework QuartzCore;-framework UIKit;-framework Foundation;-framework CoreGraphics;c++")
        set(Vulkan_FOUND TRUE)
        set(Vulkan_INCLUDE_DIRS ${CR_MOLTENVK}/MoltenVK/include)
        set(Vulkan_VERSION "MoltenVK (static, iOS)")
        find_program(GLSLC glslc HINTS $ENV{VULKAN_SDK}/bin NO_CMAKE_FIND_ROOT_PATH)
    else()
        message(WARNING "CR_MOLTENVK: no ${mvk_lib} - OpenGL ES alone")
    endif()
endif()
if(NOT IOS)
    find_package(Vulkan QUIET)
endif()
if(NOT Vulkan_FOUND AND MINGW AND CMAKE_CROSSCOMPILING)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/mingw-vulkan.cmake) # (llvm-mingw: no Vulkan SDK)
endif()
# (HINTS takes folders: FindVulkan's glslc is a file's path - its folder, for an SDK's glslc not on PATH)
get_filename_component(cr_glslc_dir "${Vulkan_GLSLC_EXECUTABLE}" DIRECTORY)
find_program(GLSLC glslc HINTS ${cr_glslc_dir})
set(CR_VULKAN OFF)
if(Vulkan_FOUND AND GLSLC AND NOT ANDROID) # (Android: GLES 3; iOS: MoltenVK, GLES 3 the fallback)
    set(CR_VULKAN ON)
    set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/shaders)
    set(SHADER_OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders)
    file(MAKE_DIRECTORY ${SHADER_OUT})
    set(SHADER_INCS)
    foreach(s quad.vert quad.frag mesh.vert mesh.frag)
        add_custom_command(OUTPUT ${SHADER_OUT}/${s}.inc
            COMMAND ${GLSLC} -O -mfmt=c -I ${SHADER_DIR} ${SHADER_DIR}/${s} -o ${SHADER_OUT}/${s}.inc
            DEPENDS ${SHADER_DIR}/${s} ${SHADER_DIR}/common.glsl ${SHADER_DIR}/shading.glsl ${SHADER_DIR}/shade_flags.h
            COMMENT "glslc ${s}")
        list(APPEND SHADER_INCS ${SHADER_OUT}/${s}.inc)
    endforeach()
    # Scene variants (temporal upscaling): + motion vectors and a reactive mask
    foreach(s quad.vert quad.frag mesh.vert mesh.frag)
        add_custom_command(OUTPUT ${SHADER_OUT}/scene_${s}.inc
            COMMAND ${GLSLC} -O -mfmt=c -DSCENE=1 -I ${SHADER_DIR} ${SHADER_DIR}/${s} -o ${SHADER_OUT}/scene_${s}.inc
            DEPENDS ${SHADER_DIR}/${s} ${SHADER_DIR}/common.glsl ${SHADER_DIR}/shading.glsl ${SHADER_DIR}/shade_flags.h
            COMMENT "glslc ${s} (scene)")
        list(APPEND SHADER_INCS ${SHADER_OUT}/scene_${s}.inc)
    endforeach()
    # AMD FidelityFX FSR 3.1.6 upscaler passes (third_party/fidelityfx, MIT), as AMD's Vulkan
    # back end builds them: 32-bit maths, Lanczos approximation, render-size motion vectors
    set(FFX_DIR ${THIRD_PARTY_DIR}/fidelityfx)
    file(GLOB FFX_HEADERS ${FFX_DIR}/gpu/*.h ${FFX_DIR}/gpu/*/*.h)
    set(FFX_DEFS -DFFX_GPU=1 -DFFX_GLSL=1 -DFFX_HALF=0
        -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF=0
        -DFFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF=0
        -DFFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF=0
        -DFFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF=0
        -DFFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE=2
        -DFFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE=1
        -DFFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT=0
        -DFFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS=1
        -DFFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS=0
        -DFFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH=0)
    foreach(p prepare_inputs luma_pyramid shading_change_pyramid shading_change prepare_reactivity
              luma_instability accumulate accumulate_sharpen rcas)
        set(src ${p})
        set(sharpen 0)
        if(p STREQUAL "accumulate_sharpen")
            set(src accumulate)
            set(sharpen 1)
        endif()
        add_custom_command(OUTPUT ${SHADER_OUT}/fsr3_${p}.inc
            COMMAND ${GLSLC} -fshader-stage=comp --target-env=vulkan1.2 -O -mfmt=c ${FFX_DEFS}
                    -DFFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING=${sharpen}
                    -I ${FFX_DIR}/gpu -I ${FFX_DIR}/gpu/fsr3upscaler
                    ${FFX_DIR}/passes/ffx_fsr3upscaler_${src}_pass.glsl -o ${SHADER_OUT}/fsr3_${p}.inc
            DEPENDS ${FFX_DIR}/passes/ffx_fsr3upscaler_${src}_pass.glsl ${FFX_HEADERS}
            COMMENT "glslc FSR 3.1 ${p}")
        list(APPEND SHADER_INCS ${SHADER_OUT}/fsr3_${p}.inc)
    endforeach()
    add_custom_target(cr_shaders DEPENDS ${SHADER_INCS})
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/dlss.cmake) # (NVIDIA DLSS: CR_DLSS, cr_link_dlss)
    if(NOT MSVC)
        set_source_files_properties(src/gfx/vk_device.cpp src/gfx/vk_fsr3.cpp src/gfx/vk_dlss.cpp src/gfx/vk_fsr4.cpp
                                    PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
    endif()
    message(STATUS "Renderer: Vulkan ${Vulkan_VERSION} (the default) and OpenGL")
else()
    message(STATUS "Renderer: OpenGL only (Vulkan loader or glslc not found)")
endif()
# (DLSS needs the Vulkan renderer: dlss.cmake's own check does not run without it)
option(CR_DLSS_REQUIRED "Fail if the DLSS SDK is not found (CI's DLSS check)" OFF)
if(CR_DLSS_REQUIRED AND NOT CR_DLSS)
    message(FATAL_ERROR "DLSS: CR_DLSS_REQUIRED, but no DLSS (the Vulkan renderer is off: no Vulkan loader or glslc)")
endif()

# The shaders' shared GLSL as C++ strings, for the GL device (Vulkan's are compiled by glslc)
set(GLSL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/shaders)
set(GLSL_OUT ${CMAKE_CURRENT_BINARY_DIR}/glsl)
file(MAKE_DIRECTORY ${GLSL_OUT})
set(GLSL_INCS)
foreach(f shade_flags.h shading.glsl)
    add_custom_command(OUTPUT ${GLSL_OUT}/${f}.inc
        COMMAND ${CMAKE_COMMAND} -DIN=${GLSL_DIR}/${f} -DOUT=${GLSL_OUT}/${f}.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        DEPENDS ${GLSL_DIR}/${f} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed.cmake
        COMMENT "embed ${f}")
    list(APPEND GLSL_INCS ${GLSL_OUT}/${f}.inc)
endforeach()
add_custom_target(cr_glsl DEPENDS ${GLSL_INCS})

set(VIEWER_SOURCES
    src/viewer/main.cpp
    src/viewer/viewer_gfx.cpp
    src/viewer/viewer_battle.cpp
    src/viewer/viewer_event.cpp
    src/platform/vita_import_archive.cpp
    src/viewer/viewer_fan.cpp
    src/viewer/viewer_menus.cpp
    src/viewer/audio.cpp
    src/viewer/setup.cpp
    src/gfx/gl.cpp
    src/gfx/gl_device.cpp
    src/gfx/vk_device.cpp
)
if(CR_VULKAN)
    list(APPEND VIEWER_SOURCES src/gfx/vk_fsr3.cpp src/gfx/vk_dlss.cpp src/gfx/vk_fsr4.cpp)
    if(APPLE) # (MetalFX's upscaler: Objective-C++)
        list(APPEND VIEWER_SOURCES src/gfx/vk_metalfx.mm)
        set_source_files_properties(src/gfx/vk_metalfx.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/apple-vulkan.cmake)
    endif()
endif()
if(ANDROID)
    # SDL's Android Java glue loads libmain.so (android/: the Gradle project)
    add_library(cr2view SHARED ${VIEWER_SOURCES})
    set_target_properties(cr2view PROPERTIES OUTPUT_NAME main)
    target_link_libraries(cr2view PRIVATE log android)
else()
    add_executable(cr2view WIN32 MACOSX_BUNDLE ${VIEWER_SOURCES})
endif()
# The GL device on OpenGL ES 3.0: Android's; elsewhere (Mesa's GLES) a test of that path
option(CR2_GLES "OpenGL ES 3.0 for the GL device" ${ANDROID})
if(IOS) # iPhone and iPad: OpenGL ES 3.0 as Android's (the fallback to MoltenVK), the app's Documents its game folder
    # (Files, Finder) - packaging/ios/Info.plist.in; built unsigned (the .ipa is signed by whoever sideloads it)
    # The open dialogs SDL has none for on iOS: the system's document picker (platform/ios_picker.mm)
    target_sources(cr2view PRIVATE src/platform/ios_picker.mm)
    set_source_files_properties(src/platform/ios_picker.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(cr2view PRIVATE "-framework OpenGLES" "-framework QuartzCore" "-framework UIKit" "-framework UniformTypeIdentifiers")
    target_compile_definitions(cr2view PRIVATE CR_GLES=1)
    set_target_properties(cr2view PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/../packaging/ios/Info.plist.in
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${CR_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${CR_VERSION}"
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "local.preservation.chaosrings2"
        XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
    message(STATUS "GL device: OpenGL ES 3.0 (iOS)")
elseif(CR2_GLES)
    find_library(CR2_GLES_LIBRARY NAMES GLESv3 GLESv2 REQUIRED)
    target_link_libraries(cr2view PRIVATE ${CR2_GLES_LIBRARY})
    target_compile_definitions(cr2view PRIVATE CR_GLES=1)
    message(STATUS "GL device: OpenGL ES 3.0 (${CR2_GLES_LIBRARY})")
endif()
# (its own library: it reads loose catalogs and the system's locale through SDL, which cr2core goes without)
add_library(cr2uitext STATIC src/platform/ui_text.cpp ${CMAKE_CURRENT_BINARY_DIR}/ui_text_catalogs.cpp)
target_include_directories(cr2uitext PUBLIC src)
target_link_libraries(cr2uitext PUBLIC SDL3::SDL3)
target_link_libraries(cr2view PRIVATE cr2core cr2uitext SDL3::SDL3)
# The setup (viewer/setup.cpp): a Vita NoNpDrm dump's files decrypted (assets/vita_pfs, its SELF
# programs too - crypto/: the project's own, in cr2core) - the first start's, a phone's too, and one
# copied into vita/ on any start -, and a dump's archive - .rar, .7z, .zip, .vpk - unpacked (libarchive:
# the system's, else built here - CR_FETCH_DEPS; without it, a folder only). iOS too: a dump or its
# archive copied into the Files app's vita/, or picked in the setup, is decrypted there as on a
# desktop or a phone
target_compile_definitions(cr2view PRIVATE CR_HAVE_VITA_DECRYPT=1)
find_package(LibArchive QUIET)
if(NOT LibArchive_FOUND AND CR_FETCH_DEPS)
    include(FetchContent)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    foreach(off ENABLE_OPENSSL ENABLE_MBEDTLS ENABLE_NETTLE ENABLE_LIBB2 ENABLE_LZ4 ENABLE_LZO ENABLE_ZSTD ENABLE_BZip2 ENABLE_LIBXML2
                ENABLE_EXPAT ENABLE_PCREPOSIX ENABLE_PCRE2POSIX ENABLE_LIBGCC ENABLE_CNG ENABLE_TAR ENABLE_CPIO ENABLE_CAT ENABLE_UNZIP
                ENABLE_XATTR ENABLE_ACL ENABLE_ICONV ENABLE_TEST ENABLE_INSTALL ENABLE_WERROR)
        set(${off} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(POSIX_REGEX_LIB NONE CACHE STRING "" FORCE) # (no regular expressions: only its readers are used)
    if(MSVC) # (its checks miss the C runtime's wide-string functions under MSVC, then it defines its own: C2169)
        foreach(have HAVE_WCSCPY HAVE_WCSLEN HAVE_WMEMCMP HAVE_WMEMCPY HAVE_WMEMMOVE)
            set(${have} 1 CACHE INTERNAL "")
        endforeach()
    endif()
    # (7z's LZMA - a Vita dump may be one -: the system's liblzma, else xz's built here)
    find_package(LibLZMA QUIET)
    if(NOT LIBLZMA_FOUND)
        foreach(off XZ_TOOL_XZ XZ_TOOL_XZDEC XZ_TOOL_LZMADEC XZ_TOOL_LZMAINFO XZ_TOOL_SCRIPTS XZ_TOOL_SYMLINKS XZ_TOOL_SYMLINKS_LZMA XZ_NLS XZ_DOXYGEN BUILD_TESTING)
            set(${off} OFF CACHE BOOL "" FORCE)
        endforeach()
        FetchContent_Declare(xz GIT_REPOSITORY https://github.com/tukaani-project/xz.git GIT_TAG v5.8.1 GIT_SHALLOW TRUE ${CR_FETCH_EXCLUDE})
        FetchContent_MakeAvailable(xz)
        # (libarchive's find: this liblzma by its target's name, its checks taken as passed - it isn't built yet)
        set(LIBLZMA_INCLUDE_DIR ${xz_SOURCE_DIR}/src/liblzma/api CACHE PATH "" FORCE)
        set(LIBLZMA_LIBRARY liblzma CACHE STRING "" FORCE)
        set(LIBLZMA_LIBRARY_RELEASE liblzma CACHE STRING "" FORCE) # (newer CMake's find takes the library from this)
        foreach(have LIBLZMA_HAS_AUTO_DECODER LIBLZMA_HAS_EASY_ENCODER LIBLZMA_HAS_LZMA_PRESET)
            set(${have} TRUE CACHE INTERNAL "")
        endforeach()
    endif()
    FetchContent_Declare(libarchive GIT_REPOSITORY https://github.com/libarchive/libarchive.git GIT_TAG v3.8.11 GIT_SHALLOW TRUE ${CR_FETCH_EXCLUDE})
    FetchContent_MakeAvailable(libarchive)
    target_include_directories(archive_static INTERFACE ${libarchive_SOURCE_DIR}/libarchive)
    target_compile_definitions(archive_static INTERFACE LIBARCHIVE_STATIC)
    add_library(LibArchive::LibArchive ALIAS archive_static)
    set(LibArchive_FOUND TRUE)
    set(LibArchive_VERSION "3.8.11 (built here)")
endif()
if(LibArchive_FOUND)
    target_link_libraries(cr2view PRIVATE LibArchive::LibArchive)
    target_compile_definitions(cr2view PRIVATE CR_HAVE_LIBARCHIVE=1)
    message(STATUS "Setup: Vita dumps decrypted; archives through libarchive ${LibArchive_VERSION}")
else()
    message(STATUS "Setup: Vita dumps decrypted; no libarchive - a dump's archive unpacked first")
endif()
set_target_properties(cr2view PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Chaos Rings II"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.preservation.chaosrings2")
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/app-icon.cmake)
cr_app_icon(cr2view chaosrings2)
add_dependencies(cr2view cr_glsl)
target_include_directories(cr2view PRIVATE ${GLSL_OUT})
if(CR_VULKAN)
    add_dependencies(cr2view cr_shaders)
    target_include_directories(cr2view PRIVATE ${SHADER_OUT})
    target_link_libraries(cr2view PRIVATE Vulkan::Vulkan)
    if(MSVC) # (no Vulkan on the PC: the game still starts, SDL's window refused and OpenGL tried)
        target_link_options(cr2view PRIVATE /DELAYLOAD:vulkan-1.dll)
        target_link_libraries(cr2view PRIVATE delayimp)
    endif()
    if(APPLE)
        cr_apple_vulkan(cr2view)
    endif()
    target_compile_definitions(cr2view PRIVATE CR_HAVE_VULKAN=1)
    # AMD FSR 4: the FSR API's headers (third_party/ffx, MIT); AMD's DLLs are loaded at run time from fsr4/
    target_include_directories(cr2view SYSTEM PRIVATE ${THIRD_PARTY_DIR}/ffx/api/include ${THIRD_PARTY_DIR}/ffx/upscalers/include)
    if(CR_DLSS)
        cr_link_dlss(cr2view)
    endif()
endif()

# In-process save importer tests, with synthetic exports and no game assets.
if(NOT ANDROID AND NOT IOS)
    enable_testing()
    add_executable(vita-import-tests tools/vita_import_test.cpp src/platform/vita_import_archive.cpp)
    target_link_libraries(vita-import-tests PRIVATE cr2core cr2uitext SDL3::SDL3)
    if(LibArchive_FOUND) # (an export's archive: Android's import, here its unpacking checked)
        target_link_libraries(vita-import-tests PRIVATE LibArchive::LibArchive)
        target_compile_definitions(vita-import-tests PRIVATE CR_HAVE_LIBARCHIVE=1)
    endif()
    add_test(NAME vita-import COMMAND vita-import-tests)
    # (setup.cpp: the game's own; the trilogy's shared vita/PCSG00457/ - the other ports' parts kept)
    add_executable(vita-shared-tests tools/vita_shared_test.cpp src/viewer/setup.cpp)
    target_include_directories(vita-shared-tests PRIVATE src)
    target_link_libraries(vita-shared-tests PRIVATE cr2core cr2uitext SDL3::SDL3)
    target_compile_definitions(vita-shared-tests PRIVATE CR_HAVE_VITA_DECRYPT=1) # (as the game's: assets/vita_pfs, crypto/ in cr2core)
    add_test(NAME vita-shared COMMAND vita-shared-tests)
    add_executable(ui-text-tests tools/ui_text_test.cpp)
    target_include_directories(ui-text-tests PRIVATE src)
    target_link_libraries(ui-text-tests PRIVATE cr2uitext SDL3::SDL3)
    add_test(NAME ui-text COMMAND ui-text-tests)
    # the catalogs up to date with the code's strings (tools/ui_strings.py)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME ui-strings COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/ui_strings.py --check)
    endif()
    find_package(Threads REQUIRED)
    add_executable(input-cancel-tests tools/input_cancel_test.cpp)
    target_include_directories(input-cancel-tests PRIVATE src)
    target_link_libraries(input-cancel-tests PRIVATE SDL3::SDL3 Threads::Threads)
    add_test(NAME input-cancel COMMAND input-cancel-tests)
    add_executable(lifecycle-clock-tests tools/lifecycle_clock_test.cpp)
    target_include_directories(lifecycle-clock-tests PRIVATE src)
    target_link_libraries(lifecycle-clock-tests PRIVATE SDL3::SDL3 Threads::Threads)
    add_test(NAME lifecycle-clock COMMAND lifecycle-clock-tests)
    add_executable(gl-context-tests tools/gl_context_test.cpp src/gfx/gl.cpp src/gfx/gl_device.cpp)
    add_dependencies(gl-context-tests cr_glsl)
    target_include_directories(gl-context-tests PRIVATE ${GLSL_OUT})
    target_link_libraries(gl-context-tests PRIVATE cr2core SDL3::SDL3)
    if(CR2_GLES)
        target_compile_definitions(gl-context-tests PRIVATE CR_GLES=1)
        target_link_libraries(gl-context-tests PRIVATE ${CR2_GLES_LIBRARY})
    endif()
    add_test(NAME gl-context-recovery COMMAND gl-context-tests)
    set_tests_properties(gl-context-recovery PROPERTIES SKIP_RETURN_CODE 77)

    add_test(NAME viewer-input-cancel COMMAND cr2view --selftest-input-cancel)
    add_test(NAME viewer-pad-controls COMMAND cr2view --selftest-pad-controls)
    add_test(NAME viewer-lifecycle-clock COMMAND cr2view --selftest-lifecycle-clock)
    add_executable(audio-player-tests tools/audio_player_test.cpp src/viewer/audio.cpp)
    target_link_libraries(audio-player-tests PRIVATE cr2core SDL3::SDL3)
    add_test(NAME audio-player COMMAND audio-player-tests)
    add_test(NAME viewer-scene-audio COMMAND cr2view --selftest-scene-audio)
    add_test(NAME viewer-session-ui COMMAND cr2view --selftest-session-ui)
    add_test(NAME viewer-field-restore COMMAND cr2view --selftest-field-restore)
    add_test(NAME viewer-new-session COMMAND cr2view --selftest-new-session)
    # RecompLauncher's setup step given a file that isn't the game (too short even for a zip's end record): it
    # says so (`wrong-input game`) instead of crashing, its data folder the build's own
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/prepare-test/fake.ipa "not a game")
    add_test(NAME viewer-prepare-bad-copy COMMAND cr2view --prepare --game=${CMAKE_CURRENT_BINARY_DIR}/prepare-test/fake.ipa)
    set_tests_properties(viewer-prepare-bad-copy PROPERTIES
        ENVIRONMENT "RECOMPLAUNCHER_DATA=${CMAKE_CURRENT_BINARY_DIR}/prepare-test/data;SDL_AUDIO_DRIVER=dummy"
        PASS_REGULAR_EXPRESSION "wrong-input game fake.ipa")
    add_test(NAME viewer-set-settings COMMAND cr2view --selftest-set-settings) # (--set: this run's alone, unless changed in Options)
    set_tests_properties(viewer-set-settings PROPERTIES ENVIRONMENT "RECOMPLAUNCHER_DATA=${CMAKE_CURRENT_BINARY_DIR}/set-settings-test")
    add_executable(atomic-file-tests tools/atomic_file_test.cpp)
    target_include_directories(atomic-file-tests PRIVATE src)
    target_link_libraries(atomic-file-tests PRIVATE SDL3::SDL3)
    add_test(NAME atomic-file COMMAND atomic-file-tests)
    add_executable(hd-texture-tests tools/hd_texture_test.cpp)
    target_include_directories(hd-texture-tests PRIVATE src third_party)
    target_link_libraries(hd-texture-tests PRIVATE cr2core)
    add_test(NAME hd-texture COMMAND hd-texture-tests)
    add_executable(mobile-input-tests tools/mobile_input_test.cpp)
    target_link_libraries(mobile-input-tests PRIVATE cr2core SDL3::SDL3)
    target_compile_definitions(mobile-input-tests PRIVATE TEST_NAMESPACE=cr2)
    add_test(NAME mobile-input COMMAND mobile-input-tests)
    add_executable(save-integrity-tests tools/save_integrity_test.cpp)
    target_link_libraries(save-integrity-tests PRIVATE cr2core SDL3::SDL3)
    target_compile_definitions(save-integrity-tests PRIVATE TEST_NAMESPACE=cr2 SAVE_LAST_REQUIRED="map")
    add_test(NAME save-integrity COMMAND save-integrity-tests)
    add_executable(vita-pfs-tests tools/vita_pfs_test.cpp)
    target_link_libraries(vita-pfs-tests PRIVATE cr2core)
    add_test(NAME vita-pfs COMMAND vita-pfs-tests)
    add_executable(android-fonts-tests tools/android_fonts_test.cpp) # (TextRasterizer::androidFonts on made-up systems)
    target_link_libraries(android-fonts-tests PRIVATE cr2core)
    add_test(NAME android-fonts COMMAND android-fonts-tests)
    add_executable(event-reset-tests tools/event_reset_test.cpp)
    target_link_libraries(event-reset-tests PRIVATE cr2core SDL3::SDL3)
    target_compile_definitions(event-reset-tests PRIVATE TEST_NAMESPACE=cr2)
    add_test(NAME event-reset COMMAND event-reset-tests)
    if(TARGET cr2_atrac9)
        add_executable(atrac9-bits-tests tools/atrac9_bits_test.cpp)
        target_link_libraries(atrac9-bits-tests PRIVATE cr2_atrac9)
        add_test(NAME atrac9-bits COMMAND atrac9-bits-tests)
    endif()
endif()
