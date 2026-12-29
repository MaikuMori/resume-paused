#!/bin/bash
# Usage: tests/run.sh <resume-paused binary> <fake_system.dylib>
set -u

bin=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
fake=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")

sleep 60 &
first=$!
sleep 60 &
second=$!
trap 'kill "$first" "$second" 2>/dev/null' EXIT
paused="FAKE_PAUSED=,$first,$second,"

passed=0
failed=0

# check <name> <exit code> <expected output> <stdin> [VAR=value...] -- [args...]
check() {
    local name=$1 want=$2 pattern=$3 input=$4 output code
    shift 4
    local vars=()
    while [ "$1" != "--" ]; do
        vars+=("$1")
        shift
    done
    shift

    output=$(printf '%b' "$input" |
        env DYLD_INSERT_LIBRARIES="$fake" ${vars[@]+"${vars[@]}"} "$bin" "$@" 2>&1)
    code=$?
    if [ "$code" -eq "$want" ] && grep -qF -- "$pattern" <<<"$output"; then
        passed=$((passed + 1))
        echo "ok    $name"
    else
        failed=$((failed + 1))
        echo "FAIL  $name: wanted exit $want and '$pattern', got exit $code:"
        sed 's/^/      /' <<<"$output"
    fi
}

check "lists first paused app"     0 "pid $first"  "" "$paused" -- --list
check "lists second paused app"    0 "pid $second" "" "$paused" -- -l
check "reports nothing paused"     0 "No apps are paused." "" FAKE_PAUSED= --

check "declines on n"              0 "Nothing resumed." "n\n"     "$paused" --
check "declines on empty line"     0 "Nothing resumed." "\n"      "$paused" --
check "declines on end of input"   0 "Nothing resumed." ""        "$paused" --
check "declines on other words"    0 "Nothing resumed." "yikes\n" "$paused" --
check "resumes on y"               0 "Resumed sleep"    "y\n"     "$paused" --
check "resumes on YES"             0 "Resumed sleep"    "YES\n"   "$paused" --

check "reports refused resume"     1 "Operation not permitted" "y\n" "$paused" FAKE_CLEAR=eperm --
check "reports ineffective resume" 1 "is still paused"         "y\n" "$paused" FAKE_CLEAR=noop --
check "reports sudo failure"       1 "could not run sudo"      "y\n" "$paused" FAKE_SUDO_FAIL=1 --
check "reports listing failure"    1 "could not list processes" "" FAKE_LIST_FAIL=1 --

check "skips running process"      0 "already running"   "" FAKE_ROOT=1 -- --resume "$first"
check "skips missing process"      0 "no longer running" "" FAKE_ROOT=1 -- --resume 9999999
check "continues after bad pid"    2 "Resumed sleep"     "" "$paused" FAKE_ROOT=1 -- --resume 12x "$first"
check "rejects invalid pid"        2 "invalid pid '12x'" "" FAKE_ROOT=1 -- --resume 12x
check "needs root to resume"       1 "needs root"        "" "$paused" -- --resume "$first"

check "rejects --resume alone"     2 "Usage:" "" -- --resume
check "rejects extra arguments"    2 "Usage:" "" -- --list extra
check "rejects unknown option"     2 "Usage:" "" -- --nope
check "shows help"                 0 "Usage:" "" -- --help

echo
echo "$passed passed, $failed failed"
[ "$failed" -eq 0 ]
