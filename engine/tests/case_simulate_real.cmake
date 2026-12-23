# Ticket #20 with the pinned KiCad 10 and a real ngspice.
cmake_policy(SET CMP0007 NEW)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_NGSPICE)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/simulate-real")
include("${SCRIPTS}/simulate_helpers.cmake" NO_POLICY_SCOPE)
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp" "${base}/home"
  "${base}/spice")
file(COPY "${FIXTURES}/schematic-check/project" DESTINATION "${base}")
set(program_env "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS=25000" "HOME=${base}/home"
  "COPPERLINE_NGSPICE=${REAL_NGSPICE}" "COPPERLINE_SIM_TIMEOUT_MS=30000")

# Start files of the user with a command. No run can use them.
set(mark "${base}/command-was-run")
foreach(directory IN ITEMS cwd home spice)
  file(WRITE "${base}/${directory}/.spiceinit" "shell touch ${mark}\n")
endforeach()
file(WRITE "${base}/spice/spinit" "shell touch ${mark}\n")

function(no_command label)
  cp_assert_absent("${mark}" "${label}: a command was run")
endfunction()

fresh_bench()
file(COPY_FILE "${base}/cwd/.spiceinit" "${base}/bench/.spiceinit")
simulate("pass" 0 pass)
no_command("pass")
values_are_right("pass")
cp_json_assert_on("${out}" "pass: complete" complete)
cp_json_assert_eq("${out}" "42" "pass: version" solver version)
file(GLOB files "${base}/output/new/*")
list(LENGTH files count)
# Three files for each of the 19 runs, the netlist and the report.
cp_assert_eq("${count}" "59" "pass: files ${files}")

simulate("violation" 3 fail requirements-violation.json)
run_is("violation" 10 pass "")
run_is("violation" 11 fail above_max)
run_is("violation" 13 fail above_max)

# Another order of the terminals in the model has no effect, because each pin
# names its terminal. Two terminals that change places give a wrong value.
fresh_bench(follower.lib "inp_a inn_a vdd" "inn_a inp_a vdd")
accept_model("order")
simulate("other order" 0 pass)
values_are_right("other order")
fresh_bench(bench.json "\"terminal\": \"vss\"" "\"terminal\": \"@\""
  bench.json "\"terminal\": \"inp_a\"" "\"terminal\": \"vss\""
  bench.json "\"terminal\": \"@\"" "\"terminal\": \"inp_a\"")
simulate("wrong terminals" 3 fail)

# The names of a function and of a terminal have no relation that Copperline
# knows. The simulation of two exchanged inputs can pass, and the note shows them.
fresh_bench(bench.json "\"terminal\": \"inn_a\"" "\"terminal\": \"@\""
  bench.json "\"terminal\": \"inp_a\"" "\"terminal\": \"inn_a\""
  bench.json "\"terminal\": \"@\"" "\"terminal\": \"inp_a\"")
simulate("exchanged inputs" 0 pass)
note_is("exchanged inputs" pin_names_differ "2 '-' = inp_a, 3 '\\+' = inn_a")

# Regression: a load that starts after the event had no effect on the value, and
# each value of its condition gave a pass.
set(step "\"rise\": {
              \"value\": 1,
              \"unit\": \"us\"
            }
          }
        },")
set(load "{\"name\": \"pull\", \"kind\": \"current_load\", \"plus\": \"U1.1\",
          \"minus\": \"ground\", \"value\": {\"value\": 1, \"unit\": \"mA\"},
          \"step\": {\"from\": {\"value\": 0, \"unit\": \"mA\"},
            \"delay\": {\"value\": @, \"unit\": \"ms\"},
            \"rise\": {\"value\": 1, \"unit\": \"us\"}}},")
foreach(item IN ITEMS "4=3=incomplete=not_checked=invalid_value"
    "1=0=pass=pass=" "6=2=incomplete==")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 delay)
  list(GET item 1 status)
  list(GET item 2 verdict)
  list(GET item 3 state)
  list(GET item 4 reason)
  string(REPLACE "@" "${delay}" text "${load}")
  fresh_bench(bench.json "${step}" "${step} ${text}")
  simulate("load at ${delay} ms" ${status} ${verdict})
  if(status EQUAL 2)
    cp_json_assert_eq("${out}" "unused_step" "load at ${delay} ms" error reason)
  else()
    run_is("load at ${delay} ms" 18 ${state} "${reason}")
  endif()
endforeach()

# A model that needs another model.
fresh_bench(follower.lib "rsupply vdd vss 10k" "dsupply vss vdd nothing")
accept_model("missing model")
simulate("missing model" 3 incomplete)
run_is("missing model" 1 not_checked missing_model)

# Two ideal sources with other values on one net have no solution.
fresh_bench(follower.lib "rsupply vdd vss 10k" "vsupply vdd vss 3")
accept_model("no solution")
simulate("no solution" 3 incomplete)
run_is("no solution" 1 not_checked not_converged)
run_is("no solution" 18 not_checked not_converged)

# Regression: a node with capacitors only. Each method of the solver fails, but
# ngspice ends with 0 and gives a plausible value.
fresh_bench(follower.lib "ea stage_a vss inp_a inn_a {gain}"
  "ca vdd stage_a 1n\ncb stage_a vss 1n"
  follower.lib "rina inp_a inn_a 10meg" "rina inp_a vss 10meg")
accept_model("floating node")
simulate("floating node" 3 incomplete)
run_is("floating node" 1 not_checked not_converged)
file(READ "${base}/output/new/run-001.log" text)
cp_assert_match("${text}" "[Ss]ource stepping failed" "floating node: log")

# Commands in a model file. ngspice runs them, also in a comment.
foreach(line IN ITEMS "*#shell touch ${mark}" ".control\nshell touch ${mark}\n.endc"
    ".include ${base}/spice/spinit" ".lib ${base}/spice/spinit part")
  fresh_bench(follower.lib ".subckt dual" "${line}\n.subckt dual")
  accept_model("command")
  simulate("command" 2 incomplete)
  no_command("${line}")
endforeach()

# ngspice drops a parameter, gives a resistor another value, or does not know a
# function. It can end with 0 and a plausible value.
foreach(item IN ITEMS
    "dz vdd vss dd|.model dd d(is=1n vbreak=3.3)|vbreak"
    "rz vdd vss rr 10k|.model rr r(foo=1)|foo"
    "dz vdd vss dd|.model dd d(is=1f vj=1.5 fc=0.99)|VJ"
    "bz vdd vss i=foo(v(vdd))||foo")
  string(REPLACE "|" ";" item "${item}")
  list(GET item 0 element)
  list(GET item 1 model)
  list(GET item 2 text)
  fresh_bench(follower.lib "rsupply vdd vss 10k" "${element}\n${model}")
  accept_model("dropped '${text}'")
  simulate("dropped '${text}'" 3 incomplete)
  run_is("dropped '${text}'" 1 not_checked unsupported)
  string(JSON detail GET "${out}" tests 0 runs 0 detail)
  cp_assert_match("${detail}" "${text}" "dropped '${text}'")
endforeach()

# Regression: ngspice prints the name of each node, and the name of this one is
# also a word of its messages.
fresh_bench(follower.lib "rsupply vdd vss 10k"
  "rsupply vdd removed 5k\nrlower removed vss 5k")
accept_model("node name")
simulate("node name" 0 pass)

# Forms of the models of manufacturers. ngspice reads all of them.
set(makers ".MODEL DI_1N4148W D ( IS=5.84n RS=0.0600 BV=75.0 IBV=1.00u
+ CJO=2.00p  M=0.333 N=1.86 TT=5.76n )
.MODEL DI_MMBT3904 NPN (IS=20.3f NF=1.00 BF=274 VAF=114
+ IKF=90.0m ISE=6.32p NE=2.00 BR=4.00 NR=1.00 VAR=24.0 IKR=0.225
+ RE=0.127 RB=0.507 RC=50.7m XTB=1.5 CJE=9.99p VJE=1.10 MJE=0.500
+ CJC=3.79p VJC=0.300 MJC=0.300 TF=531p TR=80.0n EG=1.12 )
.SUBCKT DI_BZX84C5V1 1 2
*        Terminals    A   K
D1 1 2 DF
DZ 3 1 DR
VZ 2 3 3.60
.MODEL DF D ( IS=88.1p RS=0.620 N=1.10
+ CJO=166p VJ=1.00 M=0.330 TT=50.1n )
.MODEL DR D ( IS=17.6f RS=2.55 N=1.30 )
.ENDS
.SUBCKT 2N7002 10 20 30 // D G S
M1 1 2 3 3 DMOS L=1U W=1U
RD 10 1 1.159
RS 30 3 40.0M
RG 20 2 5
CGS 2 3 23.5P
EGD 12 0 2 1 1
VFB 14 0 0
FFB 2 1 VFB 1
CGD 13 14 40P
R1 13 0 1
D1 12 13 DLIM
DDG 15 14 DCGD
R2 12 15 1
D2 15 0 DLIM
DSD 3 10 DSUB
.MODEL DMOS NMOS (LEVEL=3 VTO=2.1 KP=0.5 THETA=0.1 VMAX=1.5E5
+ ETA=.005 TOX=100N RS=1M)
.MODEL DCGD D (CJO=40P VJ=.6 M=.5)
.MODEL DSUB D (IS=1N N=1.2 RS=.1 BV=60 CJO=30P VJ=.8 M=.4 TT=30N)
.MODEL DLIM D (IS=100U)
.ENDS
.model IRF540N VDMOS(Rg=3 Vto=4 Rd=20m Rs=5m Rb=5m Kp=40 lambda=0.01
+ Cgdmax=1n Cgdmin=50p Cgs=1.5n Cjo=0.8n Is=10p mfg=International_Rectifier
+ Vds=100 Ron=44m Qg=71n)
.SUBCKT LED A K PARAMS: VF=2 IF={20m} $ typical
D1 A K DL
.MODEL DL D(IS={IF*EXP(-VF/0.05)} N=1.9 RS=2 EG=2.2)
.ENDS LED
.func clip(x,lo,hi) {min(max(x,lo),hi)}
.subckt buffer in out params: g={2*(-0.5)+2} rser=75ohm
b1 mid 0 v=clip(v(in)*g, -10, 10)
r1 mid out {rser}
c1 out 0 1nF ic=0
.ends
.subckt")
fresh_bench(follower.lib ".subckt" "${makers}"
  follower.lib "rsupply vdd vss 10k" "rsupply vdd vss 10k
dm1 vss vdd DI_1N4148W
qm1 vdd vss vss DI_MMBT3904
xm1 vss vdd DI_BZX84C5V1
xm2 vdd vss vss 2N7002
mm1 vdd vss vss IRF540N
xm3 vss vdd LED params: VF=1.8
xm4 vdd buffered buffer g=1
rm4 buffered vss 10k")
accept_model("makers")
simulate("makers" 0 pass)
note_is("makers" initial_condition_unused "operating point: follower.lib")

# Regression: a capacitor with ic=5 is not charged at the start of a run, because
# each run starts from the operating point. The bench gave a pass for it. The
# value 0 is the same as no value, and the report says so.
set(hold "rsupply vdd vss 10k\nchold hold vss 1u ic=@\nrhold hold vss 1meg")
string(REPLACE "@" "5" text "${hold}")
fresh_bench(follower.lib "rsupply vdd vss 10k" "${text}")
accept_model("initial condition")
simulate("initial condition" 2 incomplete)
cp_json_assert_eq("${out}" "malformed_model" "initial condition" error reason)
string(JSON text GET "${out}" error message)
cp_assert_match("${text}" "operating point" "initial condition")
string(REPLACE "@" "0" text "${hold}")
fresh_bench(follower.lib "rsupply vdd vss 10k" "${text}")
accept_model("no initial condition")
simulate("no initial condition" 0 pass)
values_are_right("no initial condition")
note_is("no initial condition" initial_condition_unused "follower.lib")
fresh_bench()
simulate("no condition" 0 pass)
note_is("no condition" initial_condition_unused "")

# Regression: pwl() in an expression continued in a straight line past its last
# point. The input is 2.5 V, so this output was 2.5 V and not 1 V. With a flat
# segment at each end, the value stays at its limit.
set(clamp "ba stage_a vss v={pwl(v(inp_a),@)}")
string(REPLACE "@" "0,0,1,1" text "${clamp}")
fresh_bench(follower.lib "ea stage_a vss inp_a inn_a {gain}" "${text}")
accept_model("open pwl")
simulate("open pwl" 2 incomplete)
cp_json_assert_eq("${out}" "malformed_model" "open pwl" error reason)
string(JSON text GET "${out}" error message)
cp_assert_match("${text}" "straight line" "open pwl")
string(REPLACE "@" "-1,0,0,0,1,1,2,1" text "${clamp}")
fresh_bench(follower.lib "ea stage_a vss inp_a inn_a {gain}" "${text}")
accept_model("flat pwl")
simulate("flat pwl" 3 fail)
foreach(number IN ITEMS 1 6 11)
  value_is("flat pwl" ${number} 0.9999 1.0001)
endforeach()

# Regression: ngspice silently used another number or another name for each of
# these. With the reading of a person, or a refusal, no result is wrong.
foreach(text IN ITEMS "gain=100k5" "gain=1_00000" "gain={100k 5}"
    "gain={2*-stage+100000} stage=0" "gain.x=1 gain=100000")
  fresh_bench(follower.lib "gain=100000" "${text}")
  accept_model("${text}")
  simulate("${text}" 2 incomplete)
  cp_json_assert_eq("${out}" "malformed_model" "${text}" error reason)
endforeach()

# A run writes no file in the project, also if the project is the working
# directory of the command and has files with the names that ngspice uses.
foreach(name IN ITEMS b3v33check.log bsim4.out b4soiv1check.log)
  file(WRITE "${base}/project/${name}" "A file of the user.\n")
endforeach()
function(in_project label status verdict)
  file(REMOVE_RECURSE "${base}/output")
  file(MAKE_DIRECTORY "${base}/output")
  cp_snapshot("${base}/project" before)
  cp_run("${base}/project" out err result "${CMAKE_COMMAND}" -E env
    ${program_env} "TMPDIR=${base}/tmp" "TMP=${base}/tmp" "TEMP=${base}/tmp"
    "${CLI}" simulate circuit . --bench "${base}/bench/bench.json"
    --requirements "${base}/bench/requirements.json" --output "${base}/output/new")
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  cp_snapshot("${base}/project" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: project")
  set(out "${out}" PARENT_SCOPE)
endfunction()
# Each permitted level of each type, and the default level. A source without a
# value is an ammeter, and its line in the log does not refuse the result.
set(elements "vsense vdd sense\nrsense sense vss 10k\n")
set(models "")
set(number 0)
foreach(item IN ITEMS "m nmos 1" "m nmos 2" "m nmos 3" "m nmos 6" "m nmos 9"
    "m pmos 1" "m pmos 2" "m pmos 3" "m pmos 6" "m pmos 9" "q npn 1" "q npn 4"
    "q npn 9" "q pnp 1" "q pnp 4" "q pnp 9" "j njf 1" "j njf 2" "j pjf 1"
    "j pjf 2" "z nmf 1" "z pmf 1" "d d 1" "d d 3" "v vdmos 1" "m nmos -"
    "q npn -" "j njf -" "d d -")
  string(REPLACE " " ";" item "${item}")
  list(GET item 0 kind)
  list(GET item 1 type)
  list(GET item 2 level)
  math(EXPR number "${number} + 1")
  if(kind STREQUAL "d")
    string(APPEND elements "d${number} vss vdd t${number}\n")
  elseif(kind STREQUAL "m")
    string(APPEND elements "m${number} vdd vss vss vss t${number} w=10u l=1u\n")
  elseif(kind STREQUAL "v")
    string(APPEND elements "m${number} vdd vss vss t${number}\n")
  else()
    string(APPEND elements "${kind}${number} vdd vss vss t${number}\n")
  endif()
  if(level STREQUAL "-")
    string(APPEND models ".model t${number} ${type}\n")
  else()
    string(APPEND models ".model t${number} ${type}(level=${level})\n")
  endif()
endforeach()
fresh_bench(follower.lib "rsupply vdd vss 10k" "rsupply vdd vss 10k\n${elements}${models}")
accept_model("levels")
in_project("levels" 0 pass)
# Regression: this level writes b3v33check.log in the working directory.
fresh_bench(follower.lib "rsupply vdd vss 10k"
  "mq vdd vss vss vss mm w=1u l=1u\n.model mm nmos level=8 version=3.3.0")
accept_model("level 8")
in_project("level 8" 2 incomplete)
cp_json_assert_eq("${out}" "unsupported_model" "level 8" error reason)
