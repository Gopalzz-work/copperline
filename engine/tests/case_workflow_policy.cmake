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

if(NOT proof_ok)
  message(FATAL_ERROR "Workflow policy failure proofs failed; see ${base}")
endif()
file(WRITE "${base}/proofs.json" "{\"ok\":true,\"cases\":[${proof_cases}]}\n")
message(STATUS "PASS unit_workflow_policy: ${base}/proofs.json")
