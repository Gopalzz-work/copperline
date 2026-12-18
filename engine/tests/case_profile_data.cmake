# Exercise the versioned KiCad tested-build profile data loader.
# A compatible build patch is added by profile data only; malformed data fails.

if(NOT DEFINED MODULE OR "${MODULE}" STREQUAL ""
   OR NOT DEFINED DEFAULT_PROFILE OR "${DEFAULT_PROFILE}" STREQUAL ""
   OR NOT DEFINED WORK OR "${WORK}" STREQUAL "")
  message(FATAL_ERROR "MODULE, DEFAULT_PROFILE and WORK are required")
endif()
include("${MODULE}")

set(base "${WORK}/profile-data")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

set(official "e432beac2668303194ba2040274f9e5efe773fc0")
set(ubuntu "0000000000000000000000000000000000000000")
set(candidate "abcdef0123456789abcdef0123456789abcdef01")

function(cp_read path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "Missing file: ${path}")
  endif()
  file(READ "${path}" content)
  set(${out_var} "${content}" PARENT_SCOPE)
endfunction()

function(cp_assert_eq actual expected label)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "${label}: expected '${expected}', got '${actual}'")
  endif()
endfunction()

function(cp_assert_contains file needle label)
  cp_read("${file}" text)
  string(FIND "${text}" "${needle}" index)
  if(index EQUAL -1)
    message(FATAL_ERROR "${label}: '${file}' does not contain '${needle}'")
  endif()
endfunction()

set(default_header "${base}/generated/default.h")
copperline_load_build_profile("${DEFAULT_PROFILE}" version builds
  "${default_header}")
cp_assert_eq("${version}" "10.0.8" "default profile version")
list(LENGTH builds build_count)
cp_assert_eq("${build_count}" "2" "default profile build count")
list(FIND builds "${official}" official_index)
if(official_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the official build")
endif()
list(FIND builds "${ubuntu}" ubuntu_index)
if(ubuntu_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the Ubuntu package build")
endif()
cp_assert_contains("${default_header}" "#define COPPERLINE_TESTED_VERSION \"10.0.8\""
  "generated version macro")
cp_assert_contains("${default_header}" "#define COPPERLINE_TESTED_BUILD_COUNT 2U"
  "generated count macro")
cp_assert_contains("${default_header}" "\"${official}\"" "generated official build")
cp_assert_contains("${default_header}" "\"${ubuntu}\"" "generated Ubuntu build")

set(candidate_profile "${base}/candidate.json")
file(WRITE "${candidate_profile}" "{
  \"schema\": \"copperline.kicad-builds.v1\",
  \"adapter\": \"kicad\",
  \"profile_id\": \"kicad-10\",
  \"version\": \"10.0.8\",
  \"builds\": [
    \"${official}\",
    \"${ubuntu}\",
    \"${candidate}\"
  ]
}
")
set(candidate_header "${base}/generated/candidate.h")
copperline_load_build_profile("${candidate_profile}" c_version c_builds
  "${candidate_header}")
cp_assert_eq("${c_version}" "10.0.8" "candidate profile version")
list(LENGTH c_builds c_count)
cp_assert_eq("${c_count}" "3" "candidate profile build count")
list(FIND c_builds "${candidate}" candidate_index)
if(candidate_index EQUAL -1)
  message(FATAL_ERROR "candidate profile data did not add the compatible commit")
endif()
cp_assert_contains("${candidate_header}"
  "#define COPPERLINE_TESTED_BUILD_COUNT 3U" "candidate generated count")
cp_assert_contains("${candidate_header}" "\"${candidate}\""
  "candidate generated commit")

# Uppercase data is normalized to lowercase, but duplicates still fail.
set(upper_profile "${base}/uppercase.json")
string(TOUPPER "${candidate}" upper_candidate)
file(WRITE "${upper_profile}" "{
  \"schema\": \"copperline.kicad-builds.v1\",
  \"adapter\": \"kicad\",
  \"profile_id\": \"kicad-10\",
  \"version\": \"10.0.8\",
  \"builds\": [\"${upper_candidate}\"]
}
")
copperline_load_build_profile("${upper_profile}" u_version u_builds
  "${base}/generated/upper.h")
cp_assert_eq("${u_builds}" "${candidate}" "uppercase commit normalization")

set(helper "${base}/profile-helper.cmake")
file(WRITE "${helper}" "if(NOT DEFINED MODULE OR NOT DEFINED PROFILE)
  message(FATAL_ERROR \"missing helper input\")
endif()
include(\"\${MODULE}\")
copperline_load_build_profile(\"\${PROFILE}\" v b \"\${HEADER}\")
message(STATUS \"profile loaded: \${v} \${b}\")
")

function(cp_expect_profile_fail name expected_token json_text)
  set(profile "${base}/${name}.json")
  set(header "${base}/generated/${name}.h")
  if(NOT "${json_text}" STREQUAL "__MISSING_FILE__")
    file(WRITE "${profile}" "${json_text}")
  else()
    set(profile "${base}/missing-${name}.json")
  endif()
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DMODULE=${MODULE}"
      "-DPROFILE=${profile}"
      "-DHEADER=${header}"
      -P "${helper}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  if(result EQUAL 0)
    message(FATAL_ERROR "${name}: malformed profile data was accepted")
  endif()
  string(FIND "${output}${error}" "${expected_token}" token_index)
  if(token_index EQUAL -1)
    message(FATAL_ERROR
      "${name}: expected '${expected_token}' in failure:\n${output}\n${error}")
  endif()
  if(EXISTS "${header}")
    message(FATAL_ERROR "${name}: failed profile wrote generated header")
  endif()
endfunction()

set(valid_prefix "{
  \"schema\": \"copperline.kicad-builds.v1\",
  \"adapter\": \"kicad\",
  \"profile_id\": \"kicad-10\",
  \"version\": \"10.0.8\",
  \"builds\": [\"${official}\"]
}
")
cp_expect_profile_fail(missing "missing_file" "__MISSING_FILE__")
cp_expect_profile_fail(malformed "invalid_json" "{")
cp_expect_profile_fail(missing_schema "schema"
  "{\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\"]}")
cp_expect_profile_fail(wrong_schema "schema"
  "{\"schema\":\"wrong\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\"]}")
cp_expect_profile_fail(wrong_adapter "adapter"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"other\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\"]}")
cp_expect_profile_fail(wrong_profile "profile_id"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-9\",\"version\":\"10.0.8\",\"builds\":[\"${official}\"]}")
cp_expect_profile_fail(bad_version "version"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0\",\"builds\":[\"${official}\"]}")
cp_expect_profile_fail(non_array_builds "builds"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":\"${official}\"}")
cp_expect_profile_fail(empty_builds "empty"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[]}")
cp_expect_profile_fail(non_string_build "commit"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[7]}")
cp_expect_profile_fail(short_build "commit"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"1234\"]}")
cp_expect_profile_fail(short_39_build "commit"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"e432beac2668303194ba2040274f9e5efe773fc\"]}")
cp_expect_profile_fail(long_41_build "commit"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"e432beac2668303194ba2040274f9e5efe773fc00\"]}")
cp_expect_profile_fail(nonhex_build "commit"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz\"]}")
cp_expect_profile_fail(duplicate_build "duplicate"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\",\"${official}\"]}")
cp_expect_profile_fail(duplicate_ci "duplicate"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\",\"${ubuntu}\",\"${official}\"]}")

message(STATUS "PASS unit_profile_data")
