include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/limits")
cp_make_empty("${base}")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")

cp_prepare_project("${base}/nested")
string(REPEAT "(" 40 open)
string(REPEAT ")" 40 close)
file(WRITE "${base}/nested/inspect-mini.kicad_sch"
  "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n(x ${open}${close})\n)\n")
cp_snapshot("${base}/nested" nested_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out1 err1 res1
  inspect "${base}/nested")
cp_expect_error("${res1}" "${out1}" "2" "invalid_input" "limit_exceeded"
  "excessive nesting")
cp_snapshot("${base}/nested" nested_after)
cp_assert_unchanged("${nested_before}" "${nested_after}" "nesting preservation")

cp_prepare_project("${base}/oversized")
string(REPEAT " " 140000 padding)
file(APPEND "${base}/oversized/inspect-mini.kicad_sch" "${padding}")
cp_snapshot("${base}/oversized" over_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/oversized")
cp_expect_error("${res2}" "${out2}" "2" "invalid_input" "limit_exceeded"
  "oversized sheet")
cp_snapshot("${base}/oversized" over_after)
cp_assert_unchanged("${over_before}" "${over_after}" "oversized preservation")

cp_prepare_project("${base}/many-parts")
set(content "(kicad_sch (version 20260306) (uuid \"11111111-1111-4111-8111-111111111111\")\n")
foreach(i RANGE 1 130)
  string(APPEND content
    "(symbol (lib_id \"Device:R\") (property \"Reference\" \"R${i}\") (property \"Value\" \"1k\") (uuid \"u${i}\"))\n")
endforeach()
string(APPEND content ")\n")
file(WRITE "${base}/many-parts/inspect-mini.kicad_sch" "${content}")
cp_snapshot("${base}/many-parts" parts_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/many-parts")
cp_expect_error("${res3}" "${out3}" "2" "invalid_input" "limit_exceeded"
  "too many parts")
cp_snapshot("${base}/many-parts" parts_after)
cp_assert_unchanged("${parts_before}" "${parts_after}" "parts limit preservation")
message(STATUS "PASS installed_limits")
