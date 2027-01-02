# Prove the workflow policy accepts the repository workflow and rejects
# mutations for runners, permissions, pins, secrets, credential isolation,
# retained diagnostic artifacts and aggregate required job dependencies.
cmake_policy(SET CMP0054 NEW)
foreach(required POLICY_SCRIPT SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(workflow "${SOURCE_DIR}/.github/workflows/verify.yml")
if(NOT EXISTS "${workflow}")
  message(FATAL_ERROR "Workflow is missing: ${workflow}")
endif()
if(NOT EXISTS "${POLICY_SCRIPT}")
  message(FATAL_ERROR "Workflow policy script is missing: ${POLICY_SCRIPT}")
endif()
set(base "${WORK}/workflow-policy")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")
file(READ "${workflow}" original)
set(expected_jobs "reuse,portable,engine,macos,msvc,windows,engineering,measurement,coverage,acceptance,production,authoring")

set(proof_cases "")
set(proof_ok TRUE)
function(cp_check_policy name yaml_text expected_ok expected_reason)
  set(path "${base}/${name}.yml")
  file(WRITE "${path}" "${yaml_text}")
  set(result_path "${base}/${name}.result.json")
  file(REMOVE "${result_path}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DWORKFLOW=${path}"
      "-DEXPECTED_REQUIRED_JOBS=${expected_jobs}"
      "-DRESULT=${result_path}"
      -P "${POLICY_SCRIPT}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 30)
  set(ok "false")
  set(reason "")
  if(EXISTS "${result_path}")
    file(READ "${result_path}" result_json)
    string(JSON read_ok ERROR_VARIABLE read_err GET "${result_json}" "ok")
    if(read_err STREQUAL "" OR read_err STREQUAL "NOTFOUND")
      set(ok "${read_ok}")
    endif()
    string(JSON read_reason ERROR_VARIABLE reason_err GET "${result_json}" "reason")
    if(reason_err STREQUAL "" OR reason_err STREQUAL "NOTFOUND")
      set(reason "${read_reason}")
    endif()
  endif()
  set(passed FALSE)
  if(expected_ok AND result EQUAL 0 AND ok STREQUAL "ON")
    set(passed TRUE)
  elseif(NOT expected_ok AND NOT result EQUAL 0 AND reason STREQUAL expected_reason)
    set(passed TRUE)
  endif()
  if(NOT passed)
    set(proof_ok FALSE PARENT_SCOPE)
    message(STATUS "FAIL workflow policy proof ${name}: exit=${result} ok=${ok} reason=${reason}")
  else()
    message(STATUS "PASS workflow policy proof ${name}: exit=${result} reason=${reason}")
  endif()
  set(entry "{\"name\":\"${name}\",\"exit\":${result},\"reason\":\"${reason}\",\"passed\":${passed}}")
  if(proof_cases STREQUAL "")
    set(proof_cases "${entry}" PARENT_SCOPE)
  else()
    set(proof_cases "${proof_cases},${entry}" PARENT_SCOPE)
  endif()
endfunction()

cp_check_policy("positive" "${original}" TRUE "")

# Self-hosted runner.
string(REPLACE "runs-on: ubuntu-24.04" "runs-on: self-hosted" mutated "${original}")
if(mutated STREQUAL original)
  message(FATAL_ERROR "Cannot locate ubuntu-24.04 runner for mutation")
endif()
cp_check_policy("self_hosted_runner" "${mutated}" FALSE "forbidden_pattern")

# Matrix non-hosted runner.
string(FIND "${original}" "os: [ubuntu-24.04, macos-15]" os_found)
if(os_found EQUAL -1)
  message(FATAL_ERROR "Cannot locate hosted matrix os list for mutation")
endif()
string(REPLACE "os: [ubuntu-24.04, macos-15]" "os: [self-hosted, macos-15]" mutated "${original}")
cp_check_policy("matrix_self_hosted" "${mutated}" FALSE "forbidden_pattern")

# Write permission.
string(REPLACE "contents: read" "contents: write" mutated "${original}")
cp_check_policy("write_permission" "${mutated}" FALSE "permissions")

# Unpinned action reference.
string(REGEX REPLACE "actions/checkout@[0-9a-f]+" "actions/checkout@v4" mutated "${original}")
cp_check_policy("unpinned_action" "${mutated}" FALSE "unpinned_action")

# Secrets in workflow.
set(mutated "${original}\n# \${{ secrets.GITHUB_TOKEN }}\n")
cp_check_policy("secrets_reference" "${mutated}" FALSE "forbidden_pattern")

# Credential persistence.
string(REPLACE "persist-credentials: false" "persist-credentials: true" mutated "${original}")
cp_check_policy("persist_credentials" "${mutated}" FALSE "forbidden_pattern")

# Missing always-retained diagnostic uploads.
string(REPLACE "if: always()" "if: success()" mutated "${original}")
if(mutated STREQUAL original)
  message(FATAL_ERROR "Cannot locate retained artifact upload marker for mutation")
endif()
cp_check_policy("missing_retained_artifacts" "${mutated}" FALSE "logs")

# Duplicate/missing secret isolation on a checkout step.
string(REPLACE "persist-credentials: false" "" mutated "${original}")
cp_check_policy("missing_credential_isolation" "${mutated}" FALSE "credentials")

# Aggregate gate missing a required job dependency.
set(needs_all "needs: [reuse, portable, engine, macos, msvc, windows, engineering, measurement, coverage, acceptance, production, authoring]")
string(FIND "${original}" "${needs_all}" needs_found)
if(needs_found EQUAL -1)
  message(FATAL_ERROR "Cannot locate the aggregate needs list for mutation")
endif()
foreach(job IN ITEMS engine macos msvc measurement coverage acceptance authoring)
  string(REGEX REPLACE ", ${job}([],])" "\\1" needs_fewer "${needs_all}")
  string(REPLACE "${needs_all}" "${needs_fewer}" mutated "${original}")
  cp_check_policy("missing_required_${job}" "${mutated}" FALSE "required")
endforeach()

# Job-level permissions.
set(mutated "${original}\n    permissions: write-all\n")
cp_check_policy("job_permissions" "${mutated}" FALSE "forbidden_pattern")

# The hosted lists must name each portable engine source and each mandatory
# case, and the test command must not run the cases one after the other. The
# files and cases of engine/parts are not in these lists: parts.sh reads their
# names, and the local verifier does not build or test them.
include("${SOURCE_DIR}/engine/tests/required_cases.cmake")
function(cp_hosted_list_gaps text list_count case_list out_var)
  set(gaps "")
  # A command in a comment does not run.
  string(REGEX REPLACE "(^|[ \t\n])#[^\n]*" "\\1" flat "${text}")
  string(REGEX REPLACE "[ \t\r\n\\\\]+" " " flat "${flat}")
  string(REGEX MATCHALL "for src in main.c inspect.c [^;]*" source_lists "${flat}")
  list(LENGTH source_lists found)
  if(NOT found EQUAL list_count)
    list(APPEND gaps "source_lists=${found}")
  endif()
  file(GLOB sources RELATIVE "${SOURCE_DIR}/engine/src"
    "${SOURCE_DIR}/engine/src/*.c")
  if(NOT sources)
    list(APPEND gaps "no_sources")
  endif()
  set(part_sources "${CP_PART_SOURCES}")
  list(TRANSFORM part_sources REPLACE "^engine/src/" "")
  list(REMOVE_ITEM sources "" ${part_sources})
  set(cases "${${case_list}}")
  list(REMOVE_ITEM cases "" ${CP_PART_CASES})
  if(NOT flat MATCHES "bash [.]github/checks/parts[.]sh not-run \"[$]normal_log\" \"[$]")
    list(APPEND gaps "parts_not_run")
  endif()
  foreach(source_list IN LISTS source_lists)
    foreach(source IN LISTS sources)
      string(FIND "${source_list}" " ${source}" at)
      if(at EQUAL -1)
        list(APPEND gaps "${source}")
      endif()
    endforeach()
  endforeach()
  string(REGEX REPLACE "[()\"]" " " words " ${flat} ")
  foreach(case IN LISTS cases)
    string(FIND "${words}" " ${case} " at)
    string(FIND "${words}" " ${case}; " at_end)
    if(at EQUAL -1 AND at_end EQUAL -1)
      list(APPEND gaps "${case}")
    endif()
  endforeach()
  if(NOT flat MATCHES "CTEST_PARALLEL_LEVEL=[^ ]+ [./a-z]*checker/c-cpp local ")
    list(APPEND gaps "parallel_level")
  endif()
  set(${out_var} "${gaps}" PARENT_SCOPE)
endfunction()
file(READ "${SOURCE_DIR}/.github/checks/verify.sh" verify_script)
cp_hosted_list_gaps("${original}" 1 CP_MANDATORY_CASES_POSIX_SYNTHETIC gaps)
if(gaps)
  message(FATAL_ERROR "The portable job does not check: ${gaps}")
endif()
cp_hosted_list_gaps("${verify_script}" 3 CP_MANDATORY_CASES_POSIX gaps)
if(gaps)
  message(FATAL_ERROR "verify.sh does not check: ${gaps}")
endif()
if(NOT verify_script MATCHES "\nbash [.]github/checks/parts[.]sh check build/verify \"[$]junit\"\n")
  message(FATAL_ERROR "verify.sh does not require the tests of engine/parts")
endif()
# Each check runs in a job that the last job requires. verify.sh has two parts,
# and each part must have its own job. A package comes only through packages.sh,
# which ends early if a mirror is slow.
# The steps of the workflow: step_<n>_job, step_<n>_if, and step_<n>_run with its
# complete lines. A comment is no line. The characters of a cmake list are replaced.
function(cp_read_steps text)
  string(REPLACE ";" "<semicolon>" text "${text}")
  string(REPLACE "[" "<open>" text "${text}")
  string(REPLACE "]" "<close>" text "${text}")
  string(REGEX REPLACE "\\\\\n" "<continue>\n" text "${text}")
  string(REGEX REPLACE "(^|[ \t\n])#[^\n]*" "\\1" text "${text}")
  string(REPLACE "\n" ";" lines "${text}")
  set(job "")
  set(jobs "")
  set(count 0)
  set(place top)
  foreach(line IN LISTS lines)
    string(REGEX REPLACE "[ \t\r]+$" "" line "${line}")
    if(line STREQUAL "")
      continue()
    endif()
    if(line MATCHES "^[^ ]")
      set(place top)
      if(line STREQUAL "jobs:")
        set(place jobs)
      endif()
      string(APPEND header_top "${line}\n")
      continue()
    elseif(place STREQUAL "top")
      string(APPEND header_top "${line}\n")
      continue()
    elseif(line MATCHES "^  ([^ ].*)$")
      # Each name is a job, also a name that this test does not expect.
      string(REGEX REPLACE ":.*$" "" job "${CMAKE_MATCH_1}")
      list(APPEND jobs "${job}")
      set(place header)
      continue()
    endif()
    string(APPEND body_${job} "${line}\n")
    if(line MATCHES "^    [^ -]" OR place STREQUAL "header")
      string(APPEND header_${job} "${line}\n")
      set(place header)
      if(line STREQUAL "    steps:")
        set(place steps)
      endif()
    elseif(line MATCHES "^      (- |  )([^ ].*)$")
      set(key "${CMAKE_MATCH_2}")
      if(line MATCHES "^      -")
        math(EXPR count "${count} + 1")
        set(step_${count}_job "${job}")
        set(step_${count}_if "")
        set(step_${count}_keys "")
        set(step_${count}_run "")
      endif()
      set(in_run FALSE)
      if(key MATCHES "^if: (.*)$")
        set(step_${count}_if "${CMAKE_MATCH_1}")
      elseif(key MATCHES "^run: ?(.*)$")
        set(in_run TRUE)
        if(NOT CMAKE_MATCH_1 STREQUAL "|")
          list(APPEND step_${count}_run "${CMAKE_MATCH_1}")
        endif()
      endif()
      string(REGEX MATCH "^[a-z-]+" key "${key}")
      list(APPEND step_${count}_keys "${key}")
    elseif(place STREQUAL "steps" AND in_run)
      string(STRIP "${line}" line)
      list(APPEND step_${count}_run "${line}")
    endif()
  endforeach()
  foreach(number RANGE 1 ${count})
    foreach(field IN ITEMS job if keys run)
      set(step_${number}_${field} "${step_${number}_${field}}" PARENT_SCOPE)
    endforeach()
  endforeach()
  foreach(name IN LISTS jobs ITEMS top)
    set(header_${name} "${header_${name}}" PARENT_SCOPE)
    set(body_${name} "${body_${name}}" PARENT_SCOPE)
  endforeach()
  set(jobs "${jobs}" PARENT_SCOPE)
  set(step_count "${count}" PARENT_SCOPE)
endfunction()

# Each check: the job, the condition of its step, and the complete line. The line
# must be in one step with this job and this condition. So a changed matrix value,
# "|| true" or another end of the line removes the check.
set(workflow_checks
  "portable~~cmake --build checker"
  "portable~~CTEST_PARALLEL_LEVEL=3 ./checker/c-cpp local --project . --json <continue>"
  "portable~~ctest --test-dir native --no-tests=error --output-on-failure <continue>"
  "portable~~bun --no-install .github/checks/ctest.mjs native/functional.xml"
  "portable~runner.os == 'Linux'~-DCMAKE_BUILD_TYPE=Debug"
  "portable~runner.os == 'Linux'~ctest --test-dir native-debug --no-tests=error --output-on-failure <continue>"
  "portable~runner.os == 'Linux'~bun --no-install .github/checks/ctest.mjs native-debug/functional.xml"
  "engine~~bash .github/checks/engine-matrix.sh \${{ matrix.run }}"
  "macos~~bash .github/checks/engine-matrix.sh \${{ matrix.run }}"
  "msvc~~./.github/checks/msvc-engine.ps1 -Mode \${{ matrix.mode }} -Part \${{ matrix.part }}"
  "macos~matrix.run == 'Debug 1/2'~-DCMAKE_BUILD_TYPE=Debug \"-DCMAKE_PREFIX_PATH=\$(brew --prefix jq)\""
  "macos~matrix.run == 'Debug 1/2'~ctest --test-dir native --no-tests=error --output-on-failure <continue>"
  "macos~matrix.run == 'Debug 1/2'~bun --no-install .github/checks/ctest.mjs native/functional.xml"
  "windows~~./.github/checks/ccache-test.ps1"
  "windows~~./.github/checks/revision-guard-test.ps1"
  "windows~~./.github/checks/revision-guard-wrapper-test.ps1"
  "windows~~./.github/checks/msvc.ps1 -Mode Release -Build native"
  "windows~~./.github/checks/msvc.ps1 -Mode ASan -Build native-asan"
  "windows~~./.github/checks/msvc.ps1 -Mode Debug -Build native-debug"
  "windows~~./.github/checks/kicad.ps1"
  "engineering~startsWith(matrix.check, 'verify')~bash .github/checks/kicad-linux.sh"
  "engineering~matrix.check == 'verify'~bash .github/checks/verify-diagnostics-test.sh"
  "engineering~matrix.check == 'verify'~bash .github/checks/revision-guard-test.sh"
  "engineering~matrix.check == 'verify'~bash .github/checks/packages-test.sh"
  "engineering~matrix.check == 'verify'~bash .github/checks/production-parts-test.sh"
  "engineering~matrix.check == 'verify'~bash .github/checks/engine-before-test.sh"
  "engineering~matrix.check == 'verify'~node .github/checks/reuse-test.mjs"
  "engineering~matrix.check == 'verify'~bash .github/checks/verify.sh local-other"
  "engineering~matrix.check == 'verify-real-kicad'~bash .github/checks/verify.sh local-real-kicad"
  "engineering~matrix.check == 'verify-real-schematic'~bash .github/checks/verify.sh local-real-schematic"
  "engineering~matrix.check == 'verify'~bun --no-install .agents/skills/copperline-spec/eligibility-test.mjs"
  "engineering~matrix.check == 'verify'~clang-tidy .github/checks/native-time.c --config-file=.clang-tidy <continue>"
  "engineering~matrix.check == 'verify'~cppcheck --std=c11 --enable=warning,performance,portability <continue>"
  "engineering~matrix.check == 'verify-real-kicad'~bash .github/checks/coverage.sh"
  "engineering~matrix.check == 'verify-real-schematic'~bash .github/checks/fuzz.sh"
  "engineering~matrix.check == 'performance'~bun --no-install .github/checks/performance-test.mjs"
  "engineering~matrix.check == 'performance'~bun --no-install .github/checks/performance.mjs"
  "engineering~matrix.check == 'performance'~bash .github/checks/kicad-linux.sh"
  "engineering~matrix.check == 'performance'~bash .github/checks/engine-before.sh engine-baseline \"\$EVENT_BASE\""
  "engineering~matrix.check == 'performance'~bash .github/checks/engine-bench.sh engine-baseline"
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/kicad-linux.sh"
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/kicad-earlier.sh \"\$RUNNER_TEMP/kicad-10.0.8\""
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/engine-handoff.sh --earlier \"\$RUNNER_TEMP/kicad-10.0.8\""
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/simulate.sh"
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/engine-simulate-system-test.sh"
  "engineering~matrix.check == 'engine-handoff-and-simulate'~bash .github/checks/engine-simulate-system.sh --require-offline"
  "engineering~matrix.check == 'engine-static-1'~bash .github/checks/engine-static.sh --part 1/2"
  "engineering~matrix.check == 'engine-static-2'~bash .github/checks/engine-static.sh --part 2/2"
  "engineering~matrix.check == 'engine-sanitize-1'~bash .github/checks/engine-sanitize.sh --part 1/4"
  "engineering~matrix.check == 'engine-sanitize-2'~bash .github/checks/engine-sanitize.sh --part 2/4"
  "engineering~matrix.check == 'engine-sanitize-3'~bash .github/checks/engine-sanitize.sh --part 3/4"
  "engineering~matrix.check == 'engine-sanitize-4-tsan-4'~bash .github/checks/engine-sanitize.sh --part 4/4"
  "engineering~matrix.check == 'engine-tsan-1'~bash .github/checks/engine-tsan-test.sh"
  "engineering~matrix.check == 'engine-tsan-1'~bash .github/checks/engine-tsan.sh"
  "engineering~matrix.check == 'engine-tsan-1'~bash .github/checks/engine-tsan.sh --force --part 1/4"
  "engineering~matrix.check == 'engine-tsan-2'~bash .github/checks/engine-tsan.sh --force --part 2/4"
  "engineering~matrix.check == 'engine-tsan-3'~bash .github/checks/engine-tsan.sh --force --part 3/4"
  "engineering~matrix.check == 'engine-sanitize-4-tsan-4'~bash .github/checks/engine-tsan.sh --force --part 4/4"
  "measurement~~bash .github/checks/engine-coverage.sh --part \${{ matrix.part }}/2"
  "coverage~~bash .github/checks/engine-coverage.sh --merge evidence/coverage-parts"
  "engineering~matrix.check == 'engine-static-2'~bash .github/checks/engine-fuzz-test.sh"
  "engineering~matrix.check == 'engine-fuzz-1'~bash .github/checks/engine-fuzz.sh --part 1/3"
  "engineering~matrix.check == 'engine-fuzz-2'~bash .github/checks/engine-fuzz.sh --part 2/3"
  "engineering~matrix.check == 'engine-fuzz-3'~bash .github/checks/engine-fuzz.sh --part 3/3"
  "engineering~matrix.check == 'verify-real-kicad'~bash .github/checks/engine-qualify.sh"
  "acceptance~~bash .github/checks/kicad-linux.sh"
  "acceptance~~bash .github/checks/verify.sh production-part \${{ matrix.part }}"
  "acceptance~matrix.part == 4~bash .github/checks/parts.sh hosted build/verify/copperline"
  "production~~bash .github/checks/verify.sh production-join evidence/production-parts"
  "production~~test \"\$(git rev-parse HEAD)\" = \"\$CANDIDATE_REVISION\""
  "production~~-P .github/checks/production-evidence.cmake"
  "authoring~~bash .github/checks/authoring.sh")

# The first expression in the scripts that a person outside can change, or nothing. Only
# this file gives the values of a matrix. The complete context has each name and title
# too, and GitHub does not see a difference between small and capital letters.
function(cp_script_expression scripts out_var)
  string(TOLOWER "${scripts}" scripts)
  # One character for the end of an expression makes the search simple and fast.
  string(ASCII 1 end)
  string(REPLACE "}}" "${end}" scripts "${scripts}")
  set(found "")
  if(scripts MATCHES "[$]{{([^${end}]*[^a-z0-9_${end}-])?(github|inputs|steps|needs|env|vars)[^a-z0-9_-]")
    set(found "${CMAKE_MATCH_0}")
  endif()
  set(${out_var} "${found}" PARENT_SCOPE)
endfunction()

function(cp_missing_checks text out_var)
  cp_read_steps("${text}")
  set(missing "")
  foreach(check IN LISTS workflow_checks)
    string(REPLACE "~" ";" check "${check}")
    list(GET check 0 job)
    list(GET check 1 condition)
    list(GET check 2 command)
    set(found 0)
    foreach(number RANGE 1 ${step_count})
      if(NOT step_${number}_job STREQUAL job OR NOT step_${number}_if STREQUAL condition
          OR NOT command IN_LIST step_${number}_run)
        continue()
      endif()
      math(EXPR found "${found} + 1")
      # A step with a check must fail when the check fails. The step with the
      # local verifier of the portable job reports each failure itself.
      if("shell" IN_LIST step_${number}_keys
          OR "continue-on-error" IN_LIST step_${number}_keys)
        list(APPEND missing "status:${command}")
      endif()
      if(NOT job STREQUAL "portable")
        foreach(line IN LISTS step_${number}_run)
          # This loop builds the two prototypes, and it ends before the check.
          if(line STREQUAL "for dir in baseline candidate<semicolon> do")
            continue()
          endif()
          if(line MATCHES "^(if|while|until|for|case|function|set|trap|exit|exec|return|eval|alias|then|else|do|try|catch)([ <{(]|$)"
              OR line MATCHES "^[(!]|[|][|]|&&|&$|<<|<semicolon>|ErrorAction(Preference)?|LASTEXITCODE|[(][)]")
            list(APPEND missing "status:${command}")
          endif()
        endforeach()
      endif()
    endforeach()
    if(NOT found EQUAL 1)
      list(APPEND missing "${job}:${command}")
    endif()
  endforeach()
  # Each value of a matrix makes a job.
  set(matrix_portable "        os: <open>ubuntu-24.04, macos-15<close>\n        compiler: <open>clang, gcc<close>\n        exclude:\n          - os: macos-15\n            compiler: gcc\n    runs-on:")
  set(matrix_engine "        os: <open>ubuntu-24.04<close>\n        compiler: <open>gcc, clang<close>\n        run: <open>Debug 1/1, Release 1/1<close>\n    runs-on:")
  # Each part of test-parts.cmake has a job, and the check gives their number.
  set(matrix_macos "        run: <open>Debug 1/2, Debug 2/2, Release 1/1<close>\n    env:\n")
  set(matrix_msvc "        include:\n")
  foreach(part IN ITEMS "Debug, part: 1/3" "Debug, part: 2/3" "Debug, part: 3/3"
      "Release, part: 1/2" "Release, part: 2/2")
    string(APPEND matrix_msvc "          - { mode: ${part} }\n")
  endforeach()
  string(APPEND matrix_msvc "    env:\n")
  set(matrix_measurement "        part: <open>1, 2<close>\n    env:\n")
  set(matrix_acceptance "        part: <open>1, 2, 3, 4<close>\n    env:\n")
  set(matrix_engineering "        check:\n")
  foreach(check IN ITEMS engine-sanitize-1 engine-sanitize-2 engine-sanitize-3 engine-tsan-1 engine-tsan-2 engine-tsan-3
      engine-sanitize-4-tsan-4 engine-handoff-and-simulate performance engine-fuzz-1 verify-real-schematic engine-fuzz-2
      engine-fuzz-3 verify verify-real-kicad engine-static-1 engine-static-2)
    string(APPEND matrix_engineering "          - ${check}\n")
  endforeach()
  string(APPEND matrix_engineering "    env:\n")
  # The gates of the coverage start after both parts, and they get only these.
  if(NOT header_coverage MATCHES "(^|\n)    needs: <open>measurement<close>\n"
      OR NOT body_coverage MATCHES "\n          pattern: engine-coverage-part-[*]\n          path: evidence/coverage-parts\n")
    list(APPEND missing "parts:coverage")
  endif()
  if(NOT header_production MATCHES "(^|\n)    needs: <open>acceptance<close>\n"
      OR NOT body_production MATCHES "\n          pattern: production-part-[*]\n          path: evidence\n          merge-multiple: true\n")
    list(APPEND missing "parts:production")
  endif()
  # Two steps of this job have a Release build, so the mode needs its own check.
  if(NOT body_portable MATCHES "\n          cmake -S [.]ci-fixture/prototype -B native -G Ninja <continue>\n            -DCMAKE_BUILD_TYPE=Release\n")
    list(APPEND missing "mode:portable")
  endif()
  # The compiler cache of MSVC stays between runs. The main branch must not use it, so no
  # object of an earlier run gets into a build of main. No other step gets a cache.
  string(REGEX MATCHALL "uses: actions/cache" caches "${text}")
  list(LENGTH caches cache_count)
  if(NOT cache_count EQUAL 2 OR NOT body_msvc MATCHES
      "\n      - name: Get the compiler cache\n        id: cache\n        if: github[.]ref != 'refs/heads/main'\n        uses: actions/cache/restore@[0-9a-f]+\n"
      OR NOT body_msvc MATCHES "\n        uses: actions/cache/save@[0-9a-f]+\n")
    list(APPEND missing "cache:msvc")
  endif()
  # The benchmark compares with an earlier engine. A checkout of the base with the commit
  # itself as the second choice compared each manual run with itself. The complete steps
  # are compared: the history, the base as data in the environment, and the benchmark
  # directly after the selection.
  string(CONCAT before_steps
    "      - name: Check out the engine with its history\n"
    "        if: matrix.check == 'performance'\n        uses: actions/checkout@SHA\n        with:\n"
    "          persist-credentials: false\n          path: engine-baseline\n          fetch-depth: 0\n"
    "          ref: \${{ github.event.pull_request.head.sha || github.sha }}\n"
    "      - name: Select the engine before this change\n"
    "        if: matrix.check == 'performance'\n        env:\n"
    "          EVENT_BASE: \${{ github.event.pull_request.base.sha || github.event.merge_group.base_sha }}\n"
    "        run: bash .github/checks/engine-before.sh engine-baseline \"\$EVENT_BASE\"\n"
    "      - name: Benchmark lookups and previews against full recomputation\n"
    "        if: matrix.check == 'performance'\n"
    "        run: bash .github/checks/engine-bench.sh engine-baseline\n")
  string(REGEX REPLACE "checkout@[0-9a-f]+" "checkout@SHA" body "${body_engineering}")
  string(FIND "${body}" "${before_steps}" at)
  if(at EQUAL -1)
    list(APPEND missing "benchmark_base")
  endif()
  # GitHub puts the value of an expression into the text of a script. A name of a branch
  # or a title can have shell code, so a script gets such a value only from "env".
  set(scripts "")
  foreach(number RANGE 1 ${step_count})
    string(FIND "${step_${number}_run}" "\${{" at)
    if(NOT at EQUAL -1)
      string(APPEND scripts "${step_${number}_run}\n")
    endif()
  endforeach()
  cp_script_expression("${scripts}" found)
  if(found)
    list(APPEND missing "expression:${found}")
  endif()
  # Without a matrix, a job runs one time.
  if(header_windows MATCHES "matrix:")
    list(APPEND missing "matrix:windows")
  endif()
  foreach(job IN ITEMS portable engine macos msvc engineering measurement acceptance)
    string(FIND "${header_${job}}" "      matrix:\n${matrix_${job}}" at)
    if(at EQUAL -1)
      list(APPEND missing "matrix:${job}")
    endif()
  endforeach()
  # The last job refuses each result but success. Its complete text is compared,
  # because one more line can change its result. This is also true for the job that
  # looks for an equal run, and for the steps that make its proof.
  string(CONCAT reuse_condition
    "    if: >-\n"
    "      \${{ github.run_attempt == 1 && github.event_name != 'merge_group' &&\n"
    "      !startsWith(github.ref, 'refs/tags/') && github.ref != 'refs/heads/main' &&\n"
    "      !startsWith(github.ref, 'refs/heads/integration') &&\n"
    "      !startsWith(github.ref, 'refs/heads/release') }}\n")
  string(CONCAT unproved_condition
    "    if: &unproved >-\n"
    "      \${{ !cancelled() && (needs.reuse.outputs.linux == '' ||\n"
    "      needs.reuse.outputs.linux != needs.reuse.outputs.macos ||\n"
    "      needs.reuse.outputs.linux != needs.reuse.outputs.windows) }}\n")
  string(CONCAT reuse_job "${reuse_condition}"
    "    strategy:\n      fail-fast: false\n      matrix:\n"
    "        os: <open>ubuntu-24.04, macos-15, windows-2025<close>\n"
    "    runs-on: \${{ matrix.os }}\n    timeout-minutes: 5\n    outputs:\n"
    "      linux: \${{ steps.decide.outputs.linux }}\n"
    "      macos: \${{ steps.decide.outputs.macos }}\n"
    "      windows: \${{ steps.decide.outputs.windows }}\n"
    "    steps:\n      - uses: actions/checkout@SHA\n        with:\n"
    "          sparse-checkout: .github/checks\n          persist-credentials: false\n"
    "      - name: Look for a complete run with the same inputs\n        id: decide\n"
    "        env:\n          GH_TOKEN: \${{ github.token }}\n"
    "          RUNNER_LABEL: \${{ matrix.os }}\n"
    "        run: node .github/checks/reuse.mjs decide\n")
  string(REGEX REPLACE "checkout@[0-9a-f]+" "checkout@SHA" body "${body_reuse}")
  if(NOT body STREQUAL reuse_job)
    list(APPEND missing "reuse_job")
  endif()
  foreach(step IN ITEMS
      "      - &inputs\n        name: Remove the files that are no input of the checks\n        run: node .github/checks/reuse.mjs inputs\n"
      "      - &environment\n        name: Find the environment\n        id: environment\n        run: node .github/checks/reuse.mjs environment\n"
      "      - &record\n        name: Environment \${{ steps.environment.outputs.key }}\n        run: exit 0\n")
    string(FIND "${body_portable}" "${step}      -" at)
    if(at EQUAL -1)
      list(APPEND missing "reuse_step")
    endif()
  endforeach()
  if(header_top MATCHES "(^|\n)defaults:")
    list(APPEND missing "defaults")
  endif()
  string(REPLACE "," ";" known_jobs "${expected_jobs}")
  string(REPLACE "," ", " needs "${expected_jobs}")
  set(last_env "")
  set(last_run "")
  foreach(job IN LISTS known_jobs)
    string(TOUPPER "${job}" upper)
    string(APPEND last_env "          ${upper}: \${{ needs.${job}.result }}\n")
    if(job STREQUAL "reuse")
      string(APPEND last_env
        "          SYSTEM_LINUX: \${{ needs.reuse.outputs.linux }}\n"
        "          SYSTEM_MACOS: \${{ needs.reuse.outputs.macos }}\n"
        "          SYSTEM_WINDOWS: \${{ needs.reuse.outputs.windows }}\n")
      continue()
    endif()
    string(APPEND last_run "          test \"\$${upper}\" = \"\$expected\"\n")
  endforeach()
  # Jobs that did not run need the same proof from all three systems.
  string(CONCAT last_run
    "          expected=success\n"
    "          if test -n \"\$SYSTEM_LINUX\" && test \"\$SYSTEM_LINUX\" = \"\$SYSTEM_MACOS\" &&\n"
    "            test \"\$SYSTEM_LINUX\" = \"\$SYSTEM_WINDOWS\"<semicolon> then\n"
    "            test \"\$REUSE\" = success\n"
    "            expected=skipped\n"
    "            echo \"::notice::Each input is equal to the inputs of run \$SYSTEM_LINUX. That run did all checks.\"\n"
    "          else\n"
    "            test \"\$REUSE\" = success || test \"\$REUSE\" = skipped\n"
    "          fi\n" "${last_run}")
  string(CONCAT last_job
    "    name: Copperline required checks\n    needs: <open>${needs}<close>\n"
    "    if: always()\n    runs-on: ubuntu-24.04\n    timeout-minutes: 2\n    steps:\n"
    "      - name: Reject failure, cancellation or skipped jobs\n        env:\n${last_env}"
    "        run: |\n${last_run}")
  if(NOT body_required STREQUAL last_job)
    list(APPEND missing "last_job")
  endif()
  foreach(job IN LISTS jobs)
    if(job STREQUAL "required")
      continue()
    endif()
    if(NOT job IN_LIST known_jobs)
      list(APPEND missing "unknown_job:${job}")
      continue()
    endif()
    # A job has only the condition for the reuse of a result. A job that needs the
    # parts of another one runs if that one passed.
    set(header "${header_${job}}")
    if(job STREQUAL "reuse")
      set(condition "${reuse_condition}")
    elseif(job STREQUAL "portable")
      set(condition "    needs: <open>reuse<close>\n${unproved_condition}")
    elseif(job STREQUAL "coverage")
      set(condition "    needs: <open>measurement<close>\n    if: \${{ !cancelled() && needs.measurement.result == 'success' }}\n")
    elseif(job STREQUAL "production")
      set(condition "    needs: <open>acceptance<close>\n    if: \${{ !cancelled() && needs.acceptance.result == 'success' }}\n")
    else()
      set(condition "    needs: <open>reuse<close>\n    if: *unproved\n")
    endif()
    string(FIND "${header}" "${condition}" at)
    string(REPLACE "${condition}" "" header "${header}")
    if(NOT at EQUAL 0 OR header MATCHES "(^|\n)    (if|defaults|continue-on-error):")
      list(APPEND missing "condition:${job}")
    endif()
    # Each job removes the files that are no input directly after its checkout, and it
    # records its environment after its checks.
    if(NOT job STREQUAL "reuse")
      if(NOT body_${job} MATCHES "\n    steps:\n      - uses: actions/checkout@[0-9a-f]+\n        with:\n(          [^\n]*\n)+      - ([*]|&)inputs\n"
          OR NOT body_${job} MATCHES "\n      - ([*]|&)environment\n(        [^\n]*\n)*      - ([*]|&)record\n(        [^\n]*\n)*      - if: always[(][)]\n        uses: actions/upload-artifact@[^\n]*\n(        [^\n]*\n)*$")
        list(APPEND missing "reuse:${job}")
      endif()
    endif()
    string(TOUPPER "${job}" upper)
    if(NOT header_required MATCHES "needs: <open>[^\n]*[ >]?${job}(,|<close>)"
        OR NOT text MATCHES "\n          ${upper}: [$]{{ needs[.]${job}[.]result }}\n"
        OR (NOT text MATCHES "\n          test \"[$]${upper}\" = \"[$]expected\"\n"
          AND NOT job STREQUAL "reuse"))
      list(APPEND missing "required:${job}")
    endif()
  endforeach()
  # A package comes only through packages.sh, which ends early if a mirror is slow.
  if(text MATCHES "\n[^#\n]*(apt-get|apt install)")
    list(APPEND missing "package_limit")
  endif()
  list(REMOVE_DUPLICATES missing)
  set(${out_var} "${missing}" PARENT_SCOPE)
endfunction()
cp_missing_checks("${original}" missing)
if(missing)
  message(FATAL_ERROR "The workflow does not run: ${missing}")
endif()
# A changed text and a part of the expected answer.
set(fuzz_line "          bash .github/checks/engine-fuzz.sh --part 1/3\n")
set(guard_step "      - name: Test revision guard failure proofs\n        run: ./")
set(sanitize_step "      - if: matrix.check == 'engine-sanitize-1'\n        run: bash .github/checks/engine-sanitize.sh --part 1/4\n")
function(cp_policy_proof label from to expected)
  string(REPLACE "${from}" "${to}" mutated "${original}")
  if(mutated STREQUAL original)
    message(FATAL_ERROR "The workflow has no text for the proof ${label}")
  endif()
  cp_missing_checks("${mutated}" missing)
  if(NOT "${missing}" MATCHES "${expected}")
    message(FATAL_ERROR "A missing check is not found: ${label}: ${expected} (${missing})")
  endif()
  message(STATUS "PASS workflow check proof ${label}")
endfunction()
cp_policy_proof("no ASan" "-Mode ASan -Build native-asan" "-Mode Release -Build native-asan" "windows:.*-Mode ASan")
cp_policy_proof("no Release" "-Mode Release -Build native\n" "-Mode Debug -Build native\n" "windows:.*-Mode Release")
cp_policy_proof("no Debug" "-Mode Debug -Build native-debug" "-Mode Release -Build native-debug" "windows:.*-Mode Debug")
cp_policy_proof("Debug with a condition" "contracts for Debug\n" "contracts for Debug\n        if: runner.os == 'Linux'\n" "windows:.*-Mode Debug")
cp_policy_proof("the cache on main" "        if: github.ref != 'refs/heads/main'\n" "        if: always()\n" "cache:msvc")
cp_policy_proof("the cache without a condition" "        if: github.ref != 'refs/heads/main'\n" "" "cache:msvc")
cp_policy_proof("the macos contracts are Release" "-DCMAKE_BUILD_TYPE=Debug \"-DCMAKE_PREFIX_PATH" "-DCMAKE_BUILD_TYPE=Release \"-DCMAKE_PREFIX_PATH" "macos:-DCMAKE_BUILD_TYPE=Debug")
cp_policy_proof("the portable Release is Debug" "-B native -G Ninja \\\n            -DCMAKE_BUILD_TYPE=Release" "-B native -G Ninja \\\n            -DCMAKE_BUILD_TYPE=Debug" "mode:portable")
cp_policy_proof("no portable Debug" "if: runner.os == 'Linux'\n        run: |\n          cmake" "if: runner.os == 'Windows'\n        run: |\n          cmake" "portable:.*native-debug")
cp_policy_proof("portable Debug is Release" "-DCMAKE_BUILD_TYPE=Debug\n          cmake --build native-debug" "-DCMAKE_BUILD_TYPE=Release\n          cmake --build native-debug" "portable:-DCMAKE_BUILD_TYPE=Debug")
cp_policy_proof("guard with a condition" "${guard_step}" "      - name: Test revision guard failure proofs\n        if: matrix.mode == 'Asan2'\n        run: ./" "windows:.*revision-guard-test.ps1")
cp_policy_proof("guard is another script" "revision-guard-test.ps1" "revision-guard.ps1" "windows:.*revision-guard-test.ps1")
foreach(change IN ITEMS " || true" " || :" " | cat" " &" " && true" " --detect-only x")
  cp_policy_proof("line${change}" "${fuzz_line}" "          bash .github/checks/engine-fuzz.sh --part 1/3${change}\n" "engineering:.*engine-fuzz.sh")
endforeach()
cp_policy_proof("semicolon" "${fuzz_line}" "          bash .github/checks/engine-fuzz.sh --part 1/3; true\n" "engineering:.*engine-fuzz.sh")
foreach(line IN ITEMS "set +e" "exit 0" "trap 'exit 0' EXIT" "if false" "bash() { true" "false || true")
  cp_policy_proof("before: ${line}" "${fuzz_line}" "          ${line}\n${fuzz_line}" "status:.*engine-fuzz")
endforeach()
cp_policy_proof("continue" "${sanitize_step}" "${sanitize_step}        continue-on-error: true\n" "status:.*engine-sanitize")
cp_policy_proof("shell" "${sanitize_step}" "${sanitize_step}        shell: bash {0}\n" "status:.*engine-sanitize")
cp_policy_proof("defaults" "\njobs:\n" "\ndefaults:\n  run:\n    shell: bash {0}\njobs:\n" "defaults")
cp_policy_proof("job condition" "\n  production:\n" "\n  production:\n    if: false\n" "condition:production")
cp_policy_proof("other matrix value" "matrix.check == 'engine-sanitize-1'" "matrix.check == 'coverage'" "engineering:.*engine-sanitize.sh")
# Without one part, or with one part two times, some tests do not run.
foreach(run IN ITEMS "static.sh 2" "sanitize.sh 4" "tsan.sh --force 4" "fuzz.sh 3")
  string(REGEX REPLACE "[.].*" "" name "${run}")
  string(REGEX REPLACE "^(.*) ([0-9]+)$" "\\1;\\2" run "${run}")
  list(GET run 1 count)
  list(GET run 0 run)
  foreach(k RANGE 2 ${count})
    set(value "engine-${name}-${k}")
    # One job has the last part of both sanitizers.
    if(value MATCHES "^engine-(sanitize|tsan)-4$")
      set(value engine-sanitize-4-tsan-4)
    endif()
    cp_policy_proof("no part ${k}: ${name}" "          - ${value}\n" "" "matrix:engineering")
    cp_policy_proof("part 1 two times, not ${k}: ${name}" "engine-${run} --part ${k}/${count}" "engine-${run} --part 1/${count}" "engine-${run} --part ${k}/${count}")
  endforeach()
  cp_policy_proof("other number of parts: ${name}" "engine-${run} --part 1/${count}" "engine-${run} --part 1/9" "engine-${run} --part 1/${count}")
endforeach()
cp_policy_proof("no part 3: msvc" "          - { mode: Debug, part: 3/3 }\n" "" "matrix:msvc")
cp_policy_proof("part 1 two times: msvc" "{ mode: Release, part: 2/2 }" "{ mode: Release, part: 1/2 }" "matrix:msvc")
cp_policy_proof("other number of parts: msvc" "{ mode: Release, part: 2/2 }" "{ mode: Release, part: 2/3 }" "matrix:msvc")
cp_policy_proof("one part in each msvc job" "-Part \${{ matrix.part }}" "-Part 1/4" "msvc:.*-Part ")
cp_policy_proof("no msvc Debug" "{ mode: Debug, part" "{ mode: Release, part" "matrix:msvc")
cp_policy_proof("no part 2: macos" "Debug 1/2, Debug 2/2" "Debug 1/2" "matrix:macos")
cp_policy_proof("no macos Release" ", Release 1/1]" "]" "matrix:macos")
cp_policy_proof("no macos contracts" "if: matrix.run == 'Debug 1/2'\n        run: |" "if: matrix.run == 'Debug 1/3'\n        run: |" "macos:.*native")
cp_policy_proof("no portable macos Release" "os: [ubuntu-24.04, macos-15]" "os: [ubuntu-24.04]" "matrix:portable")
foreach(name IN ITEMS MACOS MSVC)
  string(TOLOWER "${name}" job)
  cp_policy_proof("result not tested: ${job}" "          test \"\$${name}\" = \"\$expected\"\n" "" "required:${job}")
endforeach()
cp_policy_proof("no part 2: coverage" "part: [1, 2]" "part: [1]" "matrix:measurement")
cp_policy_proof("part 1 two times: coverage" "part: [1, 2]" "part: [1, 1]" "matrix:measurement")
cp_policy_proof("one part in each coverage job" "--part \${{ matrix.part }}/2" "--part 1/2" "measurement:.*--part")
cp_policy_proof("the coverage gates run a part" "--merge evidence/coverage-parts" "--part 1" "coverage:.*--merge")
cp_policy_proof("the coverage gates do not wait" "    needs: [measurement]\n" "    needs: [reuse]\n" "parts:coverage")
cp_policy_proof("the coverage gates get other files" "pattern: engine-coverage-part-*" "pattern: engine-coverage-part-1" "parts:coverage")
cp_policy_proof("no part 4: acceptance" "part: [1, 2, 3, 4]" "part: [1, 2, 3]" "matrix:acceptance")
cp_policy_proof("part 1 in each acceptance job" "production-part \${{ matrix.part }}" "production-part 1" "acceptance:.*production-part")
cp_policy_proof("the hosted scripts of the parts do not run" "matrix.part == 4" "matrix.part == 5" "acceptance:.*parts.sh hosted")
cp_policy_proof("production does not wait" "    needs: [acceptance]\n" "    needs: [reuse]\n" "parts:production")
cp_policy_proof("production gets other files" "pattern: production-part-*" "pattern: production-part-1" "parts:production")
# The reuse of a result. A job without the proof must run, and the last job must find a
# job that did not run.
cp_policy_proof("one system is a proof" "needs.reuse.outputs.linux != needs.reuse.outputs.macos ||" "" "condition:portable")
cp_policy_proof("other job condition" "  windows:\n    needs: [reuse]\n    if: *unproved\n" "  windows:\n    needs: [reuse]\n    if: \${{ false }}\n" "condition:windows")
cp_policy_proof("two job conditions" "    if: *unproved\n    runs-on: windows-2025\n" "    if: *unproved\n    runs-on: windows-2025\n    if: \${{ false }}\n" "condition:windows")
foreach(ref IN ITEMS "github.ref != 'refs/heads/main'" "!startsWith(github.ref, 'refs/heads/integration')"
    "github.run_attempt == 1" "!startsWith(github.ref, 'refs/tags/')")
  cp_policy_proof("no complete run for ${ref}" "${ref} &&" "" "reuse_job")
endforeach()
cp_policy_proof("no complete run for a release" " &&\n      !startsWith(github.ref, 'refs/heads/release')" "" "reuse_job")
cp_policy_proof("fewer systems" "os: [ubuntu-24.04, macos-15, windows-2025]" "os: [ubuntu-24.04]" "reuse_job")
cp_policy_proof("other output" "macos: \${{ steps.decide.outputs.macos }}" "macos: \${{ steps.decide.outputs.linux }}" "reuse_job")
cp_policy_proof("all files are in the checkout" "      - *inputs\n      - name: Install Ninja\n        run: |\n          bash" "      - name: Install Ninja\n        run: |\n          bash" "reuse:authoring")
cp_policy_proof("no environment" "run: bash .github/checks/authoring.sh\n      - *environment\n" "run: bash .github/checks/authoring.sh\n" "reuse:authoring")
cp_policy_proof("the environment before the checks" "      - name: Test the optional tscircuit adapter in isolation\n        run: bash .github/checks/authoring.sh\n      - *environment\n      - *record\n" "      - *environment\n      - *record\n      - name: Test the optional tscircuit adapter in isolation\n        run: bash .github/checks/authoring.sh\n" "reuse:authoring")
cp_policy_proof("an invented environment" "name: Environment \${{ steps.environment.outputs.key }}" "name: Environment image=x" "reuse_step")
cp_policy_proof("a skipped job is a success" "test \"\$WINDOWS\" = \"\$expected\"" "test \"\$WINDOWS\" != failure" "last_job")
cp_policy_proof("one system in the last job" " &&\n            test \"\$SYSTEM_LINUX\" = \"\$SYSTEM_WINDOWS\"" "" "last_job")
foreach(kind IN ITEMS kicad schematic)
  cp_policy_proof("no local part ${kind}" "          - verify-real-${kind}\n" "" "matrix:engineering")
  cp_policy_proof("other local part ${kind}" "verify.sh local-real-${kind}" "verify.sh local-other" "engineering:.*local-real-${kind}")
endforeach()
foreach(name IN ITEMS MEASUREMENT COVERAGE ACCEPTANCE)
  string(TOLOWER "${name}" job)
  cp_policy_proof("result not tested: ${job}" "          test \"\$${name}\" = \"\$expected\"\n" "" "required:${job}")
endforeach()
cp_policy_proof("no matrix value" "          - performance\n" "" "matrix:engineering")
cp_policy_proof("comment" "run: bash .github/checks/verify.sh production-join" "run: \"\" # bash .github/checks/verify.sh production-join" "production:.*verify.sh production")
cp_policy_proof("other scope" "verify.sh local-other" "verify.sh production" "engineering:.*verify.sh local")
# The benchmark must not compare the engine with itself.
cp_policy_proof("the base is the commit itself" "github.event.pull_request.base.sha || github.event.merge_group.base_sha }}" "github.event.pull_request.base.sha || github.sha }}" "benchmark_base")
cp_policy_proof("the benchmark has a short history" "          fetch-depth: 0\n" "" "benchmark_base")
cp_policy_proof("the earlier engine is not selected" "        run: bash .github/checks/engine-before.sh engine-baseline \"\$EVENT_BASE\"\n" "        run: echo \"\$EVENT_BASE\"\n" "engineering:.*engine-before.sh")
cp_policy_proof("a failed selection passes" "engine-baseline \"\$EVENT_BASE\"\n" "engine-baseline \"\$EVENT_BASE\" || true\n" "engineering:.*engine-before.sh")
cp_policy_proof("the selection has no test" "bash .github/checks/engine-before-test.sh" "true" "engineering:.*engine-before-test.sh")
foreach(value IN ITEMS github.ref_name github.head_ref github.event.pull_request.title inputs.base)
  cp_policy_proof("${value} in a script" "engine-baseline \"\$EVENT_BASE\"\n" "engine-baseline \"\${{ ${value} }}\"\n" "expression:")
endforeach()
# The other forms of the same values. A value of the matrix is permitted.
foreach(value IN ITEMS "toJSON(github)" "GitHub['head_ref']" "github" "format('{0}', github.ref)"
    "matrix.part || github.ref" "ENV.NAME")
  cp_script_expression("echo \"\${{ ${value} }}\"\n" found)
  if(NOT found)
    message(FATAL_ERROR "The expression ${value} in a script is not found.")
  endif()
endforeach()
foreach(value IN ITEMS matrix.part "matrix['github-part']" "format('{0}-{1}', matrix.my_env, matrix.part)")
  cp_script_expression("github \${{ ${value} }} github.ref }}\n" found)
  if(found)
    message(FATAL_ERROR "The permitted expression ${value} is refused: ${found}")
  endif()
endforeach()
# Both modes have a job for each compiler on Linux.
set(engine_runs "run: [Debug 1/1, Release 1/1]")
cp_policy_proof("no Debug" "${engine_runs}" "run: [Release 1/1]" "matrix:engine")
cp_policy_proof("Release two times" "${engine_runs}" "run: [Release 1/1, Release 1/1]" "matrix:engine")
cp_policy_proof("one part of two" "${engine_runs}" "run: [Debug 1/2, Release 1/1]" "matrix:engine")
cp_policy_proof("one part in each engine job" "engine-matrix.sh \${{ matrix.run }}" "engine-matrix.sh Debug 1/2" "engine:.*engine-matrix.sh")
cp_policy_proof("result not tested" "          test \"\$WINDOWS\" = \"\$expected\"\n" "" "required:windows")
cp_policy_proof("result is changed" "WINDOWS: \${{ needs.windows.result }}" "WINDOWS: success" "required:windows")
cp_policy_proof("windows has a matrix" "    timeout-minutes: 20\n    env:\n      CANDIDATE" "    timeout-minutes: 20\n    strategy:\n      matrix:\n        mode: []\n    env:\n      CANDIDATE" "matrix:windows")
set(parts_step "      - name: Run the hosted scripts of engine/parts\n")
foreach(name IN ITEMS "production-parts" "production_parts" "\"parts2\"")
  cp_policy_proof("new job ${name}" "${parts_step}" "  ${name}:\n    runs-on: ubuntu-24.04\n    steps:\n${parts_step}" "unknown_job:${name}")
endforeach()
cp_policy_proof("condition after the steps" "\n  authoring:\n" "\n    if: false\n  authoring:\n" "condition:production")
set(last_step "      - name: Reject failure, cancellation or skipped jobs\n")
foreach(key IN ITEMS "if: false" "continue-on-error: true" "shell: bash {0}")
  cp_policy_proof("last step ${key}" "${last_step}" "${last_step}        ${key}\n" "last_job")
endforeach()
set(last_line "          test \"\$PORTABLE\" = \"\$expected\"\n")
foreach(line IN ITEMS "set +e" "exit 0")
  cp_policy_proof("last step ${line}" "${last_line}" "          ${line}\n${last_line}" "last_job")
endforeach()
cp_policy_proof("last job condition" "    if: always()\n    runs-on" "    if: success()\n    runs-on" "last_job")
cp_policy_proof("other package call" "bash .github/checks/packages.sh ninja-build jq" "sudo apt-get install -y ninja-build jq" "package_limit")
foreach(proof "roundtrip.c|removed.c|roundtrip.c"
    "installed_roundtrip_integrity |removed |installed_roundtrip_integrity"
    "CTEST_PARALLEL_LEVEL=3 ||parallel_level"
    "parts.sh not-run|parts.sh list|parts_not_run"
    "if ! bash .github/checks/parts.sh not-run|# if ! bash .github/checks/parts.sh not-run|parts_not_run"
    "bash .github/checks/parts.sh not-run|true # bash .github/checks/parts.sh not-run|parts_not_run")
  string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)$" ignored "${proof}")
  string(REPLACE "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}" mutated "${original}")
  set(expected_gap "${CMAKE_MATCH_3}")
  cp_hosted_list_gaps("${mutated}" 1 CP_MANDATORY_CASES_POSIX_SYNTHETIC gaps)
  if(NOT gaps STREQUAL expected_gap)
    message(FATAL_ERROR "A gap in the hosted lists is not found: ${expected_gap} (${gaps})")
  endif()
  message(STATUS "PASS hosted list proof ${expected_gap}")
endforeach()

if(NOT proof_ok)
  message(FATAL_ERROR "Workflow policy failure proofs failed; see ${base}")
endif()
file(WRITE "${base}/proofs.json" "{\"ok\":true,\"cases\":[${proof_cases}]}\n")
message(STATUS "PASS unit_workflow_policy: ${base}/proofs.json")
