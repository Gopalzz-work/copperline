# The part of installed_upgrade for U3 of #76: a newer KiCad saved the project
# before Copperline upgraded it. The report names the files and has both choices,
# the way back opens the last good revision, and no file changes. The script uses
# the two stubs and the function install of case_upgrade.cmake.
cmake_policy(SET CMP0054 NEW)
set(newer_base "${base}/newer")
set(good "${newer_base}/good")
set(amp "${newer_base}/amp")
set(tools "")

# KiCad writes these three lines one after the other.
function(save_newer file generator version)
  file(READ "${file}" text)
  string(REGEX REPLACE "\\(version [0-9]+\\)([ \n\t]*)\\(generator [^)]*\\)([ \n\t]*)\\(generator_version [^)]*\\)"
    "(version 29990101)\\1(generator \"${generator}\")\\2(generator_version \"${version}\")"
    edited "${text}")
  if("${edited}" STREQUAL "${text}")
    cp_fail("newer ${file}: no version was found")
  endif()
  file(WRITE "${file}" "${edited}")
endfunction()

# The last good revision, and the project after the newer KiCad saved one sheet.
function(fresh_newer)
  file(REMOVE_RECURSE "${newer_base}")
  file(MAKE_DIRECTORY "${newer_base}")
  file(COPY "${source}/project/" DESTINATION "${good}")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${good}/copperline-toolchain.json")
  cp_schem_edit("${good}/copperline-toolchain.json" "10.0.8" "10.0.4")
  cp_schem_edit("${good}/copperline-toolchain.json"
    "e432beac2668303194ba2040274f9e5efe773fc0" "${commit}")
  file(COPY "${good}/" DESTINATION "${amp}")
  save_newer("${amp}/bias.kicad_sch" eeschema 99.1)
endfunction()

# No command here changes a file of the user.
function(newer label status reason state)
  set(paths "${base}/empty")
  foreach(name IN LISTS tools)
    string(APPEND paths "${CP_PATH_SEP}${base}/${name}/bin")
  endforeach()
  string(REPLACE ";" "\\;" path_env "PATH=${paths}")
  cp_snapshot("${newer_base}" before)
  cp_run("${newer_base}" out err result "${CMAKE_COMMAND}" -E env
    "${path_env}" "ProgramFiles=${base}/empty" "TMPDIR=${base}/tmp"
    "TMP=${base}/tmp" "TEMP=${base}/tmp" "KICAD_CLI=" "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS=" "${UPGRADE_CLI}" upgrade ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_snapshot("${newer_base}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  cp_json_assert_eq("${out}" "copperline.upgrade.v1" "${label}" schema)
  if("${reason}" STREQUAL "")
    cp_json_assert_type("${out}" NULL "${label}: error" error)
  else()
    cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
    cp_json_assert_off("${out}" "${label}: ok" ok)
  endif()
  if("${state}" STREQUAL "")
    cp_json_assert_type("${out}" NULL "${label}: state" state)
  else()
    cp_json_assert_eq("${out}" "${state}" "${label}: state" state)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(count_is label expected)
  cp_json_length("${out}" count saved_by_newer_kicad ${ARGN})
  cp_assert_eq("${count}" "${expected}" "${label}")
endfunction()

install(old 10.0.4 "${commit}")
install(new 10.0.30 "${commit}")

# 1. The explanation needs no KiCad, because the installer of the newer one can
# have removed the old one.
fresh_newer()
newer("explain" 4 saved_by_newer_kicad newer_project amp)
cp_json_assert_match("${out}" "KiCad 99.1 saved bias.kicad_sch. .*up to KiCad 10.0.30" "explain" summary)
cp_json_assert_match("${out}" "Keep the new files.*go back to the last good revision" "explain" summary)
cp_json_assert_eq("${out}" "99.1" "explain" saved_by_newer_kicad kicad)
cp_json_assert_eq("${out}" "10.0.30" "explain" saved_by_newer_kicad supported_kicad)
cp_json_assert_eq("${out}" "1" "explain" saved_by_newer_kicad total)
cp_json_assert_eq("${out}" "bias.kicad_sch" "explain" saved_by_newer_kicad files 0 file)
cp_json_assert_eq("${out}" "schematic" "explain" saved_by_newer_kicad files 0 kind)
cp_json_assert_eq("${out}" "29990101" "explain" saved_by_newer_kicad files 0 format)
count_is("explain: choices" 2 choices)
cp_json_assert_eq("${out}" "keep_new_files" "explain" saved_by_newer_kicad choices 0 choice)
cp_json_assert_off("${out}" "explain" saved_by_newer_kicad choices 0 available)
cp_json_assert_eq("${out}" "last_good_revision" "explain" saved_by_newer_kicad choices 1 choice)
cp_json_assert_on("${out}" "explain" saved_by_newer_kicad choices 1 available)
string(JSON back GET "${out}" back)
cp_assert_eq("${back}"
  "copperline upgrade amp --back --from <directory of the last good revision>" "explain: back")
cp_json_assert_eq("${out}" "${back}" "explain" saved_by_newer_kicad choices 1 command)
cp_json_assert_type("${out}" NULL "explain" next)
string(JSON kind ERROR_VARIABLE missing TYPE "${out}" installed)
cp_assert_eq("${kind}" "installed-NOTFOUND" "explain: no list of installed builds without a search")
set(tools "new;old")
newer("explain with KiCad" 4 saved_by_newer_kicad newer_project amp)
newer("a target does not help" 4 saved_by_newer_kicad newer_project amp --to 10.0.30)

# 2. The way back opens the last good revision with its own KiCad.
newer("return" 0 "" original_ready amp --back --from good)
cp_json_assert_eq("${out}" "10.0.4" "return" source_toolchain version)
cp_json_assert_on("${out}" "return" source_toolchain installed)
cp_json_assert_match("${out}" "/good$" "return" original)
cp_json_assert_match("${out}" "/amp$" "return" directory)
cp_json_assert_match("${out}" "last good revision is complete" "return" summary)
cp_json_assert_match("${out}" "work that was done there is not in this revision" "return" summary)
cp_json_assert_eq("${out}" "bias.kicad_sch" "return" saved_by_newer_kicad files 0 file)
string(JSON kind ERROR_VARIABLE missing TYPE "${out}" newer_copy_has_edits)
cp_assert_eq("${kind}" "newer_copy_has_edits-NOTFOUND" "return: edits are not compared")
set(tools new)
newer("return without the KiCad" 7 original_not_installed "" amp --back --from good)
set(tools "new;old")
file(REMOVE "${good}/copperline-toolchain.json")
newer("return without a record" 0 "" original_ready amp --back --from good)
cp_json_assert_match("${out}" "no recorded KiCad" "return without a record" summary)

# 3. A directory that is not a good revision of this project.
fresh_newer()
newer("the project itself" 2 same_directory "" amp --back --from amp)
newer("no directory" 2 "missing_project" "" amp --back --from none)
file(COPY "${amp}/" DESTINATION "${newer_base}/late")
newer("a newer revision" 4 newer_revision "" amp --back --from late)
file(READ "${good}/dual-follower.kicad_sch" text)
string(REGEX MATCH "\\(uuid [^)]*\\)" uuid "${text}")
string(REPLACE "${uuid}" "(uuid \"eeeeeeee-0000-4000-a000-000000000001\")" edited "${text}")
file(WRITE "${good}/dual-follower.kicad_sch" "${edited}")
newer("another project" 2 other_project "" amp --back --from good)
file(WRITE "${good}/dual-follower.kicad_sch" "${text}")
file(WRITE "${good}/~dual-follower.kicad_sch.lck" "{}")
newer("an open revision" 2 project_open "" amp --back --from good)
file(REMOVE "${good}/~dual-follower.kicad_sch.lck")
newer("nothing newer" 2 not_newer "" good --back --from amp)
newer("no copy" 2 not_upgraded "" amp --back)
cp_json_assert_match("${out}" "add --from" "no copy" error recovery)
newer("--from without --back" 2 usage "" amp --from good)
newer("--from with --adopt" 2 usage "" amp --from good --reviewed --back)

# 4. Places with an earlier revision. Copperline only names them.
fresh_newer()
file(WRITE "${newer_base}/.git/HEAD" "ref\n")
file(WRITE "${amp}/.history/HEAD" "ref\n")
file(WRITE "${amp}/dual-follower-backups/dual-follower-1.zip" "zip")
newer("places" 4 saved_by_newer_kicad newer_project amp)
count_is("places" 3 earlier_revisions)
cp_json_assert_eq("${out}" "git" "places" saved_by_newer_kicad earlier_revisions 0 kind)
cp_json_assert_eq("${out}" "kicad_backup" "places" saved_by_newer_kicad earlier_revisions 1 kind)
cp_json_assert_eq("${out}" "kicad_history" "places" saved_by_newer_kicad earlier_revisions 2 kind)

# 5. A copy of an upgrade knows its original, so no directory is necessary.
fresh_newer()
set(paths "${base}/new/bin${CP_PATH_SEP}${base}/old/bin")
string(REPLACE ";" "\\;" path_env "PATH=${paths}")
function(step label out_var)
  cp_run("${newer_base}" text err result "${CMAKE_COMMAND}" -E env "${path_env}"
    "ProgramFiles=${base}/empty" "TMPDIR=${base}/tmp" "TMP=${base}/tmp"
    "TEMP=${base}/tmp" "KICAD_CLI=" "KICAD_SHARE=" "COPPERLINE_KICAD_TIMEOUT_MS="
    "${UPGRADE_CLI}" upgrade ${ARGN})
  cp_assert_eq("${result}" "0" "${label}: ${text}")
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()
step("preview" text good)
string(JSON digest GET "${text}" digest)
step("adopt" text good --adopt "${digest}")
save_newer("${newer_base}/good-kicad-10.0.30/bias.kicad_sch" eeschema 99.1)
newer("an upgraded copy" 4 saved_by_newer_kicad newer_project good-kicad-10.0.30)
cp_json_assert_eq("${out}" "copperline upgrade good-kicad-10.0.30 --back" "an upgraded copy" back)
cp_json_assert_eq("${out}" "upgrade_original" "an upgraded copy" saved_by_newer_kicad
  earlier_revisions 0 kind)
newer("back from an upgraded copy" 0 "" original_ready good-kicad-10.0.30 --back)
cp_json_assert_on("${out}" "back from an upgraded copy" newer_copy_has_edits)

# 6. The kinds of files. A newer library alone does not stop an upgrade, because
# the project can have a library that it does not use. Text that has no format in
# its first lists is not newer.
fresh_newer()
file(REMOVE_RECURSE "${amp}")
file(COPY "${good}/" DESTINATION "${amp}")
file(WRITE "${amp}/parts/one.kicad_mod"
  "(footprint \"one (1)\"\n\t(version 29990102)\n\t(generator \"pcbnew\")\n\t(generator_version \"100.0\")\n)\n")
file(WRITE "${amp}/parts.kicad_sym" "(kicad_symbol_lib (version 29990103))")
file(WRITE "${amp}/cut.kicad_sch" "(kicad_sch (version 299901")
file(WRITE "${amp}/words.kicad_sch" "(kicad_sch (version newest))")
file(WRITE "${amp}/other.kicad_sch" "(kicad_pcb (version 29990101))")
file(WRITE "${amp}/long.kicad_sch" "(kicad_sch (version 299901010))")
file(WRITE "${amp}/empty.kicad_sch" "")
newer("libraries" 0 "" up_to_date amp --to 10.0.4)
file(WRITE "${amp}/dual-follower.kicad_pcb"
  "(kicad_pcb (version 29990104) (generator \"pcbnew\") (generator_version \"99.1\"))")
newer("a board" 4 saved_by_newer_kicad newer_project amp)
cp_json_assert_eq("${out}" "3" "a board" saved_by_newer_kicad total)
cp_json_assert_eq("${out}" "100.0" "a board: the newest version" saved_by_newer_kicad kicad)
set(kinds "")
foreach(index RANGE 2)
  string(JSON kind GET "${out}" saved_by_newer_kicad files ${index} kind)
  string(JSON format GET "${out}" saved_by_newer_kicad files ${index} format)
  list(APPEND kinds "${kind}=${format}")
endforeach()
cp_assert_eq("${kinds}"
  "board=29990104;symbol_library=29990103;footprint=29990102" "a board: files")
cp_json_assert_type("${out}" NULL "a board: no version in a file" saved_by_newer_kicad files 1 kicad)
cp_json_assert_match("${out}" "copperline inspect" "a board" saved_by_newer_kicad still_works)
foreach(index RANGE 1 20)
  file(WRITE "${amp}/more/${index}.kicad_mod" "(footprint \"x\" (version 29990102))")
endforeach()
newer("many files" 4 saved_by_newer_kicad newer_project amp)
cp_json_assert_eq("${out}" "23" "many files" saved_by_newer_kicad total)
count_is("many files" 16 files)
