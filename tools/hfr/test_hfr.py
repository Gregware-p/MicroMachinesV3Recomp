"""Disc-free checks. Run with python -B tools/hfr/test_hfr.py."""

import hashlib
import json
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib
import unittest
from pathlib import Path

from prepare import (
    DISCS,
    GAME,
    HERE,
    HFR,
    LAYOUTS,
    PACKAGE,
    _segments,
    apply_edits,
    digest,
    embed_shaders,
    prepare,
    prepare_package,
)


class HighFrameRate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)

    def test_package(self):
        prepare_package(self.folder)
        manifest = tomllib.loads(
            (self.folder / "manifest.toml").read_text(encoding="utf-8")
        )
        self.assertEqual(
            manifest["target"], [{"game_id": "SLES-00016", "disc_sha256": disc} for disc in DISCS]
        )
        (feature,) = manifest["feature"]
        self.assertFalse(feature["default_enabled"])
        self.assertEqual(
            (feature["group"], feature["channel"]), ("Visual", "experimental")
        )
        self.assertEqual(
            manifest["plugin"], [{"feature": feature["id"], "id": manifest["id"]}]
        )
        options = {item["id"]: item for item in manifest["option"]}
        self.assertEqual(
            {key: item["default"] for key, item in options.items()},
            {"mode": "smooth", "scope": "both", "fps": "100"},
        )

        def choices(key):
            return [c["value"] for c in options[key]["choice"]]

        self.assertEqual(list(map(int, choices("fps"))), list(range(100, 1001, 50)))
        self.assertEqual(choices("scope"), ["both", "races", "menus"])
        self.assertEqual(choices("mode"), ["restaurant", "all", "smooth"])
        self.assertEqual(set(LAYOUTS), {"ENG", "FRA", "GER", "ITA", "SPA"})
        for mode in choices("mode"):
            expected = {
                offset: (digest(before), digest(after))
                for lang in LAYOUTS
                for i, (offset, before, after) in enumerate(_segments(lang))
                if i == 0 or mode != "restaurant"
            }
            active = [
                o
                for o in manifest["overlay"]
                if o.get("when", {}).get("mode", mode) == mode
            ]
            self.assertEqual(len(active), 5 if mode == "restaurant" else 35)
            end = 0
            for item in sorted(active, key=lambda o: o["offset"]):
                data = (self.folder / item["file"]).read_bytes()
                self.assertEqual(
                    (item["target"], item["feature"]), ("disc_user", feature["id"])
                )
                self.assertGreaterEqual(item["offset"], end)
                end = item["offset"] + len(data)
                self.assertEqual(item["sha256"], digest(data))
                self.assertEqual(
                    expected.pop(item["offset"]),
                    (item["expected_sha256"], item["sha256"]),
                )
            self.assertFalse(expected)

    def test_setup_profile_matches_package(self):
        """aot/hfr is what the setup compiles: it must be the package of today."""
        prepare_package(self.folder, ".words")
        committed = GAME / "aot/hfr"

        def read(folder):
            files = {p.name: p.read_bytes() for p in folder.iterdir()}
            files["manifest.toml"] = files["manifest.toml"].replace(b"\r\n", b"\n")
            return files

        self.assertEqual(read(committed), read(self.folder), "run tools/hfr/aot.py again")
        text = (committed / "manifest.toml").read_bytes().replace(b"\r\n", b"\n")
        for name in ("overlays.json", "overlays.full.json"):
            profile = json.loads((GAME / "aot" / name).read_text(encoding="utf-8"))
            self.assertEqual(profile["mod_packages"][0]["manifest_sha256"], hashlib.sha256(text).hexdigest())
            extents = [e for i in profile["images"] for e in i.get("extents", [])]
            self.assertEqual(len(extents), 2 * len(LAYOUTS))

    def test_unknown_framework_context(self):
        diff = "--- a/test\n+++ b/test\n@@ -1,1 +1,1 @@\n-before\n+after\n"
        self.assertEqual(apply_edits("before\n", diff, "test"), "after\n")
        for text in ("changed\n", "before\nbefore\n", ""):
            with self.assertRaises(ValueError):
                apply_edits(text, diff, "test")
        with self.assertRaises(ValueError):
            apply_edits("before\n", "", "test")

    def test_reject_damaged_edits(self):
        diff = "--- a/unit\n+++ b/unit\n@@ -1,2 +1,2 @@\n before\n-old\n+new\n"
        for invalid in (
            diff.replace("b/unit", "b/other"),
            diff.replace("+1,2", "+1,3"),
            diff.removesuffix("+new\n"),
        ):
            with self.subTest(diff=invalid), self.assertRaises(ValueError):
                apply_edits("before\nold\n", invalid, "unit")

    def test_no_source_overwrite_or_partial_update(self):
        runtime = self.folder / "src"
        runtime.mkdir()
        for name in ("main.cpp", "gte.cpp"):
            shutil.copyfile(GAME / "psxrecomp/runtime/src" / name, runtime / name)
        (runtime / "mod_runtime.cpp").write_text("unsupported pin", encoding="utf-8")
        before = (runtime / "main.cpp").read_bytes()
        with self.assertRaisesRegex(ValueError, "separate binary"):
            prepare(runtime, self.folder)
        self.assertEqual((runtime / "main.cpp").read_bytes(), before)
        build = self.folder / "separate"
        with self.assertRaisesRegex(ValueError, "mod_runtime.cpp"):
            prepare(runtime, build)
        self.assertFalse(build.exists())

    def test_audio_headroom_tracks_the_host_pacer(self):
        runtime = GAME / "psxrecomp/runtime/src"
        pacer = (runtime / "frame_pacing.c").read_text(encoding="utf-8")
        source = (runtime / "main.cpp").read_text(encoding="utf-8")
        patch = (HERE / "runtime/main.cpp.diff").read_text(encoding="utf-8")
        adapted = apply_edits(source, patch, "main.cpp")
        # This limit is private to the C file. Review the ring budget when
        # the pinned framework changes its catch-up policy.
        limit = re.search(r"(?m)^#define\s+FRAME_PACER_CATCHUP_MAX_PERIODS\s+(\d+)u?\b", pacer)
        budget = re.search(r"constexpr int catchup_fields = (\d+);", adapted)
        self.assertIsNotNone(limit)
        self.assertIsNotNone(budget)
        self.assertEqual(int(budget[1]), int(limit[1]))

    def test_shared_menu_renderer(self):
        runtime = GAME / "psxrecomp/runtime/src"
        prepare(runtime, self.folder)
        output = self.folder / "src/gpu_gl_renderer.c"
        renderer = output.read_text(encoding="utf-8")
        # Real and interpolated frames share the offset and the engine snapshot.
        for call in ("mmv3_title_offset(", "mmv3_map_draw(", "mmv3_snapshot(",
                     "mmv3_restore(", "mmv3_draw_map_rgb(1)", "mmv3_draw_map_rgb(2)"):
            with self.subTest(call=call):
                self.assertEqual(renderer.count(call), 1)
        self.assertIn("hd_source_rect(xs, ys, clut_x, clut_y, semi, title_dy,", renderer)
        self.assertIn("#ifdef HFR_CAPTURE", renderer)
        # The game's own drawing program is the framework's, text for text.
        def shader(source):
            text = source.split("static const char *TEX_FS =", 1)[1].split(";\n\n", 1)[0]
            return re.sub(r'    "\\n#ifdef HFR_CAPTURE\\n"\n.*?(?:    "\\n#else\\n"\n|    "\\n#endif\\n"\n)', "", text, flags=re.S).replace('    "\\n#endif\\n"\n', "")
        original = (GAME / "psxrecomp/runtime/src/gpu_gl_renderer.c").read_text(encoding="utf-8")
        self.assertEqual(shader(renderer), shader(original))
        self.assertLess(renderer.index("hd_flush_canvases();"),
                        renderer.index("tex_batch_draw_passes(nverts, semi);"))
        self.assertNotIn("hd_cache_canvas(", renderer)
        self.assertNotIn("backdrop.inc", renderer)
        self.assertNotIn("u_map_rgb555", renderer)

    def test_menu_shader_interface(self):
        validator = shutil.which("glslangValidator")
        if not validator:
            self.skipTest("glslangValidator is required for offline GLSL linking")
        # Link the exact shaders embedded by the build, including shared modes.
        shaders = {}
        for declaration in embed_shaders():
            name, code = declaration.split(" = ", 1)
            shaders[name.split()[-1]] = json.loads(code.rstrip().removesuffix(";"))
        for name in ("layers.vert", "menus.frag", "interpolate.frag", "vertices.vert", "volumes.frag"):
            (self.folder / name).write_text(shaders[Path(name).stem], encoding="utf-8")
        subprocess.run([validator, "-l", "layers.vert", "menus.frag"],
                       cwd=self.folder, check=True)
        subprocess.run([validator, "interpolate.frag"], cwd=self.folder, check=True)
        subprocess.run([validator, "-l", "vertices.vert", "volumes.frag"],
                       cwd=self.folder, check=True)

    def test_configure_twice(self):
        runtime = GAME / "psxrecomp/runtime/src"
        files = [runtime / path.stem for path in (HERE / "runtime").glob("*.diff")]
        original = [p.read_bytes() for p in files]
        catalog = prepare(runtime, self.folder)
        self.assertFalse((self.folder / "src/gpu.c").exists())
        facade = (self.folder / "src/gpu_render.c").read_text(encoding="utf-8")
        self.assertEqual(facade.count("mmv3_hfr_defer_upload("), 1)
        self.assertIn("mmv3_hfr_defer_upload(", facade.split("void gr_vram_upload_begin(")[1]
                      .split("void gr_vram_upload_commit(")[0])
        self.assertTrue((catalog / "packages" / PACKAGE / "manifest.toml").is_file())

        def outputs():
            return {
                p: (p.stat().st_mtime_ns, digest(p.read_bytes()))
                for p in self.folder.rglob("*")
                if p.is_file()
            }

        before = outputs()
        self.assertEqual(prepare(runtime, self.folder), catalog)
        self.assertEqual(outputs(), before)
        self.assertEqual([p.read_bytes() for p in files], original)

    def test_scheduler_variants(self):
        # The framework may select the block-audio wrapper after collecting
        # the common sources. Both selections must use the guarded scheduler.
        if not shutil.which("cmake"):
            self.skipTest("CMake is required to check the runtime targets")
        project = self.folder / "CMakeLists.txt"
        project.write_text(
            """
cmake_minimum_required(VERSION 3.20)
project(CheckScheduler LANGUAGES NONE)
set(PSXRECOMP_ROOT "${GAME}/psxrecomp")
set(CMAKE_CURRENT_SOURCE_DIR "${GAME}")
foreach(unit main.cpp mod_runtime.cpp gte.cpp gpu_gl_renderer.c gpu.c gpu_render.c render_thread.c)
    list(APPEND PSXRECOMP_RUNTIME_SOURCES "${PSXRECOMP_ROOT}/runtime/src/${unit}")
endforeach()
include("${GAME}/tools/hfr/HighFrameRate.cmake")
if(NOT "${PSXRECOMP_ROOT}/runtime/src/gpu.c" IN_LIST PSXRECOMP_RUNTIME_SOURCES OR
   NOT "${CMAKE_CURRENT_BINARY_DIR}/mmv3-hfr/src/gpu_render.c" IN_LIST PSXRECOMP_RUNTIME_SOURCES)
    message(FATAL_ERROR "Keep the framework GPU decoder and adapt only the rendering facade")
endif()
foreach(unit interrupts.c interrupts_block_audio.c)
    add_custom_target(${unit} SOURCES "${PSXRECOMP_ROOT}/runtime/src/${unit}")
    mmv3_hfr_attach_scheduler(${unit})
    get_target_property(selected ${unit} SOURCES)
    if(NOT selected STREQUAL "${CMAKE_CURRENT_BINARY_DIR}/mmv3-hfr/src/${unit}")
        message(FATAL_ERROR "Incorrect interrupt scheduler for ${unit}")
    endif()
endforeach()
""",
            encoding="utf-8",
        )
        build = self.folder / "build"
        subprocess.run(
            [
                "cmake",
                "-S",
                self.folder,
                "-B",
                build,
                *(["-G", "Ninja"] if shutil.which("ninja") else []),
                f"-DGAME={GAME.as_posix()}",
                f"-DPython3_EXECUTABLE={sys.executable}",
            ],
            check=True,
        )
        generated = build / "mmv3-hfr/src"
        wrapper = (generated / "interrupts_block_audio.c").read_text(encoding="utf-8")
        self.assertIn('#include "interrupts.c"', wrapper)
        self.assertTrue((generated / "interrupts.c").is_file())

    def test_sprite_sampling(self):
        cc = shutil.which("clang") or shutil.which("cc")
        if not cc:
            self.skipTest("A C11 compiler is required")
        exe = self.folder / "sampling.exe"
        subprocess.run(
            [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", HFR,
             HERE / "test_sampling.c", "-o", exe, *([] if sys.platform == "win32" else ["-lm"])],
            check=True,
            cwd=self.folder,
        )
        subprocess.run([exe], cwd=self.folder, check=True)

    def test_osd_slots(self):
        cc = shutil.which("clang") or shutil.which("cc")
        if not cc:
            self.skipTest("A C11 compiler is required")
        for count in (4, 5):
            with self.subTest(panels=count):
                exe = self.folder / f"osd-{count}.exe"
                subprocess.run(
                    [
                        cc,
                        "-std=c11",
                        "-Wall",
                        "-Wextra",
                        "-Werror",
                        f"-DTEST_OVERLAY_COUNT={count}",
                        "-I",
                        HFR,
                        HERE / "test_osd.c",
                        "-o",
                        exe,
                    ],
                    check=True,
                    cwd=self.folder,
                )
                subprocess.run([exe], cwd=self.folder, check=True)

    def test_presentation_timer_progress(self):
        cc = shutil.which("clang") or shutil.which("cc")
        if not cc:
            self.skipTest("A C11 compiler is required")
        (self.folder / "psx_video_timing.h").write_text(
            "#define PSX_BOARD_CPU_HZ 33868800u\n#define PSX_VBLANK_CYCLES_PAL 680823u\n",
            encoding="utf-8",
        )
        exe = self.folder / "pacing.exe"
        subprocess.run(
            [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", self.folder, "-I", HFR,
             HERE / "test_pacing.c", "-o", exe],
            check=True,
            cwd=self.folder,
        )
        subprocess.run([exe], cwd=self.folder, check=True)

    def test_activation_and_clock(self):
        tmp_path = self.folder
        cc = shutil.which("clang") or shutil.which("cc")
        if not cc:
            self.skipTest("A C11 compiler is required")
        (tmp_path / "psx_video_timing.h").write_text(
            "#define PSX_BOARD_CPU_HZ 33868800u\n#define PSX_VBLANK_CYCLES_PAL 680823u\n",
            encoding="utf-8",
        )
        (tmp_path / "mod_plugins.h").write_text(
            """
    #include <stdint.h>
    #define PSX_MOD_CONSTRUCTOR(name) void name(void)
    int psx_mod_register_activation_plugin(const char*,void (*)(void));
    int psx_mod_current_option_value(const char*,char*,uint32_t);
    """,
            encoding="utf8",
        )
        (tmp_path / "psx_cycles.h").write_text(
            """
    extern int g_psx_gcs_batch;
    void psx_guest_cycle_scale_set(uint32_t);
    uint32_t psx_guest_cycle_scale_config(void);
    int psx_guest_cycle_scale_ram_gate_add(uint32_t,uint32_t,uint32_t,uint32_t);
    void psx_guest_cycle_scale_ram_gate_clear(void);
    """,
            encoding="utf8",
        )
        exe = tmp_path / "hfr.exe"
        subprocess.run(
            [
                cc,
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-I",
                tmp_path,
                "-I",
                HFR,
                HFR.parent / "mmv3_hfr.c",
                HERE / "test_plugin.c",
                "-o",
                exe,
            ],
            check=True,
            cwd=tmp_path,
        )
        subprocess.run([exe], cwd=tmp_path, check=True)


if __name__ == "__main__":
    unittest.main()
