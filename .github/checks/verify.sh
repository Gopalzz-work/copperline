#!/usr/bin/env bash
set -euo pipefail
# Never use the local profile as a merge gate. Reject changes in project scope.
jq -e '.host == "prototype" and .verification == "github-hosted" and
  (.exclude // [] | length == 0)' .c-cpp.json
cmp .clang-tidy .agents/skills/c-cpp-project/references/c-cpp/clang-tidy.yaml
cmake -S .agents/skills/c-cpp-project/tools -B checker -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build checker
ctest --test-dir checker --no-tests=error --output-on-failure
status=0
./checker/c-cpp verify --project . --json > evidence/verification.json || status=$?
jq . evidence/verification.json
run=$(jq -er '.directory' evidence/verification.json)
cp "$run"/*.log evidence/
test "$status" -eq 0
jq -e '
  .command == "verify" and .ok == true and
  ([.results[] | select(.required and .status == "PASS") | .name] as $passed |
    (["normal","TEST","CLANG-TIDY","CPPCHECK","asan","ASAN + UBSAN"] - $passed | length) == 0)
' evidence/verification.json
for target in importer order spacing; do
  jq -e --arg file "/prototype/$target.c" 'any(.[]; .file | endswith($file))' \
    "$run/owned/compile_commands.json"
done
