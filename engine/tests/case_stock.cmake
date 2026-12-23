# The installed check stock command with synthetic recorded responses. No case
# needs a network, an account or a credential.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/stock")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
file(COPY "${FIXTURES}/stock/" DESTINATION "${base}/stock")
set(stock "${base}/stock")
set(request "${stock}/request.json")
set(as_of --as-of 2026-12-01T13:00:00Z)

# Run one check in an environment without KiCad. The command must not change an
# input or write a file. Sets out and result.
function(cp_stock_run label)
  cp_snapshot("${base}" before)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err result
    check stock ${ARGN})
  cp_snapshot("${base}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: files")
  cp_assert_empty_stderr("${err}" "${label}")
  set(out "${out}" PARENT_SCOPE)
  set(result "${result}" PARENT_SCOPE)
endfunction()

# Require the first item, the counts, ok, complete, the outcome and the exit
# status of one result. The second item has VERDICT2.
function(cp_stock_expect label verdict reason verdict2)
  cp_json_assert_eq("${out}" "copperline.stock-check.v1" "${label}" schema)
  cp_json_assert_eq("${out}" "check_stock" "${label}" operation)
  cp_json_assert_off("${out}" "${label}: changed" changed)
  cp_json_assert_type("${out}" "NULL" "${label}: error" error)
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" items 0 verdict)
  if(reason STREQUAL "")
    cp_json_assert_type("${out}" "NULL" "${label}: reason" items 0 reason)
  else()
    cp_json_assert_eq("${out}" "${reason}" "${label}: reason" items 0 reason)
  endif()
  cp_json_assert_eq("${out}" "${verdict2}" "${label}: second" items 1 verdict)
  cp_json_assert_eq("${out}" "2" "${label}: items" counts items)
  foreach(name IN ITEMS sufficient insufficient zero unknown)
    set(count 0)
    foreach(value IN ITEMS "${verdict}" "${verdict2}")
      if(value STREQUAL name)
        math(EXPR count "${count}+1")
      endif()
    endforeach()
    cp_json_assert_eq("${out}" "${count}" "${label}: ${name}" counts ${name})
  endforeach()
  if(verdict STREQUAL "sufficient" AND verdict2 STREQUAL "sufficient")
    cp_assert_eq("${result}" "0" "${label}: exit status")
    cp_json_assert_on("${out}" "${label}: ok" ok)
    cp_json_assert_eq("${out}" "sufficient" "${label}" outcome)
  else()
    cp_assert_eq("${result}" "3" "${label}: exit status")
    cp_json_assert_off("${out}" "${label}: ok" ok)
    if("${verdict};${verdict2}" MATCHES "insufficient|zero")
      cp_json_assert_eq("${out}" "insufficient" "${label}" outcome)
    else()
      cp_json_assert_eq("${out}" "unknown" "${label}" outcome)
    endif()
    if("${verdict};${verdict2}" MATCHES "unknown")
      cp_json_assert_off("${out}" "${label}: complete" complete)
    else()
      cp_json_assert_on("${out}" "${label}: complete" complete)
    endif()
  endif()
endfunction()


# Sufficient stock and each value of the report.
cp_stock_run("sufficient" "${request}" --response "${stock}/sufficient.json"
  ${as_of})
cp_stock_expect("sufficient" sufficient "" sufficient)
cp_json_assert_on("${out}" "sufficient: complete" complete)
foreach(pair IN ITEMS "manufacturer|Copperline Test Parts"
    "orderable_id|CPR-0603-10K" "package|0603" "quantity_per_board|4"
    "requested_quantity|400" "provider|jlcpcb" "provider_part_id|SYN-1001"
    "observed_at|2026-12-01T12:00:00Z" "available_stock|400"
    "exact_match_count|1" "other_part_count|0" "result_count|1"
    "currency|USD" "assembly_type|basic")
  string(REPLACE "|" ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 value)
  cp_json_assert_eq("${out}" "${value}" "sufficient: ${name}" items 0 ${name})
endforeach()
cp_json_assert_type("${out}" "NULL" "sufficient: requested provider part"
  items 0 requested_provider_part_id)
cp_json_assert_eq("${out}" "R4" "reference" items 0 references 3)
cp_json_length("${out}" breaks items 0 price_breaks)
cp_assert_eq("${breaks}" "3" "price breaks")
# The price is a text, so its digits do not change.
cp_json_assert_type("${out}" "STRING" "price type"
  items 0 applicable_price_break unit_price)
cp_json_assert_eq("${out}" "0.00180" "price"
  items 0 applicable_price_break unit_price)
cp_json_assert_eq("${out}" "400" "price quantity"
  items 0 applicable_price_break min_quantity)
cp_json_assert_eq("${out}" "SYN-1002" "second provider part"
  items 1 provider_part_id)
cp_json_assert_eq("${out}" "SYN-1002" "second requested provider part"
  items 1 requested_provider_part_id)
foreach(member IN ITEMS currency price_breaks applicable_price_break
    assembly_type retry_after_s)
  string(JSON value ERROR_VARIABLE error GET "${out}" items 1 ${member})
  if(error STREQUAL "NOTFOUND")
    message(FATAL_ERROR "second item has an absent value: ${member}")
  endif()
endforeach()
cp_json_assert_eq("${out}" "2026-12-01T13:00:00Z" "as_of" as_of)
cp_json_assert_eq("${out}" "argument" "as_of source" as_of_source)
cp_json_assert_eq("${out}" "24" "maximum age" max_age_hours)
cp_json_assert_eq("${out}" "3600" "age" response age_s)
cp_json_assert_eq("${out}" "fresh" "freshness" response freshness)
cp_json_assert_eq("${out}" "synthetic" "origin" response origin)
cp_json_assert_eq("${out}" "0" "not requested" response results_not_requested)
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "request hash"
  request content_hash)
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "response hash"
  response content_hash)
cp_json_assert_off("${out}" "live lookup" live_lookup enabled)
cp_json_assert_off("${out}" "live contract" live_lookup contract_verified)
foreach(code IN ITEMS electrical reservation replacement live_lookup attrition
    references response_source synthetic_response as_of)
  cp_part_find("${out}" "not_checked ${code}" not_checked -- code "${code}")
endforeach()

# One recorded response for each other result: FILE|VERDICT|REASON|SECOND. The
# reason "-" is no reason.
foreach(line IN ITEMS
    "insufficient|insufficient|-|sufficient"
    "zero|zero|-|sufficient"
    "stock-not-reported|unknown|stock_not_reported|sufficient"
    "not-in-response|unknown|not_in_response|sufficient"
    "not-found|unknown|not_listed|sufficient"
    "empty-list|unknown|not_listed|sufficient"
    "rate-limited|unknown|rate_limited|sufficient"
    "timeout|unknown|timeout|sufficient"
    "unavailable|unknown|unavailable|sufficient"
    "unauthorized|unknown|unauthorized|sufficient"
    "no-exact-match|unknown|no_exact_match|sufficient"
    "ambiguous-parts|unknown|ambiguous_match|sufficient"
    "ambiguous-results|unknown|ambiguous_match|sufficient"
    "conflicting-stock|unknown|conflicting_parts|sufficient"
    "conflicting-package|unknown|conflicting_parts|sufficient"
    "repeated-part|sufficient|-|sufficient"
    "zero-and-timeout|zero|-|unknown"
    "shared-provider-part|unknown|shared_provider_part_id|unknown")
  string(REPLACE "|" ";" line "${line}")
  list(GET line 0 name)
  list(GET line 1 verdict)
  list(GET line 2 reason)
  if(reason STREQUAL "-")
    set(reason "")
  endif()
  list(GET line 3 second)
  cp_stock_run("${name}" "${request}" --response "${stock}/${name}.json"
    ${as_of})
  cp_stock_expect("${name}" "${verdict}" "${reason}" "${second}")
  set(out_${name} "${out}")

  # Property: a response that is old, from the future or absent never passes,
  # whatever it states.
  foreach(time IN ITEMS 2026-12-02T12:00:01Z 2026-12-01T11:54:59Z
      2027-12-01T12:00:00Z)
    cp_stock_run("${name} at ${time}" "${request}"
      --response "${stock}/${name}.json" --as-of "${time}")
    cp_assert_eq("${result}" "3" "${name} at ${time}: exit status")
    cp_json_assert_off("${out}" "${name} at ${time}: ok" ok)
    cp_json_assert_eq("${out}" "2" "${name} at ${time}" counts unknown)
    string(FIND "${out}" "\"verdict\":\"sufficient\"" position)
    cp_assert_eq("${position}" "-1" "${name} at ${time}: sufficient")
  endforeach()
endforeach()

cp_json_assert_eq("${out_insufficient}" "399" "available" items 0
  available_stock)
cp_json_assert_eq("${out_zero}" "0" "available zero" items 0 available_stock)
foreach(name IN ITEMS stock-not-reported not-in-response not-found empty-list
    rate-limited timeout unavailable unauthorized no-exact-match
    ambiguous-parts ambiguous-results)
  cp_json_assert_type("${out_${name}}" "NULL" "${name}: available"
    items 0 available_stock)
endforeach()
cp_json_assert_eq("${out_rate-limited}" "60" "retry" items 0 retry_after_s)
cp_json_assert_eq("${out_rate-limited}" "2026-12-01T12:00:00Z"
  "time of the refusal" items 0 observed_at)
cp_json_assert_type("${out_not-in-response}" "NULL" "no observation"
  items 0 observed_at)
cp_json_assert_eq("${out_ambiguous-parts}" "2" "exact parts"
  items 0 exact_match_count)
cp_json_assert_eq("${out_ambiguous-results}" "2" "results"
  items 0 result_count)

# A known shortage stays the outcome beside an unknown item, whichever is first.
file(READ "${stock}/zero-and-timeout.json" text)
string(REPLACE "\"stock\": 0" "\"stock\": 399" text "${text}")
file(WRITE "${stock}/insufficient-and-timeout.json" "${text}")
cp_stock_run("insufficient and timeout" "${request}"
  --response "${stock}/insufficient-and-timeout.json" ${as_of})
cp_stock_expect("insufficient and timeout" insufficient "" unknown)
cp_json_assert_eq("${out}" "timeout" "second reason" items 1 reason)
file(READ "${stock}/timeout.json" text)
string(REPLACE "\"stock\": 5000" "\"stock\": 0" text "${text}")
file(WRITE "${stock}/timeout-and-zero.json" "${text}")
cp_stock_run("timeout and zero" "${request}"
  --response "${stock}/timeout-and-zero.json" ${as_of})
cp_stock_expect("timeout and zero" unknown timeout zero)

# The summary names data that is not a current answer of the provider. Vary the
# origin and the source of the time. The verdicts and the exit status stay.
string(TIMESTAMP now "%Y-%m-%dT%H:%M:%SZ" UTC)
file(READ "${stock}/sufficient.json" text)
string(REPLACE "2026-12-01T12:00:00Z" "${now}" text "${text}")
foreach(origin IN ITEMS provider_api manual_entry synthetic)
  string(REPLACE "\"origin\": \"synthetic\"" "\"origin\": \"${origin}\""
    changed "${text}")
  file(WRITE "${stock}/origin.json" "${changed}")
  foreach(time IN ITEMS "" "--as-of;${now}")
    set(label "summary ${origin} ${time}")
    cp_stock_run("${label}" "${request}" --response "${stock}/origin.json"
      ${time})
    cp_stock_expect("${label}" sufficient "" sufficient)
    cp_json_assert_eq("${out}" "${origin}" "${label}" response origin)
    set(expected "The response states sufficient stock for each item.")
    if(origin STREQUAL "synthetic")
      string(APPEND expected " The response is synthetic, not real stock.")
    elseif(origin STREQUAL "manual_entry")
      string(APPEND expected
        " The response is a manual entry, not a direct answer of the provider.")
    endif()
    if(NOT time STREQUAL "")
      string(APPEND expected
        " The caller stated the time with --as-of, so this does not show current stock.")
    endif()
    cp_json_assert_eq("${out}" "${expected}" "${label}" summary)
  endforeach()
endforeach()

# The report gives only the number of the other parts, so that nothing reads as
# a suggested replacement.
cp_json_assert_eq("${out_no-exact-match}" "4" "other parts"
  items 0 other_part_count)
foreach(text IN ITEMS SYN-200 cpr-0603 CPR-0603-10K-T R0603 "Parts Inc" 90000)
  string(FIND "${out_no-exact-match}" "${text}" position)
  cp_assert_eq("${position}" "-1" "the report names another part: ${text}")
endforeach()
foreach(name IN ITEMS SYN-1001 SYN-1003)
  string(FIND "${out_ambiguous-parts}" "${name}" position)
  cp_assert_eq("${position}" "-1" "the report names an ambiguous part: ${name}")
endforeach()

# Live lookup is off: without a response, each item is unknown.
cp_stock_run("no response" "${request}")
cp_stock_expect("no response" unknown live_lookup_disabled unknown)
cp_json_assert_type("${out}" "NULL" "no response" response)
cp_json_assert_eq("${out}" "system_clock" "clock source" as_of_source)

# The age limit is inclusive, and a stale result keeps the observed stock.
set(sufficient --response "${stock}/sufficient.json")
cp_stock_run("age at the limit" "${request}" ${sufficient}
  --as-of 2026-12-02T12:00:00Z)
cp_stock_expect("age at the limit" sufficient "" sufficient)
cp_stock_run("age over the limit" "${request}" ${sufficient}
  --as-of 2026-12-02T12:00:01Z)
cp_stock_expect("age over the limit" unknown stale unknown)
cp_json_assert_eq("${out}" "400" "stale stock" items 0 available_stock)
cp_json_assert_eq("${out}" "stale" "stale" response freshness)
cp_stock_run("longer limit" "${request}" ${sufficient}
  --as-of 2026-12-08T12:00:00Z --max-age-hours 168)
cp_stock_expect("longer limit" sufficient "" sufficient)
cp_stock_run("shorter limit" "${request}" ${sufficient}
  --as-of 2026-12-01T13:00:01Z --max-age-hours 1)
cp_stock_expect("shorter limit" unknown stale unknown)
cp_stock_run("clock difference" "${request}" ${sufficient}
  --as-of 2026-12-01T11:55:00Z)
cp_stock_expect("clock difference" sufficient "" sufficient)
cp_stock_run("future" "${request}" ${sufficient}
  --as-of 2026-12-01T11:54:59Z)
cp_stock_expect("future" unknown observed_in_future unknown)

# The system clock: an old fixture is stale and a new observation is fresh.
cp_stock_run("system clock, old" "${request}" ${sufficient})
cp_stock_expect("system clock, old" unknown stale unknown)
string(TIMESTAMP now "%Y-%m-%dT%H:%M:%SZ" UTC)
file(READ "${stock}/sufficient.json" text)
string(REPLACE "2026-12-01T12:00:00Z" "${now}" text "${text}")
file(WRITE "${stock}/now.json" "${text}")
cp_stock_run("system clock, new" "${request}" --response "${stock}/now.json")
cp_stock_expect("system clock, new" sufficient "" sufficient)
cp_json_assert_eq("${out}" "system_clock" "system clock" as_of_source)

# Invalid input never gives a verdict.
function(cp_stock_refuse label reason)
  cp_stock_run("${label}" ${ARGN})
  cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
    "${label}")
  cp_json_assert_type("${out}" "NULL" "${label}: outcome" outcome)
  string(FIND "${out}" "\"verdict\"" position)
  cp_assert_eq("${position}" "-1" "${label}: verdict")
  set(out "${out}" PARENT_SCOPE)
endfunction()

file(READ "${request}" text)
string(REPLACE "\"build_quantity\": 100" "\"build_quantity\": 9007199254740991"
  overflow "${text}")
file(WRITE "${stock}/overflow.json" "${overflow}")
file(WRITE "${stock}/no-items.json"
  "{\"schema\":\"copperline.stock-request.v1\",\"build_quantity\":1,\"items\":[]}")
string(REPEAT " " 262144 spaces)
file(WRITE "${stock}/large.json" "${text}${spaces}")
file(READ "${stock}/sufficient.json" text)
string(REPLACE "\"stock\": 400" "\"stock\": -400" negative "${text}")
file(WRITE "${stock}/negative.json" "${negative}")

# References that do not agree with the quantity hide a shortage. A character
# that a person cannot see can hide a difference between two parts.
file(READ "${request}" text)
string(REPLACE "\"quantity_per_board\": 4" "\"quantity_per_board\": 1" changed
  "${text}")
file(WRITE "${stock}/reference-count.json" "${changed}")
cp_stock_refuse("too small quantity" reference_count_mismatch
  "${stock}/reference-count.json" ${sufficient} ${as_of})
cp_json_assert_eq("${out}" "items[0].references" "reference path" error path)
string(REPLACE "\"U1\"" "\"R4\"" changed "${text}")
file(WRITE "${stock}/reference-twice.json" "${changed}")
cp_stock_refuse("reference in two items" duplicate_reference
  "${stock}/reference-twice.json" ${sufficient} ${as_of})
cp_json_assert_eq("${out}" "items[1].references[0]" "second reference"
  error path)
foreach(code IN ITEMS 0080 009f 00ad 061c 200b 200d 200e 200f
    2028 2029 202a 202e 2060 2066 2069 feff)
  string(REPLACE "CPR-0603-10K" "CPR-0603-10K\\u${code}" changed "${text}")
  file(WRITE "${stock}/hidden-request.json" "${changed}")
  file(READ "${stock}/sufficient.json" changed)
  string(REPLACE "CPR-0603-10K" "CPR-0603-10K\\u${code}" changed "${changed}")
  file(WRITE "${stock}/hidden-response.json" "${changed}")
  cp_stock_refuse("request with U+${code}" invalid_value
    "${stock}/hidden-request.json" ${sufficient} ${as_of})
  cp_json_assert_eq("${out}" "items[0].orderable_id" "U+${code}" error path)
  cp_stock_refuse("response with U+${code}" invalid_value "${request}"
    --response "${stock}/hidden-response.json" ${as_of})
  cp_json_assert_eq("${out}" "results[0].query.orderable_id" "U+${code}"
    error path)
endforeach()
cp_stock_refuse("overflow" quantity_overflow "${stock}/overflow.json")
cp_json_assert_eq("${out}" "items[0]" "overflow path" error path)
cp_stock_refuse("no items" empty_list "${stock}/no-items.json" ${sufficient})
cp_stock_refuse("large file" limit_exceeded "${stock}/large.json")
cp_stock_refuse("negative stock" invalid_value "${request}"
  --response "${stock}/negative.json" ${as_of})
cp_json_assert_eq("${out}" "results[0].parts[0].stock" "negative path"
  error path)
cp_stock_refuse("missing request" missing_file "${base}/none.json")
cp_stock_refuse("missing response" missing_file "${request}"
  --response "${base}/none.json")
cp_stock_refuse("exchanged files" unsupported_schema "${stock}/sufficient.json"
  --response "${request}")
cp_stock_refuse("no path" usage)
cp_stock_refuse("two paths" usage "${request}" "${request}")
cp_stock_refuse("unknown option" usage "${request}" --live)
cp_stock_refuse("response without value" usage "${request}" --response)
cp_stock_refuse("two responses" usage "${request}" ${sufficient} ${sufficient})
foreach(hours IN ITEMS 0 169 024 1000 -1 1.5 24h x)
  cp_stock_refuse("maximum age ${hours}" usage "${request}"
    --max-age-hours "${hours}")
endforeach()
cp_stock_refuse("two ages" usage "${request}" --max-age-hours 1
  --max-age-hours 1)
cp_stock_refuse("age without value" usage "${request}" --max-age-hours)
foreach(time IN ITEMS now 2026-12-01 2026-02-29T00:00:00Z
    2026-12-01T12:00:00+00:00)
  cp_stock_refuse("time ${time}" usage "${request}" --as-of "${time}")
endforeach()
cp_stock_refuse("two times" usage "${request}" ${as_of} ${as_of})

cp_stock_run("help" --help)
cp_assert_eq("${result}" "0" "help: exit status")
cp_assert_match("${out}" "live lookup is off" "help")
cp_run_no_cli("${base}/empty" "${base}/cwd" out err result --help)
cp_assert_match("${out}" "copperline check stock <request.json>" "main help")

# The electrical checks give the same bytes and the same exit status before and
# after a stock check that is disabled, unknown or invalid.
set(kicad "${base}/kicad")
cp_part_install("${kicad}")
set(requirements "${FIXTURES}/requirements/requirements-resolved.json")
function(cp_stock_electrical prefix)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    check part "${part_records}/resistor.json")
  set(${prefix}_part "${result}|${err}|${out}" PARENT_SCOPE)
  cp_run_stub("${kicad}" "${base}/empty" "${base}/cwd" out err result
    check requirements "${requirements}" --measure PWR-01 nominal 5 V
    --measure PWR-01 worst_case 5 V --measure PWR-01 transient 5 V)
  set(${prefix}_requirements "${result}|${err}|${out}" PARENT_SCOPE)
endfunction()
cp_stock_electrical(first)
cp_assert_match("${first_part}" "^0\\|\\|.*verified_match" "part check")
cp_assert_match("${first_requirements}" "^0\\|\\|" "requirements check")
foreach(arguments IN ITEMS "${request}"
    "${request};--response;${stock}/timeout.json"
    "${request};--response;${stock}/zero.json;--as-of;2026-12-01T13:00:00Z"
    "${stock}/no-items.json")
  cp_stock_run("before the electrical checks" ${arguments})
  if(result EQUAL 0)
    message(FATAL_ERROR "the stock check before the electrical checks passed")
  endif()
  cp_stock_electrical(later)
  cp_assert_eq("${later_part}" "${first_part}" "part check after stock")
  cp_assert_eq("${later_requirements}" "${first_requirements}"
    "requirements check after stock")
endforeach()

message(STATUS "PASS installed_stock")
