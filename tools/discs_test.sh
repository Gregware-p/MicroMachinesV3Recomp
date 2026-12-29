#!/bin/bash
# discs_test.sh: does a player get a working game from each disc file? Run before every release (docs/discs-tested.md).
#
#   tools/discs_test.sh <kit.zip> <empty work folder> <label>:<program>:<tests>:<disc file> ...
#
# program: eu (Micro_Machines_V3) or us (Micro_Machines_V3_USA).  tests: letters, any of
#   p  the player's path: unzip into a new folder, Generate & rebuild by the button, Play, title, one race, quit, start again
#   h  then the HD Textures switch, Play again (the launcher makes the pack)
#   g  then Generate & rebuild a second time in the same folder (the folder is told it holds an older version)
#   b  then the American program is set up in the same folder (US_DISC=<its disc>): the two set-ups do not stop each other
#   m  then every mod the program has at once (the American one has no High Frame Rate)
#   u  then an update: NEWKIT=<zip> is unzipped over the folder, Generate & rebuild, Play, HD Textures; memory cards,
#      settings, HD pack and a save state made before are still there
#   x  a mistake: the file is the wrong one (a .bin instead of the .cue, the disc of the other region); what does it say?
# A kit is set up with the launcher's own buttons; the disc is named in disc.cfg, which is what Browse Disc writes.
# Screenshots and logs are in <work folder>/<label>/; each built game (<work folder>-kits/, 1.6 GB) is removed once its file is done (KEEP=1 keeps them). Lines starting RESULT| are the table. Needs a display session.
# DBG_PORT (default 4370) is the debug server port. Nothing is sent to it until the game started here says it listens on it:
# another program on that port would get the button presses, the save state load and the quit.
export SDL_AUDIO_DRIVER=dummy SDL_AUDIODRIVER=dummy LNG_FORCE_USABLE_BOUNDS=1920x1080   # a turned screen gives a smaller window and the clicks miss
ZIP=$1; OUT=$2; shift 2; PORT=${DBG_PORT:-4370}
[ -f "$ZIP" ] && [ $# -gt 0 ] || { sed -n 2,14p "$0"; exit 2; }
mkdir -p "$OUT" || exit 2; OUT=$(cd "$OUT" && pwd)
echo "kit $(basename "$ZIP") sha256 $(shasum -a 256 "$ZIP" | cut -c1-16), $(sysctl -n hw.model 2>/dev/null) $(sysctl -n machdep.cpu.brand_string 2>/dev/null)"

OWN=
dbg() { [ -n "$OWN" ] || return 1; python3 -I - "$PORT" "$@" 2>/dev/null <<'P'
import json, socket, sys
kw = {'cmd': sys.argv[2]}
for a in sys.argv[3:]:
    k, v = a.split('=', 1)
    try: v = int(v, 0)
    except ValueError: pass
    kw[k] = v
s = socket.create_connection(('127.0.0.1', int(sys.argv[1])), timeout=30); s.sendall((json.dumps(kw) + '\n').encode()); b = b''
while not b.endswith(b'\n'):
    c = s.recv(1 << 20)
    if not c: break
    b += c
print(b.decode(errors='replace').strip())
P
}
frame() { dbg frame | sed -n 's/.*"frame": *\([0-9]*\).*/\1/p'; }
press() { dbg set_input buttons=0x$1 >/dev/null; sleep 0.3; dbg clear_input >/dev/null; }
wait_frames() { local f0=$(frame) f i; [ -n "$f0" ] || return 1; for i in $(seq 1 600); do f=$(frame); [ -n "$f" ] || return 1; [ "$f" -ge $((f0 + $1)) ] && return 0; sleep .3; done; return 1; }
upto() { local f i; for i in $(seq 1 300); do f=$(frame); [ "${f:-0}" -ge $1 ] && return 0; sleep 1; done; return 1; }
result() { echo "RESULT|$LABEL|$1|$2|$3"; }
stop() { dbg quit >/dev/null; sleep 4; pkill -f "$A/" 2>/dev/null; [ -n "$P" ] && kill $P 2>/dev/null; P=; OWN=; sleep 2; }
# 0: the game started here has the port. 1: it has not (taken by another program, or no start in two minutes)
ours() { local i; OWN=; for i in $(seq 1 120); do
    grep -q "debug server LISTENING on 127.0.0.1:$PORT\$" "$1" 2>/dev/null && { OWN=1; return 0; }
    grep -q "debug server bind($PORT) FAILED" "$1" 2>/dev/null && break
    sleep 1; done; echo "debug port $PORT is not this game's: nothing is sent to it"; return 1; }

# the Generate & rebuild button. 0: built. 1: refused or failed (see setup-*.png)
setup() {
  cd "$A"; printf '%s\n' "$DISC" > disc.cfg; local t0=$(date +%s) i y=796 pre= bounds=1920x1080
  # once a program has run, rom.cfg and settings.toml also keep its disc, which the other program refuses: Browse Disc rewrites them, so do the same
  find . -maxdepth 2 \( -name rom.cfg -o -name disc.cfg \) | while read -r f; do printf '%s\n' "$DISC" > "$f"; done
  find . -name settings.toml -exec sed -i '' "/^\[disc\]/,/^\[/ s|^path *=.*|path = \"$DISC\"|" {} +
  # the warning about a .bin pushes the button down. After a set-up the launcher shows the .cue beside it instead, so no warning on an update then
  # A lone .bin (no .cue beside it) has two warnings: the button is below the fold, a player scrolls; the script has no scroll, so the window is made tall
  case $DISC in *.bin) if [ ! -f "${DISC%.bin}.cue" ]; then y=1015 pre="size:1100x1300;wait:120;" bounds=1920x1600; [ -z "$UPD" ] || y=965; elif [ -z "$UPD" ]; then y=834; fi ;; esac
  # since 0.13.0 the long note goes away once a disc is accepted: every button is higher, a lone .bin's too (no scroll)
  case $(cat VERSION 2>/dev/null) in 0.1[0-2].*|0.[0-9].*) ;; *)
    pre= bounds=1920x1080 y=701
    case $DISC in *.bin) if [ -f "${DISC%.bin}.cue" ]; then y=723; else y=743; fi ;; esac
    [ -z "$UPD" ] || y=696 ;;
  esac
  LNG_FORCE_USABLE_BOUNDS=$bounds LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:90;${pre}shot:$D/setup-1.png;click:374,$y;wait:600;shot:$D/setup-2.png;wait:3600;shot:$D/setup-3.png;wait:200000;quit" ./$X > "$D/setup.log" 2>&1 & P=$!
  for i in $(seq 1 400); do
    sleep 4
    grep -q 'codegen: relaunching' "$D/setup.log" && break
    kill -0 $P 2>/dev/null || break
    # nothing of this folder is running any more, and the pictures of the screen are taken: it stopped
    [ $i -ge 25 ] && [ -f "$D/setup-3.png" ] && ! pgrep -P $P >/dev/null && break
  done
  SECS=$(( $(date +%s) - t0 )); sleep 20; kill $P 2>/dev/null; P=; sleep 2; pkill -f "$A/" 2>/dev/null; cd "$OUT"
  [ -x "$A/$B/$X" ]
}
# open the program again and press Play, as a player does. 0: the game runs
play() { # play <tag>
  cd "$A"
  PSX_DEBUG_SERVER=1 LNG_TEST_HIDDEN=1 LNG_SCRIPT="wait:60;click:480,770;wait:40;play;wait:900;shot:$D/$1-launcher.png;wait:200000;quit" ./$X --debug-port $PORT > "$D/$1.log" 2>&1 & P=$!
  cd "$OUT"; ours "$D/$1.log" && upto 900
}
# code the set-up did not compile ahead, met so far: "unknown/segment" (0/0 is right)
misses() { dbg dispatch_stats | python3 -I -c 'import sys,json;d=json.load(sys.stdin);print("%s/%s" % (d["miss_total"], d["segment_miss_total"]))' 2>/dev/null; }
# title, then Cross and Start in turn until a race is on; a screenshot every fourth press
race() { # race <tag>
  upto 2600 || return 1; dbg present_shot path="$D/$1-title.png" >/dev/null
  press BFFF; wait_frames 1200 || return 1
  local i; for i in $(seq 1 24); do [ $((i % 2)) = 1 ] && press BFFF || press FFF7; wait_frames 300 || return 1
    [ $((i % 4)) = 0 ] && dbg present_shot path="$D/$1-walk-$(printf %02d $i).png" >/dev/null; done
  dbg present_shot path="$D/$1-race.png" >/dev/null; sleep 1
}
mods() { # mods <ids...>: write the switches of the built game
  mkdir -p "$A/$B/mods"; { printf 'format_version = 2\n'; for m in "$@"; do [ $PROG = us ] && [ $m = hfr ] && continue
    case $m in hd) p=mmv3.hd-textures; f=hd-textures; v='{ ai = false }' ;; wide) p=mmv3.widescreen; f=widescreen; v= ;; zoom) p=mmv3.zoom; f=zoom; v='{ start = "far" }' ;;
      cars) p=mmv3.challenge; f=cars; v='{ cars = "8" }' ;; ladder) p=mmv3.ladder; f=core; v= ;; stages) p=mmv3.stages; f=stages; v= ;; cup) p=mmv3.cup; f=cup; v='{ order = "original", tracks = "group" }' ;; hfr) p=mmv3.high-frame-rate; f=high-frame-rate; v= ;; esac
    printf '\n[[package]]\nid = "%s"\nversion = "1.0.0"\nenabled = true\n\n[[feature]]\npackage_id = "%s"\nid = "%s"\nenabled = true\n' $p $p $f; [ -n "$v" ] && printf 'values = %s\n' "$v"; done; } > "$A/$B/mods/state.toml"
}
errors() { grep -ihE "error|refus|fail|disabled|UNDECLARED|assert|segm" "$@" 2>/dev/null | grep -viE "0 error|no error|errors=0" | sort | uniq -c | head -8 | cut -c1-200; }

for spec in "$@"; do
  IFS=: read -r LABEL PROG TESTS DISC <<< "$spec"
  D=$OUT/$LABEL; A=$OUT-kits/$LABEL; P=      # the built games are large: beside the work folder
  case $PROG in eu) X=Micro_Machines_V3; B=build-release ;; us) X=Micro_Machines_V3_USA; B=build-usa ;; *) echo "bad program in $spec"; continue ;; esac
  [ -n "$KEEP" ] || rm -rf "$OUT-kits"; rm -rf "$D" "$A"; mkdir -p "$D" "$A"; unzip -q "$ZIP" -d "$A" || { result unzip FAIL ""; continue; }; [ -f "$A/game.toml" ] || mv "$A"/*/* "$A"/
  echo "== $LABEL: $X with $(basename "$DISC")"
  if setup; then built=1; else built=0; fi
  case $TESTS in *x*) [ $built = 1 ] && result mistake "set up anyway" "in $SECS s; see setup-1.png" || result mistake refused "after $SECS s; see setup-1.png, setup-2.png"; errors "$D/setup.log"; [ $built = 1 ] || continue ;; esac
  [ $built = 1 ] || { result setup FAIL "after $SECS s; see setup-3.png"; errors "$D/setup.log"; continue; }
  result setup ok "$SECS s, version $(cat "$A/$B/psx_game_version.txt" 2>/dev/null)"
  if play play; then result play ok "frame $(frame)"; else result play FAIL "frame $(frame); see play-launcher.png"; errors "$D/play.log"; stop; continue; fi
  if race play; then result race seen "frame $(frame), unknown code $(misses); look at play-race.png"; else result race FAIL "the game stopped answering at frame $(frame)"; fi
  stop
  if play again && upto 2600; then result again ok "frame $(frame)"; dbg present_shot path="$D/again.png" >/dev/null; sleep 1; else result again FAIL "frame $(frame)"; fi
  stop
  case $TESTS in *h*)
    mods hd
    if play hd && upto 2600; then
      press BFFF; wait_frames 600; dbg present_shot path="$D/hd.png" >/dev/null
      hd=$(dbg hd_textures | python3 -I -c 'import sys,json;d=json.load(sys.stdin);print(d.get("replacement_count"), d.get("applied_draws"), d.get("active"))' 2>/dev/null)
      set -- $hd; [ "${2:-0}" -gt 0 ] && result hd ok "$1 pictures, $2 draws" || result hd FAIL "pictures/draws/active: ${hd:-no answer}"
    else result hd FAIL "the game did not start; see hd-launcher.png"; fi
    grep -ih "mmv3_hdpack\|hd-textures\|texture pack" "$D/hd.log" | tail -3 | cut -c1-200; stop ;; esac
  case $TESTS in *g*)
    printf '0.0.0\n' > "$A/$B/psx_game_version.txt"; rm -f "$D"/setup-*.png
    if UPD=1 setup && [ "$(cat "$A/$B/psx_game_version.txt" 2>/dev/null)" = "$(cat "$A/VERSION")" ]; then
      UPD=; grep -h "codegen: generate disc" "$D/setup.log" | cut -c1-200; result second-generate ok "$SECS s"
      if play twice && upto 2600; then result second-play ok "frame $(frame), unknown code $(misses)"; else result second-play FAIL "frame $(frame)"; fi; stop
    else UPD=; grep -h "codegen: generate disc" "$D/setup.log" | cut -c1-200; result second-generate FAIL "after $SECS s; see setup-3.png"; errors "$D/setup.log"; fi ;; esac
  case $TESTS in *b*)
    X0=$X B0=$B DISC0=$DISC D0=$D; X=Micro_Machines_V3_USA; B=build-usa; DISC=$US_DISC; D=$D0/second; mkdir -p "$D"
    if setup; then result second-program ok "$SECS s, version $(cat "$A/$B/psx_game_version.txt" 2>/dev/null); see second/setup-1.png"
      if play second && race second; then result second-program-play ok "frame $(frame), unknown code $(misses); look at second/second-race.png"; else result second-program-play FAIL "frame $(frame)"; fi; stop
    else result second-program FAIL "after $SECS s; see second/setup-3.png"; errors "$D/setup.log"; fi
    result stamps "$(cd "$A" && ls .psxrecomp_last_generate* 2>/dev/null | tr '\n' ' ')" ""
    X=$X0 B=$B0 DISC=$DISC0 D=$D0
    # back to the first program with nothing chosen again: does it still know its disc?
    if play back && upto 900; then result first-after-second ok "frame $(frame)"; else result first-after-second needs-disc "see back-launcher.png"; fi; stop ;; esac
  case $TESTS in *u*)
    cards() { (cd "$A" && find . -name '*.mc[dr]' | sort | xargs shasum 2>/dev/null); }
    kept() { (cd "$A" && find . -name settings.toml | sort | xargs grep -H '^internal_resolution\|^renderer' 2>/dev/null); }
    packn() { find "$A/$B/mods/texture-packs" -type f 2>/dev/null | wc -l | tr -d ' '; }
    if play keep && race keep; then echo "state save: $(dbg savestate op=save slot=1 | cut -c1-160)"; sleep 4; else result state FAIL "no race to save a state in"; fi; stop
    for f in $(cd "$A" && find . -name settings.toml); do sed -i '' 's/^internal_resolution *=.*/internal_resolution = 3/' "$A/$f"; done      # a setting of the player's
    set0=$(kept); pack0=$(packn); states0=$(cd "$A" && find . -name '*.pst' | wc -l | tr -d ' ')
    before=$(cards); unzip -o -q "$NEWKIT" -d "$A"; printf '%s\n' "$DISC" > "$A/disc.cfg"; rm -f "$D"/setup-*.png
    if UPD=1 setup && [ "$(cat "$A/$B/psx_game_version.txt" 2>/dev/null)" = "$(cat "$A/VERSION")" ]; then
      UPD=; grep -h "codegen: generate disc" "$D/setup.log" | cut -c1-200; result update ok "$SECS s, version $(cat "$A/$B/psx_game_version.txt"), $(printf '%s\n' "$before" | grep -c .) card files"
      [ "$before" = "$(cards)" ] && result cards unchanged "after the update" || result cards CHANGED "compare the card files"
      [ "$set0" = "$(kept)" ] && result settings kept "$(printf '%s\n' "$set0" | grep -c .) lines" || result settings CHANGED "before: $set0 after: $(kept)"
      result hdpack "$(packn) files" "before the update: $pack0"
      result states "$(cd "$A" && find . -name '*.pst' | wc -l | tr -d ' ') files" "before the update: $states0"
      if mods hd; play after && upto 2600; then
        press BFFF; wait_frames 600; dbg present_shot path="$D/hd-after.png" >/dev/null
        set -- $(dbg hd_textures | python3 -I -c 'import sys,json;d=json.load(sys.stdin);print(d.get("replacement_count"), d.get("applied_draws"))' 2>/dev/null)
        [ "${2:-0}" -gt 0 ] && result hd-after ok "$1 pictures, $2 draws" || result hd-after FAIL "pictures/draws: ${1:-none} ${2:-none}"
        load=$(dbg savestate op=load slot=1 | cut -c1-160); case $load in *'"ok":true'*) result state-load ok "$load" ;; *) result state-load FAIL "${load:-no answer}" ;; esac; sleep 5; dbg present_shot path="$D/state.png" >/dev/null; echo "frame after the load: $(frame)"
        if race after; then result race-after seen "frame $(frame), unknown code $(misses); look at after-race.png"; else result race-after FAIL "frame $(frame)"; fi
      else result hd-after FAIL "the game did not start; see after-launcher.png"; fi
      grep -ih "mmv3_hdpack" "$D/after.log" | tail -3 | cut -c1-200; stop
    else UPD=; grep -h "codegen: generate disc" "$D/setup.log" | cut -c1-200; result update FAIL "after $SECS s; version $(cat "$A/$B/psx_game_version.txt" 2>/dev/null); see setup-3.png"; errors "$D/setup.log"; fi ;; esac
  case $TESTS in *m*)
    mods hd wide zoom cars ladder stages cup hfr
    if play mods && race mods; then result mods seen "frame $(frame); look at mods-race.png"
      for s in widescreen zoom challenge stages cup; do echo "$s: $(dbg mod_cmd name=mmv3_${s}_stats | cut -c1-220)"; done
    else result mods FAIL "frame $(frame); see mods-launcher.png"; fi
    errors "$D/mods.log"; stop ;; esac
done
[ -n "$KEEP" ] || rm -rf "$OUT-kits"
