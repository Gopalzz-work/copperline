# Exercise the versioned KiCad tested-build profile data loader.
# A compatible build patch is added by profile data only; malformed data fails.

cmake_policy(SET CMP0054 NEW)
if(NOT DEFINED MODULE OR "${MODULE}" STREQUAL ""
   OR NOT DEFINED DEFAULT_PROFILE OR "${DEFAULT_PROFILE}" STREQUAL ""
   OR NOT DEFINED WORK OR "${WORK}" STREQUAL "")
  message(FATAL_ERROR "MODULE, DEFAULT_PROFILE and WORK are required")
endif()
include("${MODULE}")

set(base "${WORK}/profile-data")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

set(official "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
set(ubuntu "0000000000000000000000000000000000000000")
set(candidate "")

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
if(NOT version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR "default profile version is not X.Y.Z: '${version}'")
endif()
list(LENGTH builds build_count)
if(build_count LESS 2)
  message(FATAL_ERROR
    "default profile lost required tested builds: got ${build_count}")
endif()
list(FIND builds "${official}" official_index)
if(official_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the official build")
endif()
list(FIND builds "${ubuntu}" ubuntu_index)
if(ubuntu_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the Ubuntu package build")
endif()
cp_assert_contains("${default_header}" "#define COPPERLINE_TESTED_VERSION \"${version}\""
  "generated version macro")
# The compiled list also has the older releases of the default profile.
cp_read("${DEFAULT_PROFILE}" default_text)
set(default_total "${build_count}")
string(JSON earlier_count ERROR_VARIABLE earlier_error
  LENGTH "${default_text}" "earlier")
if(earlier_error STREQUAL "NOTFOUND" AND earlier_count GREATER 0)
  math(EXPR earlier_last "${earlier_count}-1")
  foreach(index RANGE 0 ${earlier_last})
    string(JSON earlier_version GET "${default_text}" "earlier" ${index} "version")
    string(JSON earlier_builds LENGTH "${default_text}" "earlier" ${index} "builds")
    math(EXPR default_total "${default_total}+${earlier_builds}")
    cp_assert_contains("${default_header}" "{\"${earlier_version}\", \""
      "default generated older release")
  endforeach()
endif()
cp_assert_contains("${default_header}"
  "#define COPPERLINE_TESTED_BUILD_COUNT ${default_total}U"
  "generated count macro")
foreach(commit IN LISTS builds)
  cp_assert_contains("${default_header}" "\"${commit}\""
    "generated build ${commit}")
endforeach()

# Pick reviewed data values that do not collide with commits already listed.
foreach(suffix 01 02 03 04 05 06 07 08)
  set(try "abcdef0123456789abcdef0123456789abcdef${suffix}")
  list(FIND builds "${try}" existing)
  if(existing EQUAL -1)
    set(candidate "${try}")
    break()
  endif()
endforeach()
if(candidate STREQUAL "")
  message(FATAL_ERROR "no unused candidate commit available")
endif()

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

# A reviewed compatible patch can join the tested build list by profile data
# alone: load a copy of the real default profile with one additional commit.
set(growth_commit "")
foreach(suffix 01 02 03 04 05 06 07 08)
  set(try "fedcba9876543210fedcba9876543210fedcba${suffix}")
  list(FIND builds "${try}" existing)
  if(existing EQUAL -1 AND NOT try STREQUAL candidate)
    set(growth_commit "${try}")
    break()
  endif()
endforeach()
if(growth_commit STREQUAL "")
  message(FATAL_ERROR "no unused growth commit available")
endif()
set(grown_builds_json "")
foreach(commit IN LISTS builds)
  if(grown_builds_json STREQUAL "")
    set(grown_builds_json "\"${commit}\"")
  else()
    set(grown_builds_json "${grown_builds_json},\"${commit}\"")
  endif()
endforeach()
set(grown_builds_json "${grown_builds_json},\"${growth_commit}\"")
set(grown_profile "${base}/grown-default.json")
file(WRITE "${grown_profile}" "{
  \"schema\": \"copperline.kicad-builds.v1\",
  \"adapter\": \"kicad\",
  \"profile_id\": \"kicad-10\",
  \"version\": \"${version}\",
  \"builds\": [${grown_builds_json}]
}
")
set(grown_header "${base}/generated/grown-default.h")
copperline_load_build_profile("${grown_profile}" grown_version grown_builds
  "${grown_header}")
cp_assert_eq("${grown_version}" "${version}" "grown profile version")
list(LENGTH grown_builds grown_count)
math(EXPR expected_grown_count "${build_count}+1")
cp_assert_eq("${grown_count}" "${expected_grown_count}"
  "grown profile build count")
foreach(commit IN LISTS builds)
  list(FIND grown_builds "${commit}" grown_index)
  if(grown_index EQUAL -1)
    message(FATAL_ERROR "grown default profile lost build ${commit}")
  endif()
endforeach()
list(FIND grown_builds "${growth_commit}" growth_index)
if(growth_index EQUAL -1)
  message(FATAL_ERROR "grown default profile did not add ${growth_commit}")
endif()
cp_assert_contains("${grown_header}"
  "#define COPPERLINE_TESTED_VERSION \"${grown_version}\""
  "grown generated version")
cp_assert_contains("${grown_header}"
  "#define COPPERLINE_TESTED_BUILD_COUNT ${expected_grown_count}U"
  "grown generated count")
foreach(commit IN LISTS grown_builds)
  cp_assert_contains("${grown_header}" "\"${commit}\""
    "grown generated build ${commit}")
endforeach()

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
string(TOUPPER "${official}" official_upper)
cp_expect_profile_fail(duplicate_ci "duplicate"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official}\",\"${ubuntu}\",\"${official_upper}\"]}")
cp_expect_profile_fail(duplicate_ci_reversed "duplicate"
  "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.8\",\"builds\":[\"${official_upper}\",\"${ubuntu}\",\"${official}\"]}")

# An upgrade needs an older release and a newer one. Packages of two releases can
# have the same commit text.
set(two_profile "${base}/two.json")
set(two_head "{\"schema\":\"copperline.kicad-builds.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"version\":\"10.0.10\",\"builds\":[\"${ubuntu}\"]")
file(WRITE "${two_profile}" "${two_head},\"earlier\":[{\"version\":\"10.0.9\",\"builds\":[\"${ubuntu}\",\"${official}\"]}]}")
copperline_load_build_profile("${two_profile}" t_version t_builds
  "${base}/generated/two.h")
cp_assert_eq("${t_version}" "10.0.10" "two releases: newest version")
cp_assert_eq("${t_builds}" "${ubuntu}" "two releases: builds of the newest")
cp_assert_contains("${base}/generated/two.h"
  "#define COPPERLINE_TESTED_BUILD_COUNT 3U" "two releases: count")
cp_assert_contains("${base}/generated/two.h" "{\"10.0.9\", \"${official}\"}"
  "two releases: older build")
cp_assert_contains("${base}/generated/two.h" "{\"10.0.10\", \"${ubuntu}\"}"
  "two releases: newer build")
cp_expect_profile_fail(earlier_type "invalid_earlier" "${two_head},\"earlier\":7}")
cp_expect_profile_fail(earlier_newer "invalid_earlier_version"
  "${two_head},\"earlier\":[{\"version\":\"10.0.11\",\"builds\":[\"${ubuntu}\"]}]}")
cp_expect_profile_fail(earlier_equal "invalid_earlier_version"
  "${two_head},\"earlier\":[{\"version\":\"10.0.10\",\"builds\":[\"${official}\"]}]}")
cp_expect_profile_fail(earlier_twice "invalid_earlier_version"
  "${two_head},\"earlier\":[{\"version\":\"10.0.9\",\"builds\":[\"${ubuntu}\"]},{\"version\":\"10.0.9\",\"builds\":[\"${official}\"]}]}")
cp_expect_profile_fail(earlier_no_version "invalid_earlier_version"
  "${two_head},\"earlier\":[{\"builds\":[\"${ubuntu}\"]}]}")
cp_expect_profile_fail(earlier_no_builds "invalid_builds"
  "${two_head},\"earlier\":[{\"version\":\"10.0.9\"}]}")

message(STATUS "PASS unit_profile_data")
