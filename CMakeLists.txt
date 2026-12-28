cmake_minimum_required(VERSION 3.16)
file(STRINGS VERSION VERSION)
project(BikerMiceRecomp VERSION ${VERSION} LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  message(FATAL_ERROR "GCC or Clang is required (on Windows use MSYS2/MinGW or clang).")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
  add_link_options(-static)
endif()
if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC") # clang with Microsoft's C library
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()
option(BUILD_GAME "Build the SDL2 game executable" ON)
set(ROM_USA "${CMAKE_SOURCE_DIR}/roms/usa.sfc" CACHE FILEPATH "Your dump of the USA cartridge")
set(ROM_EUR "${CMAKE_SOURCE_DIR}/roms/eur.sfc" CACHE FILEPATH "Your dump of the European cartridge")
set(SHARDS 8)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

# ---- recompiled code: one image per ROM the user provides ---------------------
set(GEN ${CMAKE_BINARY_DIR}/gen)
set(GEN_SOURCES)
set(IMAGE_DECLS "")
set(IMAGE_REFS "")
function(add_image tag rom sha1)
  set(outputs ${GEN}/recomp_${tag}.c)
  math(EXPR last "${SHARDS} - 1")
  foreach(i RANGE ${last})
    list(APPEND outputs ${GEN}/recomp_${tag}_${i}.c)
  endforeach()
  add_custom_command(OUTPUT ${outputs}
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/recomp.py ${rom} --sha1 ${sha1} --tag ${tag}
            --hints ${CMAKE_SOURCE_DIR}/config/${tag}.hints
            --live ${CMAKE_SOURCE_DIR}/config/${tag}.live --hooks ${CMAKE_SOURCE_DIR}/config/${tag}.hooks
            --out ${GEN} --shards ${SHARDS}
    DEPENDS ${CMAKE_SOURCE_DIR}/tools/recomp.py ${CMAKE_SOURCE_DIR}/config/${tag}.hints
            ${CMAKE_SOURCE_DIR}/config/${tag}.live ${CMAKE_SOURCE_DIR}/config/${tag}.hooks ${rom}
    COMMENT "Recompiling ${tag} ROM" VERBATIM)
  set(GEN_SOURCES ${GEN_SOURCES} ${outputs} PARENT_SCOPE)
  set(IMAGE_DECLS "${IMAGE_DECLS}extern const RecompImage g_recomp_${tag};\n" PARENT_SCOPE)
  set(IMAGE_REFS "${IMAGE_REFS}&g_recomp_${tag}, " PARENT_SCOPE)
  message(STATUS "Recompiling ${tag} from ${rom}")
endfunction()
if(EXISTS "${ROM_USA}")
  add_image(usa "${ROM_USA}" 3ea3d8b7cf36eba21a9b180a80b645ee0e221bc0)
endif()
if(EXISTS "${ROM_EUR}")
  add_image(eur "${ROM_EUR}" 6c96e44379ee4cef5556b52cb8205b4a8d50a09b)
endif()
if(NOT GEN_SOURCES)
  message(FATAL_ERROR "No ROM found. Put your own dump at roms/usa.sfc or roms/eur.sfc, or pass -DROM_USA=/path or -DROM_EUR=/path.")
endif()
file(CONFIGURE OUTPUT ${GEN}/images.c CONTENT
  "#include \"snes.h\"\n@IMAGE_DECLS@const RecompImage *const g_recomp_images[] = {@IMAGE_REFS@0};\n" @ONLY)

# ---- pictures of this project -------------------------------------------------
foreach(name shop shop_narrow shop_two shop_two_narrow)
  add_custom_command(OUTPUT ${GEN}/art_${name}.c
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/art.py ${CMAKE_SOURCE_DIR}/art/${name}.png g_art_${name} ${GEN}/art_${name}.c
    DEPENDS ${CMAKE_SOURCE_DIR}/tools/art.py ${CMAKE_SOURCE_DIR}/art/${name}.png
    COMMENT "Converting the artwork: ${name}" VERBATIM)
  list(APPEND ART_SOURCES ${GEN}/art_${name}.c)
endforeach()

add_library(core STATIC src/core/apu.c src/core/bus.c src/core/dsp.c src/core/exec.c src/core/interp.c src/core/ppu.c src/core/widescreen.c src/core/scenery.c src/core/lights.c src/core/chase.c src/core/party.c src/core/crew.c
  src/port/rom.c ${GEN}/images.c ${ART_SOURCES} ${GEN_SOURCES})
# The generated files are large; -O1 keeps the build short and is far more than fast enough.
set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-O1")
target_include_directories(core PUBLIC src/core)
target_compile_options(core PRIVATE -Wall -Wextra -Wno-unused-label)
if(UNIX)
  find_package(Threads REQUIRED)
  target_link_libraries(core PUBLIC m Threads::Threads)
endif()

add_executable(headless src/port/headless.c)
target_link_libraries(headless PRIVATE core)
add_library(net STATIC src/port/net.c)
target_link_libraries(net PUBLIC core $<$<BOOL:${WIN32}>:ws2_32>)
add_executable(nettest tests/nettest.c)
target_link_libraries(nettest PRIVATE net)

if(BUILD_GAME)
  if(SDL2_WIN) # plain directory with SDL2.dll and include/, for cross builds
    add_library(SDL2::SDL2 SHARED IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES IMPORTED_LOCATION ${SDL2_WIN}/SDL2.dll IMPORTED_IMPLIB ${SDL2_WIN}/SDL2.dll
      INTERFACE_INCLUDE_DIRECTORIES ${SDL2_WIN}/include)
  else()
    find_package(SDL2 REQUIRED)
  endif()
  add_executable(bikermice src/port/main.c src/port/menu.c src/port/riff.c src/port/looks.c src/port/rumble.c src/port/config.c src/port/music.c src/port/upnp.c)
  set_source_files_properties(src/port/music.c PROPERTIES COMPILE_OPTIONS "-w")
  target_link_libraries(bikermice PRIVATE net)
  target_link_libraries(bikermice PRIVATE SDL2::SDL2)
  set_source_files_properties(src/port/main.c PROPERTIES COMPILE_DEFINITIONS "VERSION=\"${VERSION}\"")
  if(NOT CMAKE_CROSSCOMPILING) # the logo is art of the game, so it comes from the player's ROM
    set(ICON ${GEN}/bikermice.ico)
    set(LOGO ${GEN}/logo.c)
    set(ICON_ROM ${ROM_USA})
    if(NOT EXISTS "${ROM_USA}")
      set(ICON_ROM ${ROM_EUR})
    endif()
    add_executable(makeicon src/port/icon.c)
    target_link_libraries(makeicon PRIVATE core)
    # relative to the build folder, whose own path may hold any character
    file(RELATIVE_PATH ICON_FROM ${CMAKE_BINARY_DIR} ${ICON_ROM})
    file(RELATIVE_PATH ICON_FILE ${CMAKE_BINARY_DIR} ${ICON})
    file(RELATIVE_PATH LOGO_FILE ${CMAKE_BINARY_DIR} ${LOGO})
    add_custom_command(OUTPUT ${ICON} ${LOGO} COMMAND makeicon ${ICON_FROM} ${ICON_FILE} ${LOGO_FILE}
      WORKING_DIRECTORY ${CMAKE_BINARY_DIR} DEPENDS makeicon ${ICON_ROM} COMMENT "Taking the logo from the ROM" VERBATIM)
    target_sources(bikermice PRIVATE ${LOGO})
    set_source_files_properties(src/port/menu.c PROPERTIES COMPILE_DEFINITIONS LOGO)
  endif()
  if(WIN32)
    enable_language(RC)
    target_sources(bikermice PRIVATE src/port/bikermice.rc)
    string(REPLACE "." "," commas ${VERSION})
    set_source_files_properties(src/port/bikermice.rc PROPERTIES COMPILE_DEFINITIONS "VERSION_COMMAS=${commas};VERSION_DOTS=${VERSION}"
      OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/src/port/bikermice.manifest)
    set_target_properties(bikermice PROPERTIES WIN32_EXECUTABLE ON)
    if(LOGO)
      target_sources(bikermice PRIVATE ${ICON})
      set_property(SOURCE src/port/bikermice.rc APPEND PROPERTY COMPILE_DEFINITIONS "ICON_FILE=${ICON_FILE}")
      set_property(SOURCE src/port/bikermice.rc APPEND PROPERTY OBJECT_DEPENDS ${ICON})
    endif()
    if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC") # a window program that starts at main(), not WinMain()
      target_link_options(bikermice PRIVATE "LINKER:/entry:mainCRTStartup")
      target_sources(bikermice PRIVATE src/port/bikermice.manifest)
      set_property(SOURCE src/port/bikermice.rc APPEND PROPERTY COMPILE_DEFINITIONS MANIFEST_BY_LINKER)
    endif()
  endif()
endif()

enable_testing()
set(port_usa 47245)
set(port_eur 47246)
foreach(tag usa eur)
  string(TOUPPER ${tag} T)
  if(EXISTS "${ROM_${T}}")
    foreach(script attract race menus)
      add_test(NAME lockstep_${tag}_${script}
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/lockstep.py $<TARGET_FILE:headless> ${ROM_${T}} ${script})
    endforeach()
    add_test(NAME party_${tag} COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/party.py $<TARGET_FILE:headless> ${ROM_${T}})
    add_test(NAME views_${tag} COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/views.py $<TARGET_FILE:headless> ${ROM_${T}})
    add_test(NAME netplay_${tag} COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/netplay.py $<TARGET_FILE:nettest> ${ROM_${T}} ${port_${tag}})
  endif()
endforeach()
