/* HD Textures (from your disc): before the game starts, make the texture pack
 * with tools/assets/mmv3_hdpack.py from the disc the player selected, then load
 * it. A pack chosen in psx.enhancement.hd-textures comes before this one. The launcher shows the progress and a
 * Cancel button; a pack that is up to date costs one small file read.
 *
 * The step runs on the launcher's worker thread: SDL's process and IOStream
 * calls used here are documented as safe from any thread. */
#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "mod_packages.h"
#include "mod_plugins.h"
#include "psx_path_utf8.h"

namespace fs = std::filesystem;
using namespace PSXRecompV4;

namespace {

constexpr const char* kTool = "mmv3_hdpack.py";
constexpr int kToolVersion = 8; /* VERSION in mmv3_hdpack.py */

struct Pack {
    bool present = false, ours = false, ai_failed = false;
    int version = 0, passes = 0;
    std::string gpu; /* the card chosen for pass 2, or "auto" */
};

Pack read_pack(const fs::path& dir) {
    Pack pack;
    std::error_code ec;
    const fs::path images = dir / "mmv3-texture-replacements";
    pack.present = fs::is_directory(images, ec) && !fs::is_empty(images, ec);
    std::ifstream file(dir / "Hashes.ini");
    std::string line;
    while (std::getline(file, line) && !line.empty() && line[0] == ';') {
        if (line.find("made by mmv3_hdpack.py") != std::string::npos) pack.ours = true;
        const size_t version = line.find("version="), passes = line.find("passes=");
        if (version != std::string::npos) pack.version = std::atoi(line.c_str() + version + 8);
        if (passes != std::string::npos) pack.passes = std::atoi(line.c_str() + passes + 7);
        if (line.find("ai=failed") != std::string::npos) pack.ai_failed = true;
        const size_t gpu = line.find("gpu=");
        if (gpu != std::string::npos) pack.gpu = line.substr(gpu + 4, line.find_first_of(" \r", gpu) - gpu - 4);
    }
    return pack;
}

/* The pack has its own folder: two packs in one folder stop each other from
 * loading. Up to 0.11.1 it was in SLES-00016, the folder of the player's packs.
 * Kept for activate(), which gets no context. */
fs::path pack_dir;
const fs::path& set_pack_dir(const ModPrepareContext& context) {
    /* <game id>-dualpass: the manifest of each program names one game. */
    return pack_dir = context.application_dir / "mods" / "texture-packs" /
                      (context.package.targets.front().game_id + "-dualpass");
}

/* The graphics card chosen for pass 2: each choice is a hidden input (see the manifest). */
std::string wanted_gpu(const ModPrepareContext& context) {
    for (const char* n : {"0", "1", "2", "3"})
        if (context.inputs.count(std::string("gpu") + n)) return n;
    return "auto";
}

/* 0.10.0 packs have no version line: they are made again once. */
bool up_to_date(const Pack& pack, bool want_ai, const std::string& gpu) {
    if (!pack.present) return false;
    if (!pack.ours) return true; /* the player's own pack: never touched */
    if (pack.version != kToolVersion) return false;
    if (!want_ai) return true;
    if (pack.gpu == gpu) return pack.passes == 2 || pack.ai_failed;
    return pack.passes == 2 && gpu == "auto"; /* another card was chosen: make it again there */
}

fs::path find_tool(const fs::path& app) {
    std::error_code ec;
    for (const fs::path& dir : {app / ".." / "tools" / "assets", app / "tools" / "assets",
                                fs::u8path(MMV3_SOURCE_DIR) / "tools" / "assets"})
        if (fs::is_regular_file(dir / kTool, ec)) return dir / kTool;
    return {};
}

SDL_Process* start(const std::vector<std::string>& args) {
    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());
    argv.push_back(nullptr);
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
    /* No console window. Elsewhere this flag would lose the exit code. */
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    SDL_Process* process = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    return process;
}

/* The Python that built the game, then the usual names. */
SDL_Process* start_tool(std::vector<std::string> args) {
    std::vector<std::string> pythons;
    if (const char* env = std::getenv("RETCOMM_PYTHON")) pythons.push_back(env);
    pythons.insert(pythons.end(), {MMV3_PYTHON, "python3", "python"});
    for (const std::string& python : pythons) {
        args[0] = python;
        if (SDL_Process* process = start(args)) return process;
    }
    return nullptr;
}

/* Closing the tool's stdin asks it to stop: it ends its own helpers and removes
 * its unfinished files. Kill it only if it does not answer. */
void stop(SDL_Process* process) {
    if (SDL_IOStream* in = SDL_GetProcessInput(process)) SDL_CloseIO(in);
    for (int i = 0; i < 50; ++i) {
        if (SDL_WaitProcess(process, false, nullptr)) return;
        SDL_Delay(100);
    }
    SDL_KillProcess(process, true);
    SDL_WaitProcess(process, true, nullptr);
}

bool run_tool(SDL_Process* process, const ModPrepareProgress& progress, std::string& reason) {
    SDL_IOStream* out = SDL_GetProcessOutput(process);
    float fraction = -1.0f;
    std::string text = "Starting", line, last;
    for (;;) {
        char buffer[512];
        const size_t size = out ? SDL_ReadIO(out, buffer, sizeof buffer) : 0;
        for (size_t i = 0; i < size; ++i) {
            if (buffer[i] != '\n') { line += buffer[i]; continue; }
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t space = line.find(' ');
            if (line[0] == '@' && space != std::string::npos) {
                fraction = (float)std::atof(line.c_str() + 1);
                text = line.substr(space + 1);
            } else if (!line.empty()) {
                last = line;
                std::fprintf(stderr, "mmv3_hdpack: %s\n", line.c_str());
            }
            line.clear();
        }
        if (!progress(fraction, text)) {
            stop(process);
            reason = "Canceled. Press Play to try again, or turn HD Textures off.";
            return false;
        }
        if (size) continue;
        if (SDL_GetIOStatus(out) != SDL_IO_STATUS_NOT_READY && SDL_WaitProcess(process, false, nullptr)) {
            /* The tool's last step; SDL gives no exit code for a background process. */
            if (fraction >= 1.0f) return true;
            reason = "The HD pack could not be made: " + (last.empty() ? "the tool stopped" : last) +
                     "\nTurn HD Textures off to play without it.";
            return false;
        }
        SDL_Delay(50);
    }
}

bool prepare(const ModPrepareContext& context, std::map<std::string, fs::path>&, std::string& reason) {
    const fs::path pack = set_pack_dir(context);
    /* The hidden "ai" input exists only while the option is on (see the manifest). */
    const bool want_ai = context.inputs.count("ai") != 0;
    const std::string gpu = wanted_gpu(context);
    if (up_to_date(read_pack(pack), want_ai, gpu)) return true;
    if (!context.progress) { /* netplay, or no launcher: never hold the start without a progress view */
        std::fprintf(stderr, "mmv3.hd-textures: the pack is not ready; start once from the launcher to make it\n");
        return true;
    }
    const fs::path tool = find_tool(context.application_dir);
    if (tool.empty()) {
        reason = "tools/assets/mmv3_hdpack.py is missing. Turn HD Textures off to play without it.";
        return false;
    }
    std::vector<std::string> args = {"", "-I", "-B", psx_path::utf8(tool), psx_path::utf8(context.disc_path),
                                     "--out", psx_path::utf8(pack), "--launcher"};
    /* Up to 0.11.1 the European pack was in the player's own folder. */
    if (context.package.targets.front().game_id == "SLES-00016")
        args.insert(args.end(), {"--moved-from", psx_path::utf8(pack.parent_path() / "SLES-00016")});
    if (want_ai) args.insert(args.end(), {"--ai", "--ai-cache", psx_path::utf8(context.cache_root / "mmv3-hd")});
    if (want_ai && gpu != "auto") args.insert(args.end(), {"--gpu", gpu});
    SDL_Process* process = start_tool(std::move(args));
    if (!process) {
        reason = "Python 3 was not found. Install it, or turn HD Textures off to play without it.";
        return false;
    }
    const bool ok = run_tool(process, context.progress, reason);
    SDL_DestroyProcess(process);
    return ok;
}

bool cached(const ModPrepareContext& context, std::map<std::string, fs::path>&, std::string& reason) {
    if (up_to_date(read_pack(set_pack_dir(context)), context.inputs.count("ai") != 0, wanted_gpu(context))) return true;
    reason = "the HD pack is not ready";
    return false;
}

void activate() {
    if (!pack_dir.empty() && read_pack(pack_dir).present)
        psx_mod_set_hd_texture_fallback(psx_path::utf8(pack_dir).c_str());
}

const bool registered = mod_register_media_preparer("mmv3.hd-textures", prepare, cached) &&
                        psx_mod_register_activation_plugin("mmv3.hd-textures", activate);

} // namespace
