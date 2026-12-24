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
set(expected_jobs "portable,engine,windows,engineering,production,authoring")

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
set(needs_all "needs: [portable, engine, windows, engineering, production, authoring]")
string(FIND "${original}" "${needs_all}" needs_found)
if(needs_found EQUAL -1)
  message(FATAL_ERROR "Cannot locate the aggregate needs list for mutation")
endif()
foreach(job IN ITEMS engine authoring)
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
function(cp_missing_checks text out_var)
  string(REGEX REPLACE "(^|[ \t\n])#[^\n]*" "\\1" text "${text}")
  set(missing "")
  if(NOT text MATCHES "\n  engineering:\n.*verify[.]sh local\n.*\n  production:\n")
    list(APPEND missing "verify_local")
  endif()
  if(NOT text MATCHES "\n  production:\n.*verify[.]sh production\n.*\n  authoring:\n")
    list(APPEND missing "verify_production")
  endif()
  foreach(check IN ITEMS verify engine-static engine-sanitize engine-tsan
      engine-coverage engine-fuzz engine-qualify coverage fuzz performance simulate
      engine-handoff)
    if(NOT text MATCHES "\n          - ${check}\n"
        OR NOT text MATCHES "if: [^\n]*matrix.check == '${check}'")
      list(APPEND missing "${check}")
    endif()
  endforeach()
  foreach(script IN ITEMS engine-static engine-sanitize engine-tsan engine-tsan-test
      engine-coverage engine-fuzz engine-fuzz-test engine-qualify coverage fuzz
      simulate engine-handoff engine-matrix packages-test verify-diagnostics-test
      revision-guard-test authoring)
    if(NOT text MATCHES "bash [.]github/checks/${script}[.]sh")
      list(APPEND missing "${script}.sh")
    endif()
  endforeach()
  foreach(script IN ITEMS revision-guard-test revision-guard-wrapper-test msvc
      msvc-engine kicad)
    if(NOT text MATCHES "/[.]github/checks/${script}[.]ps1")
      list(APPEND missing "${script}.ps1")
    endif()
  endforeach()
  if(text MATCHES "apt-get|apt install")
    list(APPEND missing "package_limit")
  endif()
  set(${out_var} "${missing}" PARENT_SCOPE)
endfunction()
cp_missing_checks("${original}" missing)
if(missing)
  message(FATAL_ERROR "The workflow does not run: ${missing}")
endif()
foreach(proof "verify.sh local|verify.sh production|verify_local"
    "verify.sh production|verify.sh local|verify_production"
    "bash .github/checks/verify.sh production|# bash .github/checks/verify.sh production|verify_production"
    "          - engine-static\n||engine-static"
    "bash .github/checks/engine-sanitize.sh|true|engine-sanitize.sh"
    "./.github/checks/revision-guard-test.ps1|true|revision-guard-test.ps1"
    "bash .github/checks/packages.sh ninja-build jq|sudo apt-get install -y ninja-build jq|package_limit")
  string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)$" ignored "${proof}")
  set(expected_gap "${CMAKE_MATCH_3}")
  string(REPLACE "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}" mutated "${original}")
  cp_missing_checks("${mutated}" missing)
  if(NOT missing STREQUAL expected_gap)
    message(FATAL_ERROR "A missing check is not found: ${expected_gap} (${missing})")
  endif()
  message(STATUS "PASS workflow check proof ${expected_gap}")
endforeach()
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
