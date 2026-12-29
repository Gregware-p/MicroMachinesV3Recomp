/* Title config for psxrecomp/host/psxrecomp_codegen_host.
 * Wired only when the build opts into -DPSX_SETUP_WIZARD=ON. */

#include "codegen_setup.h"

#include "psxrecomp_codegen_host.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

/* Two programs, one per disc (CMakeLists.txt): codegen_setup_usa.c sets MMV3_AMERICAN_DISC and includes this file. */
#if defined(MMV3_AMERICAN_DISC)
#define MMV3_BUILD_DIR "build-usa"
#else
#define MMV3_BUILD_DIR "build-release"
#endif
static const PsxrecompCodegenHostConfig kCodegenConfig = {
#if defined(MMV3_AMERICAN_DISC)
    .display_name = "Micro Machines V3 (USA)",
    .project_root_env = "MICRO_MACHINES_V3_PROJECT_ROOT",
    .build_dir_env = "MICRO_MACHINES_V3_USA_BUILD_DIR",
    .force_setup_env = "MICRO_MACHINES_V3_FORCE_SETUP",
    .seed_cfg_relpath = "Micro_Machines_V3_USA.game.toml",
    .game_toml_relpath = "Micro_Machines_V3_USA.game.toml",
    .gen_marker_relpath = "generated-usa/SLUS_005.59_dispatch.c",
    .build_dir_name = MMV3_BUILD_DIR,
    .cmake_target = "psx-runtime-usa",
    .exe_basename = "Micro_Machines_V3_USA",
#else
    .display_name = "Micro Machines V3",
    .project_root_env = "MICRO_MACHINES_V3_PROJECT_ROOT",
    .build_dir_env = "MICRO_MACHINES_V3_BUILD_DIR",
    .force_setup_env = "MICRO_MACHINES_V3_FORCE_SETUP",
    .seed_cfg_relpath = "game.toml",
    .game_toml_relpath = "game.toml",
    .gen_marker_relpath = "generated/SLES_000.16_dispatch.c",
    .build_dir_name = MMV3_BUILD_DIR,
    .cmake_target = "psx-runtime",
    .exe_basename = "Micro_Machines_V3",
#endif
    .psxrecomp_cli_relpath = "psxrecomp/psxrecomp_cli.py",
    .prepare_note =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C, then cmake --build. The product lives under "
        MMV3_BUILD_DIR "/; reopening this setup exe forwards there.",
    .prepare_note_windows =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C, then quits and rebuilds via a helper. Afterward, "
        "this setup exe forwards to " MMV3_BUILD_DIR "/ (bios, mods, settings).",
    .prepare_note_no_cmake =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C. Rebuild into " MMV3_BUILD_DIR "/, then relaunch this "
        "setup exe (it forwards to the product build).",
};

/* --- A new version unpacked over an older folder ------------------------------------------------------------------------------------
 * The setup exe forwards to build-release/ as soon as generated code is there, whatever version built it: the player keeps the old game
 * and nothing says so. The build writes its version to <build dir>/psx_game_version.txt. When that differs from the folder's VERSION, or
 * the game program is older than that file (an update whose build stopped half way), the force-setup variable is set, so the setup window
 * opens and asks for Generate & rebuild. Saves and mods are not touched. Nothing below belongs to one game: the names come from the
 * config. To be proposed to the engine's host; until then, copy it as it is. */
static char s_update_note[200];

#if !defined(PSX_HAS_GAME_DISPATCH)
static int self_folder(char* out, size_t cap) {
    char* cut;
#if defined(_WIN32)
    DWORD n = GetModuleFileNameA(NULL, out, (DWORD)cap);
    if (n == 0 || n >= cap) return 0;
#elif defined(__APPLE__)
    uint32_t n = (uint32_t)cap;
    if (_NSGetExecutablePath(out, &n) != 0) return 0;
#else
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0) return 0;
    out[n] = '\0';
#endif
    cut = strrchr(out, '/');
#if defined(_WIN32)
    if (strrchr(out, '\\') > cut) cut = strrchr(out, '\\');
#endif
    if (!cut) return 0;
    *cut = '\0';
    return 1;
}

static int first_word(const char* path, char* out) {   /* out holds 32 bytes */
    FILE* f = fopen(path, "r");
    int ok;
    if (!f) return 0;
    ok = fscanf(f, "%31s", out) == 1;
    fclose(f);
    return ok;
}

/* Ninja compares file dates. The files of a zip keep the date of the kit, so a game installed after the new kit was made has objects newer
 * than the new sources: nothing is compiled, the build says success and the old engine goes on under the new version's name. Without its
 * two state files Ninja compiles everything again. No object, no save and no program is deleted: the old game still starts. */
static void compile_all_again(const char* build_dir) {
    static const char* const names[] = { ".ninja_log", ".ninja_deps" };
    char path[1400];
    size_t i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        snprintf(path, sizeof(path), "%s/%s", build_dir, names[i]);
        remove(path);
    }
}

static void force_setup_if_outdated(const PsxrecompCodegenHostConfig* cfg) {
    char root[1100], build[1200], path[1400], want[32], have[32];
    struct stat exe, stamp;
    const char* env = getenv(cfg->project_root_env);
    if (env && env[0]) snprintf(root, sizeof(root), "%s", env);
    else if (!self_folder(root, sizeof(root))) return;
    snprintf(path, sizeof(path), "%s/VERSION", root);
    if (!first_word(path, want)) return;               /* never keep a player out over an unreadable VERSION */
    env = getenv(cfg->build_dir_env);
    if (env && env[0]) snprintf(build, sizeof(build), "%s", env);
    else snprintf(build, sizeof(build), "%s/%s", root, cfg->build_dir_name);
#if defined(_WIN32)
    snprintf(path, sizeof(path), "%s/%s.exe", build, cfg->exe_basename);
#else
    snprintf(path, sizeof(path), "%s/%s", build, cfg->exe_basename);
#endif
    if (stat(path, &exe) != 0) return;                 /* nothing built yet: the usual first setup */
    snprintf(path, sizeof(path), "%s/psx_game_version.txt", build);
    if (!first_word(path, have)) have[0] = '\0';
    if (strcmp(have, want) == 0 && (stat(path, &stamp) != 0 || difftime(stamp.st_mtime, exe.st_mtime) < 300.0))
        return;
    if (strcmp(have, want) != 0) {                     /* not when an update stopped half way: that build goes on where it was */
        compile_all_again(build);
        snprintf(path, sizeof(path), "%s/psxrecomp/recompiler/build", root);
        compile_all_again(path);
    }
    if (have[0] && strcmp(have, want) != 0)
        snprintf(s_update_note, sizeof(s_update_note),
                 "This folder holds version %s. Click Generate & rebuild to update to %s; your saves and mods stay.", have, want);
    else
        snprintf(s_update_note, sizeof(s_update_note),
                 "The game in this folder is not version %s yet. Click Generate & rebuild to update; your saves and mods stay.", want);
    fprintf(stderr, "codegen_setup: %s\n", s_update_note);
#if defined(_WIN32)
    _putenv_s(cfg->force_setup_env, "update");
#else
    setenv(cfg->force_setup_env, "update", 1);
#endif
}

#if defined(MMV3_AMERICAN_DISC)
/* The engine takes the first build folder that exists, and build-release/ is one it tries: a folder that already holds the European
 * game would get the American one built into it, where it reads the European disc path and will not start. Name our own folder before
 * the engine looks. A variable the player has set stays. */
static void keep_own_build_folder(const PsxrecompCodegenHostConfig* cfg) {
    char root[1100], build[1200];
    const char* env = getenv(cfg->build_dir_env);
    if (env && env[0]) return;
    env = getenv(cfg->project_root_env);
    if (env && env[0]) snprintf(root, sizeof(root), "%s", env);
    else if (!self_folder(root, sizeof(root))) return;
    snprintf(build, sizeof(build), "%s/%s", root, cfg->build_dir_name);
#if defined(_WIN32)
    _putenv_s(cfg->build_dir_env, build);
#else
    setenv(cfg->build_dir_env, build, 1);
#endif
}
#endif
#endif

void psx_game_codegen_setup_apply(RecompLauncherCGameInfo* gi) {
    psxrecomp_codegen_host_apply(gi, &kCodegenConfig);
    if (s_update_note[0]) gi->prepare_disc_note = s_update_note;
}

void psx_game_codegen_relaunch_or_exit(const char* disc_path) {
    psxrecomp_codegen_host_relaunch_or_exit(disc_path);
}

void psx_game_codegen_forward_if_built(int argc, char** argv) {
#if defined(PSX_HAS_GAME_DISPATCH)
    /* The game the setup has just built and started inherits the variable set above: it must not open the setup again. */
    const char* force = getenv(kCodegenConfig.force_setup_env);
    if (force && strcmp(force, "update") == 0) {
#if defined(_WIN32)
        _putenv_s(kCodegenConfig.force_setup_env, "");
#else
        unsetenv(kCodegenConfig.force_setup_env);
#endif
    }
#else
#if defined(MMV3_AMERICAN_DISC)
    keep_own_build_folder(&kCodegenConfig);
#endif
    force_setup_if_outdated(&kCodegenConfig);
#endif
    psxrecomp_codegen_host_forward_if_built(&kCodegenConfig, argc, argv);
}

