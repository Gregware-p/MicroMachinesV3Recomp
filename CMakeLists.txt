cmake_minimum_required(VERSION 3.20)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp" CACHE PATH
    "Path to psxrecomp")
if(NOT EXISTS "${PSXRECOMP_ROOT}/runtime/runtime.cmake")
    message(FATAL_ERROR
        "PSXRecomp runtime is missing: ${PSXRECOMP_ROOT}/runtime/runtime.cmake\n"
        "This project expects the psxrecomp framework checkout at ${PSXRECOMP_ROOT}.\n"
        "Run: git submodule update --init --recursive\n"
        "If psxrecomp/ is not a submodule, set -DPSXRECOMP_ROOT=<path-to-psxrecomp>.")
endif()

project(Micro_Machines_V3 LANGUAGES C CXX)

# --- Opt-in product surfaces (OFF by default in the framework) -------------
# Scaffold prompts / flags fill these. Without recomp-ui, PSX_RECOMP_UI is OFF.
# The wizard (WIZARD_CMAKE_BLOCK / ENABLE_SETUP_WIZARD) is the first-run disc
# picker. generated/ is not committed (it is derived from the disc): the
# player's own disc is checked and the game C is generated on their machine.
# recomp-ui submodule present (PSX_RECOMP_UI defaults ON).
# Online play (recomp-net delay-sync and rollback), as in MicroManRecomp.
if(EXISTS "${PSXRECOMP_ROOT}/lib/recomp-net/CMakeLists.txt")
    set(PSX_NETPLAY ON CACHE BOOL
        "Link recomp-net delay-sync (opt-in; needs recomp-net)" FORCE)
endif()
set(PSX_SETUP_WIZARD ON CACHE BOOL
    "Advertise first-run setup wizard + Generate & rebuild in recomp-ui" FORCE)
# The launcher shows a progress view while mods prepare their content. Our only
# preparer, mmv3_hd_textures.cpp, uses no UI, GL or main-thread service.
set(PSX_LAUNCHER_MOD_COMMIT_WORKER_SAFE ON CACHE BOOL
    "Run mod preparation on the launcher's worker, with progress" FORCE)
include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")

# A program for players leaves out the engine's diagnostic histories: one of them reads the whole video memory back
# after every frame, and together they took up to 600 MB of memory in the Gran Turismo 2 project.
# Set after runtime.cmake, whose release mode wants every BIOS translated already, which a setup kit cannot have.
# For development: -DPSX_BUILD_MODE=quick.
if(NOT PSX_BUILD_MODE AND NOT PSX_DEBUG_TOOLS)
    set(PSX_BUILD_MODE release)
endif()

# This project's own mod catalog. The FRAMEWORK stages it -- together with its
# builtin psx.* packages -- into <exe-dir>/mods/bundled, and refuses to
# configure if a catalog exists here but is not declared. Shared Internal
# Resolution is included even with a builtin allowlist, enabled at 4x on fresh
# profiles, with 1x..32x choices; do not supply a title-local copy of that id.
# Never copy the catalog by hand: five titles did, and framework 4cc04be3's rename of the staged
# directory broke all five silently (bead beads-eio.3.101).
set(PSX_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded")
if(NOT IS_DIRECTORY "${PSX_PRELOADED_MODS}")
    set(PSX_PRELOADED_MODS "NONE")
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/tools/hfr/HighFrameRate.cmake")

# Micro Machines V3 takes 2 pads directly and up to 8 on two multitaps.
set(MMV3_MAX_PLAYERS 8 CACHE STRING
    "Players the runtime can host (2 = two pads, 5 = one multitap, 8 = two)")
if(MMV3_MAX_PLAYERS LESS 8)
    message(STATUS "MMV3_MAX_PLAYERS limits this build to ${MMV3_MAX_PLAYERS} players. "
                   "Reconfigure with -DMMV3_MAX_PLAYERS=8 for two multitaps.")
endif()
# Two programs from one project, one per disc: the European one (game.toml, build-release) and the American one
# (Micro_Machines_V3_USA.game.toml, build-usa). The setup of one builds only its own target: a program whose disc was not read is left out.
# A variable, not a literal path: the kit packager refuses a literal reference to a folder that is not in the zip.
set(_usa_generated "generated-usa")
file(GLOB _mmv3_read "${CMAKE_CURRENT_SOURCE_DIR}/generated/*_dispatch.c" "${CMAKE_CURRENT_SOURCE_DIR}/${_usa_generated}/*_dispatch.c")
set(MMV3_EUROPE ON)
set(MMV3_AMERICA ON)
if(PSXRECOMP_REQUIRE_GAME_C AND _mmv3_read)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/SLES_000.16_dispatch.c")
        set(MMV3_EUROPE OFF)
    endif()
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_usa_generated}/SLUS_005.59_dispatch.c")
        set(MMV3_AMERICA OFF)
    endif()
endif()

# HD texture pack made from the player's disc: mmv3.hd-textures, in both programs. It runs tools/assets/mmv3_hdpack.py with the
# Python that builds the game (found by tools/hfr/HighFrameRate.cmake).
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_hd_textures.cpp" PROPERTIES
    COMPILE_DEFINITIONS "MMV3_PYTHON=\"${Python3_EXECUTABLE}\";MMV3_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}\"")

# The American disc. It has the game mods of the European program: each plugin holds the American addresses under
# MMV3_AMERICAN_DISC, and the manifests are the European ones rewritten for SLUS-00559. Netplay is European only so far.
# Declared first on purpose: a build that holds both programs (the setup kit) stages their mods into one mods/ folder, one program
# after the other in the order declared, each wiping mods/bundled; the European one, which has the mods of this project, must be last.
if(MMV3_AMERICA)
# Its catalog: the European manifests that work on this disc, rewritten for its game id (one source of truth).
set(_usa_mods "${CMAKE_CURRENT_BINARY_DIR}/mods-usa")
foreach(_usa_package mmv3.hd-textures mmv3.widescreen mmv3.zoom mmv3.challenge mmv3.ladder mmv3.stages mmv3.cup)
    set(_usa_path "packages/${_usa_package}/1.0.0/manifest.toml")
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded/${_usa_path}" _usa_manifest)
    string(REPLACE "SLES-00016" "SLUS-00559" _usa_manifest "${_usa_manifest}")
    string(REPLACE "PAL, SLUS-00559" "NTSC, SLUS-00559" _usa_manifest "${_usa_manifest}")
    file(CONFIGURE OUTPUT "${_usa_mods}/${_usa_path}" CONTENT "${_usa_manifest}" @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded/${_usa_path}")
endforeach()
psxrecomp_add_game_runtime(psx-runtime-usa
    PRELOADED_MODS_DIR "${_usa_mods}"
    ENABLE_SETUP_WIZARD
    TCP_DEBUG_RELEASE
    WINDOW_TITLE "Micro Machines V3 (USA)"
    EXE_NAME "Micro_Machines_V3_USA"
    DEFAULT_GAME_CONFIG_PATH "Micro_Machines_V3_USA.game.toml"
    MAX_PLAYERS ${MMV3_MAX_PLAYERS}
    # HighFrameRate.cmake changes engine sources for every program, so both link its state; without the mod package it stays off.
    EXTRAS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_hfr.c"
    APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/psxrecomp.ico"
    GAME_OVERLAY_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/aot/overlays-usa.json"
    GAME_OVERLAY_STATIC_C "${CMAKE_CURRENT_SOURCE_DIR}/${_usa_generated}/overlays_static.c"
    GEN_MARKER "generated-usa/SLUS_005.59_dispatch.c"
    GEN_FULL_GLOB "generated-usa/SLUS_005.59_full_*.c"
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/codegen_setup_usa.c"
)
mmv3_hfr_attach_scheduler(psx-runtime-usa)
target_sources(psx-runtime-usa PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_widescreen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_zoom.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_challenge.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_stages.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_ladder.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_cup.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_shadows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_hd_textures.cpp")
target_compile_definitions(psx-runtime-usa PRIVATE MMV3_AMERICAN_DISC=1)
foreach(_PSX_RUNTIME_CONFIG Micro_Machines_V3_USA.game.toml game_options.toml)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}")
        add_custom_command(TARGET psx-runtime-usa POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}"
                "$<TARGET_FILE_DIR:psx-runtime-usa>/${_PSX_RUNTIME_CONFIG}"
            VERBATIM)
    endif()
endforeach()
endif() # MMV3_AMERICA

if(MMV3_EUROPE)
psxrecomp_add_game_runtime(psx-runtime
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    ENABLE_NETPLAY_IF_PRESENT
    NETPLAY_LOBBY_URL "ws://netplay.retcomm.net:8765"
    ENABLE_SETUP_WIZARD
    TCP_DEBUG_RELEASE       # opens no port by itself: only PSX_DEBUG_SERVER=1 or the TCP Debug Server mod, for the tests of a kit
    WINDOW_TITLE "Micro Machines V3"
    DEFAULT_GAME_CONFIG_PATH "game.toml"
    MAX_PLAYERS ${MMV3_MAX_PLAYERS}
    # Share the session plugin with the optional PGXP runtime clone.
    EXTRAS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_hfr.c"
    # LAUNCHER_BOXART "${CMAKE_CURRENT_SOURCE_DIR}/launcher_assets/img/boxart.tga"
    APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/psxrecomp.ico"
    # Game C written by psxrecomp_cli.py generate from the player's disc
    # (never committed).
    # AOT overlay shard from aot/overlays.json (static_output); psxrecomp_cli.py
    # generate writes it from the original disc. See docs/AOT_SHARDING.md.
    # Must stay before CODEGEN_SETUP_SOURCES (multi-value; would swallow it).
    GAME_OVERLAY_STATIC_C "${CMAKE_CURRENT_SOURCE_DIR}/generated/overlays_static.c"
    GEN_MARKER "generated/SLES_000.16_dispatch.c"
    GEN_FULL_GLOB "generated/SLES_000.16_full_*.c"
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/codegen_setup.c"
)

# Stage runtime configs next to the exe for direct build/ launches. Only copy
# files that exist — never fail POST_BUILD when game_options.toml is absent.
# Title-owned trusted plugins (statically linked; activated only through the
# packages in mods/preloaded). Own-view widescreen: mmv3.widescreen.
# Netplay host simulation catalog: mmv3_netplay.c (always linked).
# Up to 8 cars in single-player Challenge: mmv3.challenge (mmv3_challenge.c).
# Race camera zoom (Close / Normal / Far, Select in a race): mmv3.zoom (mmv3_zoom.c).
# Hidden stages (SECRET 1-3 Challenge groups after ROCK HARD): mmv3.stages (mmv3_stages.c).
# Golden Grommet cup (Challenge groups as points cups): mmv3.cup (mmv3_cup.c).
# Ladder core (race -> track and AI speed lookups, random race order): hidden mmv3.ladder (mmv3_ladder.c).
target_sources(psx-runtime PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_widescreen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_netplay.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_challenge.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_zoom.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_stages.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_ladder.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_cup.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_shadows.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mods/plugins/mmv3_hd_textures.cpp")
mmv3_hfr_attach_scheduler(psx-runtime)
if(TARGET psx-runtime-pgxp)
    mmv3_hfr_attach_scheduler(psx-runtime-pgxp)
endif()

foreach(_PSX_RUNTIME_CONFIG game.toml game_options.toml)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}")
        add_custom_command(TARGET psx-runtime POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}"
                "$<TARGET_FILE_DIR:psx-runtime>/${_PSX_RUNTIME_CONFIG}"
            COMMENT "Staging ${_PSX_RUNTIME_CONFIG}"
            VERBATIM)
    endif()
endforeach()
endif() # MMV3_EUROPE
