#!/bin/bash
# Inside WSL: bring the WSL clone to a branch of the Windows repo, build it, run the unit tests and
# the end-to-end suite. linux-e2e.ps1 starts it, and starts it again after every pause: each step
# can be cut off and run again (the build carries on where it stopped, the unit tests are skipped
# once passed for this commit, finished e2e suites are skipped).
#
# Takes its settings from the environment (linux-e2e.ps1 hands them over through WSLENV):
#   LABEL_JOB_REPO    the Windows repo (as /mnt/c/...)     LABEL_JOB_BRANCH  the branch to test
#   LABEL_JOB_STATE   the state folder (as /mnt/c/...)     LABEL_WSL_CLONE   the clone (~/label)
# Exit codes: 0 all passed, 1 failures, 2 couldn't run, 3 paused (asked to).
set -u
repo=${LABEL_JOB_REPO:?} branch=${LABEL_JOB_BRANCH:?} state=${LABEL_JOB_STATE:?}
clone=${LABEL_WSL_CLONE:-$HOME/label}
# Windows' PATH entries would make CMake pick Windows programs (npm.cmd).
export PATH="$HOME/node22/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
export DISPLAY="${DISPLAY:-:0}"
# JUCE builds its juceaide tool while CMake configures, with ninja's default jobs (16 compilers on
# the owner's laptop): that filled the 3 GB VM and the OOM killer took systemd with it (5 Dec 2026).
export CMAKE_BUILD_PARALLEL_LEVEL=1
mkdir -p "$state"
exec >> "$state/job.log" 2>&1

watchdog="" memlog=""
finish() {
  [ -n "$watchdog" ] && kill "$watchdog" 2>/dev/null
  [ -n "$memlog" ] && kill "$memlog" 2>/dev/null
  echo "$1" > "$state/job-exit.txt"; echo "== exit $1 ($(date +%T))"; exit "$1"
}
stage() { echo "$1" > "$state/stage.txt"; echo "== $1 ($(date +%T))"; }
pause_if_asked() { [ -f "$state/pause" ] && { echo "Paused before $1."; finish 3; }; }

echo "== job started $(date '+%F %T') for $branch"

# linux-e2e.ps1 counts up in "heartbeat" every few seconds. If it stops (the runner was killed or
# crashed), nobody watches Windows' memory any more: end everything and give WSL's memory back.
# (A counter, not a file time: WSL's clock can drift from Windows' after sleep.)
(
  last="" same=0
  while sleep 15; do
    now=$(cat "$state/heartbeat" 2>/dev/null)
    if [ "$now" = "$last" ]; then same=$((same + 1)); else same=0 last=$now; fi
    if [ "$same" -ge 6 ]; then
      echo "== the Windows runner stopped watching memory (90 s): shutting WSL down ($(date +%T))"
      echo 4 > "$state/job-exit.txt"
      /mnt/c/Windows/System32/wsl.exe --shutdown
    fi
  done
) &
watchdog=$!
# The VM has a memory cap and no swap: log its memory and any out-of-memory kills, so a run that
# ends without a word can be explained afterwards (WSL's own logs go when it shuts down).
(
  while sleep 20; do
    echo "$(date +%T) $(free -m | awk '/^Mem:/ {print "used " $3 " MB, available " $7 " MB"}')"
    dmesg 2>/dev/null | grep -iE "out of memory|oom-kill|killed process" | tail -n 3 | sed 's/^/  /'
  done
) >> "$state/vm-mem.log" 2>&1 &
memlog=$!
cd "$clone" || { echo "No clone at $clone"; finish 2; }

stage sync
git fetch -q "$repo" "$branch" || finish 2
commit=$(git rev-parse FETCH_HEAD)
if [ "$(cat "$state/commit.txt" 2>/dev/null)" != "$commit" ]; then
  # Another commit: results kept for the old one don't count.
  rm -rf "$state/e2e" "$state/unit.txt"
  echo "$commit" > "$state/commit.txt"
fi
[ "$(git rev-parse HEAD)" = "$commit" ] || git checkout -q --detach "$commit" || finish 2
# Only touch submodules when their recorded commit changed (a patched one shows as dirty, not out of date).
if git submodule status | grep -q '^[-+]'; then
  git -c protocol.file.allow=always submodule update --init -q || finish 2
fi
git log -1 --oneline

pause_if_asked configure
stage configure
cmake --preset ci-unix > "$state/configure.log" 2>&1 || { tail -20 "$state/configure.log"; finish 2; }

pause_if_asked build
stage build
# One job at a time: some of JUCE's and Tracktion's files take ~1.8 GB each to compile, and two at
# once filled the 4 GB VM (no swap) until it stalled (2 Dec 2026). A cut-off build carries on next time.
cmake --build --preset ci-unix --parallel 1 > "$state/build.log" 2>&1 \
  || { grep -E "error:|FAILED" "$state/build.log" | head -20; finish 2; }
tail -1 "$state/build.log"

if [ ! -f "$state/unit.txt" ]; then
  pause_if_asked unit
  stage unit
  unit=$(xvfb-run -a build/ci/tests/LabelTests_artefacts/Debug/LabelTests 2>&1 | tee "$state/unit.log" | tail -4)
  ui=$(node --test tests/ui/*.test.ts 2>&1 | grep -E "^# (tests|pass|fail)")
  printf 'Unit tests:\n%s\nUI logic tests:\n%s\n' "$unit" "$ui" > "$state/unit.txt"
fi
cat "$state/unit.txt"

stage e2e
# --force: a Label left from a cut-off run is the tests' own (the VM is the runner's).
# On an X display of its own (Xvfb), not WSLg's: WSLg's windows sit on the Windows desktop and get
# keys only while Windows gives them focus, so the owner using the PC took every key away from the
# tests (2 Dec 2026). Pointer input needs no focus, keys do. Sound still goes to WSLg's PulseAudio.
# only.txt in the state folder (Windows side): run just these suites, comma-separated.
only=()
[ -s "$state/only.txt" ] && only=(--only "$(tr -d '\r\n' < "$state/only.txt")")
# -noreset: Xvfb forgets its atoms whenever its last client leaves (each time a suite kills Label),
# and JUCE only uses the window-manager atoms (WM_DELETE_WINDOW...) if they exist when it starts,
# so a Label started after a reset ignored close requests. x11-close.py --prepare creates them.
xvfb-run -a -s "-noreset -screen 0 1920x1080x24" \
  sh -c 'python3 tests/e2e/x11-close.py --prepare && exec node tests/e2e/run-all.mjs "$@"' run-all \
  --no-mic --force --state "$state/e2e" "${only[@]}"
code=$?
# The suites' screenshots (Xvfb allows screen grabs; WSLg didn't), kept on the Windows side.
mkdir -p "$state/shots" && cp tests/e2e/.work/*.png "$state/shots/" 2>/dev/null
[ "$code" = 3 ] && finish 3
stage done
grep -q "^# fail 0" "$state/unit.txt" && grep -q "Status: SUCCESS" "$state/unit.txt" || code=1
finish "$code"
