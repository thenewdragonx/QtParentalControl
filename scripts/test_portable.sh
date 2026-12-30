#!/usr/bin/env bash
# Linux/GCC developer test helper; no Qt dependency.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
mode=${1:-core}
flags=(-std=c++20 -Wall -Wextra -pedantic)
case "$mode" in
core) flags+=(-O2);;
asan) flags+=(-O1 -g -fsanitize=address -fno-omit-frame-pointer -fno-pie -no-pie);;
ubsan) flags+=(-O1 -g -fsanitize=undefined -fno-sanitize-recover=all);;
*) echo "usage: $0 [core|asan|ubsan]" >&2; exit 2;;
esac
for test in android_power recovery screen_time client_state local_control timer session time_state vault_transaction server_session write_queue wire server_runtime reminder_service managed_policy; do
    "${CXX:-g++}" "${flags[@]}" "tests/$test.cpp" -o "$out/$test"
    "$out/$test"
    echo "$mode $test PASS"
done
