# The record of a package, the plan of the test access and the profile: a
# document that is not complete is refused, and its reason names the item.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-documents")
set(p "${base}/package")
cp_fab_package("${p}")
file(READ "${fab_fixture}/mini/copperline-package.json" record)
set(good_file "\"path\": \"fab-mini-bom.csv\"")
set(item "{\"check\": \"npth_hole_tolerance\", \"reason\": \"The process does not state it.\", \"evidence\": \"Fixture\"}")

# An exception is only counted. It changes no result.
string(REPLACE "\"exceptions\": []" "\"exceptions\": [${item}]" text "${record}")
file(WRITE "${p}/copperline-package.json" "${text}")
cp_fab_check(3 "exception" "${p}" --board "${fab_board}")
cp_fab_expect_state("${report}" "record" "pass" "exception")
cp_fab_expect_state("${report}" "npth_hole_tolerance" "not_checked" "exception")
cp_json_assert_eq("${report}" "1" "exception" "exceptions")

foreach(change
    "\"exceptions\": []|\"exceptions\": [{\"check\": \"x\", \"reason\": \"y\"}]"
    "\"exceptions\": []|\"exceptions\": [{\"check\": \"x\", \"why\": \"y\"}]"
    "\"exceptions\": []|\"exceptions\": 1"
    "\"exceptions\": []|\"other\": []"
    "\"tools\"|\"tool\""
    "\"board\"|\"boards\""
    "\"files\"|\"file\""
    "\"sha256\"|\"sha1\""
    "${good_file}|\"path\": 1"
    "${good_file}|\"path\": \"\""
    "copperline.fab-package.v1|copperline.fab-package.v9")
  string(REPLACE "[" "<" change "${change}")
  string(REPLACE "]" ">" change "${change}")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  foreach(name old new)
    string(REPLACE "<" "[" ${name} "${${name}}")
    string(REPLACE ">" "]" ${name} "${${name}}")
  endforeach()
  file(WRITE "${p}/copperline-package.json" "${record}")
  cp_fab_change("${p}/copperline-package.json" "${old}" "${new}")
  cp_fab_check(3 "record with ${new}" "${p}" --board "${fab_board}")
  cp_fab_expect_failure("${report}" "record" "unreadable_file" "copperline-package.json" ""
    "record with ${new}")
endforeach()
cp_fab_package("${p}")

foreach(change
    "\"probe_diameter\": 1|\"probe_diameter\": 0"
    "\"probe_diameter\": 1|\"probe_diameter\": \"1\""
    "\"method\": \"other\"|\"method\": \"none\""
    "\"net\": \"SIG\"|\"net\": \"\""
    "\"net\": \"SIG\"|\"name\": \"SIG\""
    "\"nets\"|\"net\""
    "copperline.test-access.v1|copperline.test-access.v2")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  file(COPY_FILE "${fab_fixture}/access.json" "${base}/access.json")
  cp_fab_change("${base}/access.json" "${old}" "${new}")
  cp_fab_expect_error("invalid_document" "plan with ${new}" check package "${p}"
    --profile "${fab_jlcpcb}" --access "${base}/access.json")
endforeach()

# A net that the package does not have has no access, whatever its method is.
foreach(change "LED_A|LED_X" "SIG|SIX")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  file(COPY_FILE "${fab_fixture}/access.json" "${base}/access.json")
  cp_fab_change("${base}/access.json" "\"net\": \"${old}\"" "\"net\": \"${new}\"")
  cp_fab_check(3 "unknown net" "${p}" --access "${base}/access.json")
  cp_fab_expect_failure("${report}" "test_access" "no_test_access" "${new}" "" "unknown net ${new}")
endforeach()

# A smaller pad than the probe is no access.
file(COPY_FILE "${fab_fixture}/access.json" "${base}/access.json")
cp_fab_change("${base}/access.json" "\"probe_diameter\": 1" "\"probe_diameter\": 2.5")
cp_fab_check(3 "large probe" "${p}" --access "${base}/access.json")
cp_fab_expect_failure("${report}" "test_access" "no_test_access" "SIG" "" "large probe")
# The names of the files fill the memory for names, so there is no place for the
# net of the plan. A pad without a net is then not a pad of that net.
cp_fab_package("${base}/full")
set(pad "%TA.AperFunction,TestPad*%\n%ADD99C,1.5*%\n%TD*%\nD99*\nX27000000Y-4000000D03*\n")
cp_fab_draw("${base}/full/fab-mini-F_Cu.gtl" "${pad}")
cp_fab_draw("${base}/full/fab-mini-F_Mask.gts" "${pad}")
string(REPEAT "N" 242 long)
set(text "")
foreach(i RANGE 100 332)
  string(APPEND text "%TO.C,${long}${i}@*%\n")
endforeach()
set(names "")
foreach(i RANGE 100 171)
  string(REPLACE "@" "@${i}" row "${text}")
  string(APPEND names "${row}")
endforeach()
cp_fab_draw("${base}/full/fab-mini-B_Paste.gbp" "${names}")
set(net "${long}")
file(WRITE "${base}/plan.json" "{\"schema\":\"copperline.test-access.v1\",\"probe_diameter\":1,"
  "\"nets\":[{\"net\":\"${net}\",\"method\":\"probe\"}]}")
cp_fab_check(3 "no place for a name" "${base}/full" --access "${base}/plan.json")
cp_fab_expect_state("${report}" "files" "pass" "no place for a name")
cp_fab_expect_reason("${report}" "test_access" "limit_reached" "names" "no place for a name")
# Without the mask files, the access is not known.
file(REMOVE "${p}/fab-mini-F_Mask.gts" "${p}/fab-mini-B_Mask.gbs")
cp_fab_check(3 "no masks" "${p}" --access "${fab_fixture}/access.json")
cp_fab_expect_state("${report}" "test_access" "not_checked" "no masks")

# The lists of a profile: an item two times, and an item that is not complete.
file(READ "${fab_jlcpcb}" text)
foreach(list sources boards limits)
  string(JSON count LENGTH "${text}" "${list}")
  string(JSON first GET "${text}" "${list}" 0)
  string(JSON bad SET "${text}" "${list}" ${count} "${first}")
  file(WRITE "${base}/bad.json" "${bad}")
  cp_fab_expect_error("invalid_document" "two ${list}" check fab-profile "${base}/bad.json")
  string(JSON bad SET "${text}" "${list}" ${count} "1")
  file(WRITE "${base}/bad.json" "${bad}")
  cp_fab_expect_error("invalid_document" "number in ${list}" check fab-profile "${base}/bad.json")
  string(JSON bad SET "${text}" "${list}" "{}")
  file(WRITE "${base}/bad.json" "${bad}")
  cp_fab_expect_error("invalid_document" "no list ${list}" check fab-profile "${base}/bad.json")
endforeach()
file(WRITE "${base}/bad.json" "{\"schema\":\"copperline.fab-profile.v1\",\"schema\":\"x\"}")
cp_fab_expect_error("invalid_document" "member two times" check fab-profile "${base}/bad.json")
message(STATUS "PASS installed_fab_documents")
