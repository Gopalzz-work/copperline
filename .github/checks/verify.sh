#!/usr/bin/env bash
set -euo pipefail
# Do not let fixture results stand in for a new production target.
untested=$(git ls-files -- prototype .ci-fixture '*CMakeLists.txt' '*.c' '*.h' '*.cpp' '*.hpp' \
  ':!.agents/skills/c-cpp-project/tools/**' ':!.github/checks/native-time.c')
if [[ -n "$untested" ]]; then
  echo 'Add the production target to local and hosted verification before merging:' >&2
  printf '%s\n' "$untested" >&2
  exit 1
fi
jq -e '.host == ".agents/skills/c-cpp-project/tools" and .verification == "github-hosted" and
  (.exclude // [] | length == 0)' .c-cpp.json
cmp .clang-tidy .agents/skills/c-cpp-project/references/c-cpp/clang-tidy.yaml
cmake -S .agents/skills/c-cpp-project/tools -B checker -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build checker
ctest --test-dir checker --no-tests=error --output-on-failure
./checker/c-cpp local --project . --json > evidence/local.json
jq -e '.ok and .pipeline == "test" and
  any(.results[]; .name == "TEST" and .status == "PASS") and
  any(.results[]; .name == "GITHUB-HOSTED" and .status == "SKIPPED")' evidence/local.json
# Apply the candidate analyzer policy, not a policy from the fixture revision.
cp .clang-tidy .ci-fixture/prototype/.clang-tidy
status=0
./checker/c-cpp verify --project .ci-fixture/prototype --json > evidence/verification.json || status=$?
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
