# Optional tscircuit authoring adapter

The adapter in [`adapters/tscircuit`](../adapters/tscircuit) converts one trusted TSX design to the [Circuit JSON subset](circuit-json.md) of the engine. It is a separate Node.js program. The C11 engine does not start it, link it or need it. The engine does not need Node.js.

**Prebuilt Circuit JSON is the default path.** `copperline inspect --circuit-json <file>` reads it on each supported platform, without this adapter.

**Recommendation: do not adopt TSX as the default front end. Keep this adapter optional and experimental.** See [the reasons](#recommendation). A person must make the decision.

## Install and run

Installation is a separate step. It downloads the exact versions in `package-lock.json`, checks the SHA-512 value of each package and runs no package script.

```sh
npm ci --ignore-scripts --prefix adapters/tscircuit
node adapters/tscircuit/adapter.mjs build --design design.tsx --out result \
  --units units.json --copperline /path/to/installed/copperline
```

`--out` must be a new directory. The adapter never overwrites a result. Without `--copperline`, the engine does not check the result. The report then says `NOT CHECKED` and has the warning `engine_not_checked`, which also goes to standard error. `ok` means only that the conversion is complete. Run `copperline inspect --circuit-json` before you use such a design.

Each option can occur once and needs a value. `--packages` applies only to `build`.

This command converts an existing tscircuit export without running package code. It needs no isolation and no installed packages. Only Linux was tested:

```sh
node adapters/tscircuit/adapter.mjs normalize --circuit-json export.json --out result
```

| File in `--out` | Content |
| --- | --- |
| `builder-output.json` | The exact bytes from tscircuit. Only `build` writes it. After a failure it can be empty or incomplete. |
| `builder-stdout.log`, `builder-stderr.log` | The exact diagnostics. Only `build` writes them. |
| `design.circuit.json` | The converted design. It gets its name last. If it exists, `report.json` exists, says `ok` and has its hash. A report that says `ok` is not a proof that this file exists. |
| `report.json` | The report, which is also on standard output: hashes, versions, each conversion rule with a count, warnings, builder warnings and errors, assumptions, [dropped choices](#meaning-that-only-layout-records-state) and the engine result. |

Exit status: `0` success, `1` internal error, `2` refused input, `5` builder or engine failure, `6` timeout, `7` missing isolation or packages, or a file that cannot be read or written, `129`, `130` or `143` stopped by SIGHUP, SIGINT or SIGTERM. The adapter never replaces a failed build with cached or synthetic data.

The adapter writes each file as `<name>.partial` and renames it when it is complete. After an error or one of these signals it stops the builder and removes the partial files and its temporary directories. SIGKILL or a power loss can leave `*.partial` files and `copperline-design-*` or `copperline-sandbox-*` directories in the temporary directory. You can delete them. If SIGKILL comes between the last two renames, `report.json` says `ok`, but only `design.circuit.json.partial` exists. Use a result only if the exit status is `0` or `design.circuit.json` exists. In all other cases, run the command again with a new directory.

## Isolation

`build` runs only on **Linux**, as a normal user, with Node.js 22.13 or later in version 22, or 24 or later. It was tested on Ubuntu 24.04 x86-64. It refuses on Windows, on macOS, as root, and when an isolation step fails. The builder does not start then, and the message points to prebuilt Circuit JSON.

Ubuntu 24.04 can forbid user namespaces for normal users. The adapter then refuses. An administrator can permit them with `sysctl kernel.apparmor_restrict_unprivileged_userns=0`. This weakens a protection of the whole host, so do it only on a disposable machine. The hosted job does it on its runner after it tests the refusal.

The adapter uses `unshare`, `mount`, `umount`, `pivot_root`, `prlimit` and `setpriv` from util-linux, and `hostname` and `bash`, with argument vectors. [`sandbox-setup.sh`](../adapters/tscircuit/lib/sandbox-setup.sh) is a fixed file and gets all values as arguments. The builder counts as started only when Node.js runs without privileges. An earlier failure is an isolation failure, exit status 7.

| Boundary | Rule |
| --- | --- |
| Network | A new network namespace without a usable interface. |
| Files | A read-only root with `/usr/lib`, Node.js, the packages, the build script and a copy of the design. No project, home, `/etc`, `/tmp`, `/run` or process information. |
| Environment | Empty. No credential, agent socket or inherited variable. |
| Open files | The setup closes each file and socket that the caller left open, and refuses if one stays open. The builder gets only `/dev/null`, its two log pipes and the output pipe. |
| Host identity | New IPC, UTS and cgroup namespaces. The host name is `sandbox`. |
| Privileges | No capabilities and `no_new_privs`. The Node.js permission model also refuses writes, child processes, workers and native add-ons. |
| Time | 120 s elapsed and 120 s of processor time. |
| Memory | 2 GiB of private data for each process and 1 GiB of JavaScript heap. |
| Processes | 48 processes and threads. 128 open files for each process. |
| Output | 16 MiB of Circuit JSON and 1 MiB for each log. |

Limits of this protection:

- The memory limit applies to each process, not to the total.
- There is no system call filter. A kernel defect could break the boundary. Build only designs that you trust.
- `npm ci` runs outside the isolation with network access. It runs no package script. The adapter compares the installed package list with the lockfile, but it does not hash the installed files again.
- `/usr/lib` of the host is readable.

## Supported subset

The design is one TSX file of at most 256 KiB with a default export that is a component. This can be a function, or a function in `memo` or `forwardRef`. An element, for example `export default <board />`, is refused. It can import only `tscircuit` (or `@tscircuit/core`) and [the pure part of `react`](#react). An import of another name is `invalid_design`.

- One top-level element, normally one `<board>` with parts, and nested `<subcircuit>` and `<group>` blocks. Each part and block needs an explicit name of letters, digits, `_`, `+` and `-`. A net name has only letters, digits and `_`, and does not start with a digit. tscircuit refuses `net.V+`, `net.V-` and `net.3V3`. Use a name such as `V_P`.
- Each connection joins one pin to one named net: `<trace from=".R1 .pin1" to="net.V5" />` or `connections={{ pin1: 'net.V5' }}`. One pin has one connection.
- Each part needs a footprint that tscircuit can make locally. Without one, tscircuit reports an error and the build fails. Use `routingDisabled` on the board.
- The [engine limits](circuit-json.md#limits) apply. An identity has at most 63 characters.

The adapter refuses builder errors, unnamed blocks, pin-to-pin and net-to-net traces, internal pin connections, pins without a physical number, unusable values and unknown record types. It also refuses:

- Two sibling blocks, two nets in one block or two pins of one part with the same path or number.
- A pin whose name or hints contain the number of another pin, for example `pinLabels={{ pin1: '2' }}`.
- A connected pin with `noConnect` or `doNotConnect`, and an open pin with `mustBeConnected`.
- A part with `doNotPlace`, and each other state in the table below that changes the fitted parts.
- `circuitJson` or `_subcircuitCachingEnabled` on any component, with any value, also `false`. `build` refuses them before it renders the design. See [the reason](#blocks-that-tscircuit-renders-apart).
- Each use of React that needs more than one render. See [React](#react).
- A design of which tscircuit would lose a part. See [completeness](#completeness).
- A connection property that makes no trace. See [the list](#connection-properties-without-a-trace).

### React

tscircuit renders the design once and then reads the parts. It ignores each later change that React makes. Without a check, a part from an effect is missing, and a value, a net or `doNotPlace` from an effect keeps its first value, all without a message. Therefore a design gets only these names from `react`:

| Permitted | Reason |
| --- | --- |
| `createElement`, `Fragment`, `cloneElement`, `isValidElement`, `Children`, and the JSX syntax | They only make or read elements. |
| `memo`, `forwardRef` | They wrap a function component. The first render is complete. |
| `useMemo`, `useCallback`, `useRef` | They give their value in the first render and start no other render. |
| `createContext`, `useContext` | The value comes from the parents in the same render. |

`build` refuses each other name with `invalid_design`, also if the design only reads it or catches the error. Examples are `useState`, `useReducer`, `useEffect`, `useLayoutEffect`, `use`, `lazy`, `Suspense`, `Component`, `StrictMode`, `startTransition`, `useSyncExternalStore` and the React internals. This applies to each import form, to `require` and to `import()`. `useId` is also refused: its text depends on the order of the parts, and it is not a valid name. `react/jsx-dev-runtime` and all other `react/...` paths except `react/jsx-runtime` are refused. From `tscircuit`, only `useRenderedCircuit` is refused, because it has a state and an effect. `useResistor`, `useChip` and similar functions of `tscircuit` are not React hooks and work.

A second check examines each tree that React rendered, also in a footprint or a symbol. It refuses a hook outside the list, a class component, `Suspense`, `StrictMode`, a component that is async or waits for a promise, and a change that is not rendered. It finds these also if the design got React in another way. If the check sees no tree, the build fails.

### Completeness

tscircuit can lose a part of a design without an error. `build` checks these statements and refuses if one is false. The message names what is lost, at most ten names for statements 1, 2 and 4. The reason is `invalid_design`, and for statement 5 it is `unmapped_pad`.

1. **Each React tree has one top-level element.** tscircuit keeps only the first one. This applies to the design and to an element in `footprint`, `symbol`, `cadModel` and similar properties. `<><board>…</board><resistor name="R2" /></>` loses `R2`. A list, a nested fragment, a component that gives a fragment, and a text before the board have the same effect. A fragment inside a `<board>` is correct.
2. **Each component that React made is in the design after the render.** A `ref` function that removes a part breaks this rule. React itself ignores a function or a symbol between the parts, so these are refused too.
3. **Each element in a property was used.** Examples of a wrong design are a list as `footprint`, a `footprint` property on a part that also has a `<footprint>` child, and an element in a property that does not exist.
4. **Each component has a supported kind and leaves what its kind must leave.** A part, block, pin, net or trace needs its record in the output of tscircuit. A pad needs its layout record. The converter keeps or refuses each electrical record. A component that only draws, places or routes does not reach `design.circuit.json`. A component of another kind is refused. This statement does not say that each property of a component stays. See [the warnings about properties](#properties-without-a-record).
5. **Each pad of a part has a pin.** See [pads and pins](#pads-and-pins). `normalize` checks this too.

These cases are permitted:

| Case | Reason |
| --- | --- |
| A `<port>` for a pin that the part already has (statement 2). | tscircuit keeps the existing pin. The adapter permits it only if that pin belongs to the same part and has each name and alias of the port, and the port has only drawing properties besides them. `design.circuit.json` is then byte-identical to that of a design without the port. A new name, a pin of another part or other data is refused. |
| A design with an error record (statements 2, 3 and 4). | tscircuit removes the content of a part with a repeated name and writes an error. The build fails with `builder_error`, which tells the cause. |
| Components that only draw, place or route (statement 4). [`kinds.json`](../adapters/tscircuit/builder/kinds.json) lists them. | They have no electrical record. The engine has no field for them. Their other records are [removed with a count](#conversion-rules). Some have a condition, for example a pad needs its pin. A connection that such a component states has [its own check](#connection-properties-without-a-trace). |

The checks compare what React made with the result. They cannot see a part that the design itself never gives to tscircuit, for example the children of a component that ignores its `children`.

#### Decision tables

Two files have the decision for everything that the pinned packages can make. Each entry has a reason. Each layout entry has its condition, and the design that tried to give it an electrical meaning.

| File | Content |
| --- | --- |
| [`builder/kinds.json`](../adapters/tscircuit/builder/kinds.json) | Each kind of component of `@tscircuit/core`: `exported`, `layout` or `refused`. |
| [`lib/records.json`](../adapters/tscircuit/lib/records.json) | Each record type of `circuit-json`, `@tscircuit/core` and `@tscircuit/checks`: `exported`, `layout`, `warning` or `refused`. |

A test compares both files with the installed packages and fails for a new or missing name. At run time an unknown kind or type is refused, and an unknown warning type is raised.

### Pads and pins

The design file has pins and no pads. tscircuit gives no message when a pad of a footprint gets no pin. Then the pad, for example a ground pad, is not in the result. Causes are `schPinArrangement` with only some pins and no `pinLabels`, `pinLabels` without the exposed pad, a `pinCount` that is too small, and a hint in `portHints` that is not a name of a pin. The adapter compares the pads and the pins of each part, in `build` and in `normalize`:

| Case | Result |
| --- | --- |
| A pad with hints and without a pin | Refused, `unmapped_pad`. The message names the part, the hints, the pins without a pad and what to write, for example `pinLabels={{ pin3: ['GND', 'EP'] }}`. |
| The exposed pad `thermalpad` of a footprint of tscircuit, and one pin without a pad, for example `pinLabels` with `pin17: 'EP'` for `qfn16_thermalpad` | Accepted and reported under `assumptions` as `exposed_pad` with the pin. It must be the only such pad, all other pads must have the pins 1 to N, and the free pin must be N + 1. tscircuit uses the same number for this pad when the part has no labels. In each other case it is refused. |
| A pad with the number of another pin, a pad with a pin of another part, and a pad with a hint or a pin on no part | Refused, `unmapped_pad`. |
| A plated hole of a part with a name and without `portHints` | Refused, because an export writes the name as a hint. Remove the name if the hole is only mechanical. |
| A pad of a part without hints, also a fiducial in a footprint | Warning `pad_without_pin`. |
| A pin of a part without a pad | Warning `pin_without_pad`. The pin and its net stay in the design file. |
| A mounting hole, a pad without hints or a fiducial on the board | Permitted. It is on no part. |

Two pads can have one pin number if they touch or overlap. For separate pads with one number, tscircuit writes a record of an internal connection, which the engine cannot express. The adapter refuses this with `unsupported_construct`.

If an export has no `pcb_component` record for a part, `normalize` cannot compare its pads. The report then lists the part under `assumptions` as `fitted`. Each `source_component_id`, `source_port_id` and `source_net_id` in a layout record must lead to a record of the document, or the document is refused with `missing_reference`.

`build` also refuses these statements about pins, which tscircuit ignores: `noConnect`, `pinAttributes` or `pinLabels` for a pin that the part does not have, and `noConnect` on a part that does not support it, for example a resistor or a pin header. Use `pinAttributes={{ pin1: { doNotConnect: true } }}` there. An element in a property that gives nothing, for example a footprint component that returns `null`, is `invalid_design`.

Copper that names no trace or net, for example a `<pcbtrace>` between two pads, gives the warning `copper_without_net`. The adapter does not find out what such copper joins.

### Properties without a record

tscircuit ignores a property that it does not know, for example `resistence`, and drops some that it knows. `build` gives the warning `property_without_record` for each property of a part, a net or a trace that is not in the reviewed lists of [`unrecorded.mjs`](../adapters/tscircuit/builder/unrecorded.mjs), for each attribute of a pin that has no record, and for labels that a part ignores. `false` gives no warning. The lists come from a build with and without each property. Position, drawing, simulation and shape properties and `datasheetUrl` give no warning. Properties of blocks are not checked, except those that this document names.

### Designs with a variable result

The adapter runs the design one time. The report and the hashes describe that run.

- **`Date`, `Math.random` and other variable values are not refused or reported.** The result has the values of that run. A second build of the same file can give another result, although `input_sha256` is equal. Do not use them for values, names or nets.
- `setTimeout`, `setInterval`, `setImmediate` and `queueMicrotask` are refused with `invalid_design` when the design calls them. A call through `globalThis` is not found.
- `await` outside a function is refused with `invalid_design`.
- **Other late work is not found**, for example `promise.then(...)` or a changed object from a `ref`. A change that comes after tscircuit read the part is not in the result. A `ref` function that changes a part immediately has its effect before tscircuit reads the part.
- A design that never ends stops at the time limit.

### Connection properties without a trace

tscircuit accepts these properties, but makes no trace. The pin stays open. `build` refuses them with `invalid_design`. The list comes from the types of `@tscircuit/props` 0.0.755 and a build of each case.

| Property | Refused |
| --- | --- |
| `bypassFor`, `bypassTo` | Always. Use `decouplingFor` with `decouplingTo`, or `connections`. |
| `decouplingFor`, `decouplingTo` on a capacitor. `pullupFor`, `pullupTo`, `pulldownFor`, `pulldownTo` on a resistor | One without its partner, or on another part. A pair is supported. |
| `connections` | On `<resonator>`, `<powersource>`, `<antenna>`, `<interconnect>` and the board. |
| `connectsTo` | On a trace, a pad, a hole, a plated hole and a port. It is supported on `<net>` and `<netlabel>`. |
| `start`, `end` | On a trace. Use `from` and `to`. |
| `connection` on `<breakoutpoint>` | If the pin has no net. On a pin with a net it is a layout hint and is permitted. |
| `externallyConnectedPins` | Always. On some parts it makes a trace between two pins, which is not supported. |
| `internallyConnectedPins`, `bridgedPins`, `bridged` | Always. Some parts ignore them. For the others the record is not supported. |
| Another property with a value `net.NAME`, for example `pin1="net.A"` | Always. |

The rule is general: each end that such a property names must have its own trace. `connectsTo` on `<copperpour>` and the nets of `<differentialpair>` select nets for copper. They are not connections of a pin, so the adapter does not refuse them. `normalize` **cannot see** these properties in an export.

### Blocks that tscircuit renders apart

With `_subcircuitCachingEnabled`, tscircuit renders the children of a block in a separate circuit. Then it builds a reduced copy of them in the design. With `circuitJson`, it builds the same type of copy from the given records. A block inherits the caching from the blocks around it. The copy loses these items without an error:

- Builder errors in the block, for example a trace to a pin that does not exist.
- `bomDisabled`, and KiCad metadata such as `exclude_from_bom`.
- Part numbers of resistors, capacitors and LEDs.
- The net scope of nested blocks. Two separate local nets with one name become one net, which is a short circuit.

A `<group>` ignores `circuitJson` and loses its content. For these reasons `build` refuses both properties on each component. After the render it examines the design again and also refuses each block that tscircuit marks as a copy.

To use a prebuilt block, convert it with `normalize` as a separate design.

### Graphical units

tscircuit has no field for graphical units. A dual device is one `<chip>` with all physical pins. Give the units in a separate reviewed file:

```json
{
  "schema": "copperline.unit-mapping.v1",
  "components": [
    { "component": "/U1", "units": [
      { "unit": 1, "pins": [1, 2, 3] },
      { "unit": 2, "pins": [5, 6, 7] },
      { "unit": 3, "pins": [4, 8] } ] }
  ]
}
```

Each physical pin must be in exactly one unit. A chip without a mapping gets one unit, and the report lists it under `assumptions`. The adapter cannot know that such a chip is a multi-unit device.

### Builder warnings

`builder.warnings` in the report has each builder warning. The adapter repeats these types in `warnings` and on standard error:

| Type | Reason in `warnings` |
| --- | --- |
| `source_pin_missing_trace_warning`: a pin without a trace. `source_confusing_net_name_warning`: separate nets with one name. | `builder_connectivity` |
| `source_property_ignored_warning`: tscircuit does not use something that the design states. An example is the pin label `IN+`. The pin stays, but the label is not in the result. | `builder_ignored_property` |
| `source_part_not_found_warning`, `supplier_footprint_mismatch_warning`: the part does not exist or does not agree with the footprint. | `builder_part` |
| A type that the adapter does not know. | `builder_unknown_warning` |

tscircuit gives the first type for an open pin of a chip only if `pinAttributes` states that the pin needs power, ground or a voltage. The other 25 types stay only in `builder.warnings`: missing attributes, part numbers, stock, names, and all PCB, schematic and 3D types. [`records.json`](../adapters/tscircuit/lib/records.json) has the decision for each of the 30 types.

## Conversion rules

The report gives each rule that applied, with a count. No two records of one type can get the same new ID. Fields without a rule pass unchanged, and the engine refuses a field that it does not know.

| Rule | Reason |
| --- | --- |
| `path_identity` | tscircuit numbers its IDs by position, for example `source_component_0`. An earlier part changes them. The adapter makes each ID from the block path and name: part `LEFT.R1`, pin `LEFT.R1.2`. |
| `scoped_net_name` | A net in a subcircuit is local to it. Net `V5` in `LEFT` is not the board net `V5`. The adapter names it `/LEFT/V5`. It never joins nets by name. |
| `name_root_group` | tscircuit gives the board group no name. The engine needs one. It does not become part of a path. |
| `unit_mapping` | Adds the reviewed units. |
| `drop_record:<type>` | Removes PCB, schematic, 3D, board and metadata records and warnings. The report keeps each warning. |
| `drop_field:<type>.subcircuit_connectivity_map_key` | A second statement of the connectivity. The adapter first checks that the key of each trace, pin and net agrees with the traces, and refuses a difference. |
| `drop_field:source_component.symbol_display_value` | A drawing label that tscircuit writes on LEDs. The report keeps it. |

## Meaning that only layout records state

tscircuit states some design intent only in the records that the adapter removes. The engine has no field for it. The review of `circuit-json` 0.0.574 and `@tscircuit/core` 0.0.2536 found these cases:

| Source | Adapter |
| --- | --- |
| `do_not_place` on a PCB or schematic component (`doNotPlace` on a part) | Refused, `unsupported_construct`. |
| KiCad metadata with `exclude_from_bom`, `exclude_from_pos_files`, `inBom: false` or `onBoard: false` | Refused, `unsupported_construct`. |
| `bomDisabled`, and `doNotPlace` on a group. tscircuit writes no record for them. | `build` refuses, `invalid_design`. `normalize` **cannot see them** in an export. |
| A block with `circuitJson` or `_subcircuitCachingEnabled`. | `build` refuses, `invalid_design`. `normalize` **cannot see it** in an export. |
| `tolerance` and `powerRating` on a part, `laser` on an LED and [other such properties](#properties-without-a-record). tscircuit writes no record for them. For `laser`, only the symbol name in `dropped_choices` can show it. | `build` gives the warning `property_without_record` with the part path. `normalize` **cannot see them** in an export. |
| A part without a `pcb_component` record in an export | Reported under `assumptions` as `fitted`. |
| Footprint: `footprinter_string` and the KiCad footprint name | Reported by part path under `dropped_choices`. |
| Symbol: `symbol_name` and the KiCad symbol name. For a diode or a switch only this name states the kind, for example `zener_diode_right`. | Reported by part path under `dropped_choices`. |
| `symbol_display_value` on a part | Reported by part path under `dropped_choices`. |
| Free schematic text | Reported under `drawing_notes`. |
| Buses, ground planes, placed vias, internal connections, simulation, assembly and BOM records | Refused, because their record types are not supported. |

`do_not_connect` on an open pin stays in the design file, and the report lists the pin under `no_connects`. Supplier part numbers stay in the design file. The adapter does not choose a supplier. The board title, layer and position of parts, and other PCB data stay only in `builder-output.json`.

## Findings about tscircuit

Measured on 2026-12-22 with `@tscircuit/core` 0.0.2536, which the `tscircuit` 0.0.3366 release uses, on Node.js 22.24.0.

| Finding | Evidence and effect |
| --- | --- |
| The fixture agrees with the independent result. | 5 parts, 16 pins, 6 nets, part numbers, values, pin hints and units match [the expected file](../adapters/tscircuit/test/expected). Repeated builds are byte-identical. |
| The engine refuses each unconverted export. | First `unsupported_construct` for `source_project_metadata`, `cad_component` and `source_*_warning` records. Then `malformed_field`, because the root `source_group` has no `name`. An LED also has `symbol_display_value`, which the `circuit-json` 0.0.574 types do not list for a part. The strict policy is correct, and the engine did not change. |
| A wrong value gives no error. | `resistance="banana"` gives `"resistance": null` and no error record. The adapter refuses `null` and missing values of resistors, capacitors, inductors and crystals. It cannot find a wrong value that is a number. |
| Some properties leave no record. | `bomDisabled`, `doNotPlace` on a group, and `tolerance` and `powerRating` on a resistor give the same output as a design without them. `laser` on an LED changes only the symbol. The adapter refuses the first two and gives a warning for the others and for [each unknown property](#properties-without-a-record) of a part, a net or a trace. |
| Some connection properties do nothing. | `bypassFor="net.A" bypassTo="net.B"` on a capacitor leaves both pins open and gives only the warning that the pins have no trace. The adapter refuses [such properties](#connection-properties-without-a-trace). |
| A pad without a pin disappears. | `soic8` with four listed pins gave a part with 4 pins and `ok: true`. `qfn16_thermalpad` with 16 labels lost the exposed pad. The adapter [compares pads and pins](#pads-and-pins). |
| `noConnect` does nothing on most parts. | A resistor, a MOSFET and a pin header lost it without a message, and also a chip for a pin that does not exist. The adapter refuses it. |
| Only the first top-level element stays. | A fragment with a board and a resistor gave `ok: true` without the resistor. Two pads in a fragment as a footprint gave one pad. The adapter proves that [nothing is lost](#completeness). |
| React changes after the first render are lost. | `useEffect` with `useState` gave `ok: true` without the new part, resistance, net or `doNotPlace`. A removed part stopped tscircuit with an error. The adapter refuses [each such use](#react). |
| A copied block loses data without an error. | Measured with `_subcircuitCachingEnabled` on a block: a trace to a missing pin gave no error, `bomDisabled` and a part number disappeared, and the net `MID` of two nested blocks became one net with two pins. The adapter refuses [such blocks](#blocks-that-tscircuit-renders-apart). |
| Equal net names do not connect. | `net.V5` in two subcircuits and on the board gives three separate nets and only a warning. Connect a block from the board, or expect scoped nets. |
| Upstream packages are not complete. | `@tscircuit/core` and its dependencies import ten packages that they do not declare. `package.json` lists them. The peer versions also conflict, so one override is necessary. |
| The dependency set is large and changes fast. | 175 locked packages and 310 MB. The full `tscircuit` package needs 767 MB. tscircuit made 36 releases in the 6 days before the measurement. |
| Licenses need a review. | 44 of the 175 lockfile entries state no license. Copperline does not redistribute the packages. |
| Builds are slow for an interactive step. | About 2 s for the fixture and 9 s for 200 resistors in 20 blocks. |

## Lost semantics

- PCB placement, routing, footprint geometry, schematic layout and 3D data. The adapter keeps them only in `builder-output.json`, but the report has the names of footprints and symbols. KiCad footprint names (`kicad:...`) do not work, because no resolver exists in the isolation.
- Net roles and pin attributes, such as `is_power` and `do_not_connect`. They stay in the design file, but [the engine does not check them](circuit-json.md#ignored-fields).
- Part numbers, values and pin hints. They stay in the design file, but the engine graph does not have them.
- TypeScript type errors. The adapter checks only the syntax.
- Each change after the first render of React. The adapter [refuses state, effects and promises of React](#react). It does not find [other late work](#designs-with-a-variable-result) of a design.
- Routing rules: differential pairs, constraints, trace hints and autorouting phases.
- Interchangeable pins, supplier queries, simulation and autorouting.

## Recommendation

Do not adopt TSX as the default front end now.

- **For:** Repeated blocks are short to write. Connectivity, part numbers, values and pin hints survived without a loss in the fixture. The builds are deterministic.
- **Against:** Identity, units, net scope and value errors need rules or files outside TSX. Upstream has no stable release, incomplete packages and a large dependency set. Isolation works only on Linux and needs a weaker host setting on Ubuntu 24.04.

Keep the adapter for trusted experiments. Examine the decision again when tscircuit has a stable release with complete dependencies, stable identities and an error for an unusable value. ADR 0002 stays in force: TSX is not the internal model.

## Tests

`.github/checks/authoring.sh` runs the tests in the mandatory `authoring` job with a real installed `copperline`. A missing prerequisite is a failure. On GitHub the job also fails if AppArmor does not restrict user namespaces at the start, because the refusal then has no proof. To run them on Linux as a normal user:

```sh
cd adapters/tscircuit
COPPERLINE_EXE=/path/to/copperline npm test
```

To update a package, change `package.json`, run `npm install --ignore-scripts`, review the lockfile, and run the tests. Do not change the expected file to match a new version. An AI agent wrote the expected file independently of the adapter. **Human review of it is open.** After an update, decide about each new kind and type in the [decision tables](#decision-tables), and compare the record types and fields again with the table of [dropped meaning](#meaning-that-only-layout-records-state). `unrecorded.mjs` has no automatic comparison with the packages. A new property of a part gives a warning until a person adds it.
