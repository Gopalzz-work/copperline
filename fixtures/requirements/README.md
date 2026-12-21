# Requirements fixtures

These files are synthetic and redistributable. They contain no private design data or credentials.

| File | Purpose |
| --- | --- |
| `brief.md` | Design brief with labeled source clauses. |
| `requirements-ambiguous.json` | Requirements document with a load current of 2 A and no load mode. |
| `requirements-resolved.json` | Resolved form with nominal, worst-case and transient operating points and a resolution trace. |
| `requirements-partial.json` | Nominal case resolved as continuous; transient case keeps the 2 A ambiguous load. |

The ambiguous fixture must produce one `ambiguous_load_mode` question for `PWR-01`.
The question cites `brief#load` and the 2 A load value.
The resolved fixture records the continuous choice from `engineer:review-1` and keeps the original brief clause.
The C API test `engine/tests/test_requirements_json.c` loads all three fixtures through `cp_requirements_load` and checks decoded units, cases, question, trace, partial ambiguity and invalid input.
The CLI adapter unit test `engine/tests/test_requirements_cli.c` and the installed case `engine/tests/case_requirements_cli.cmake` use the same fixtures for question, resolution, measurement and partial-resolution cases.
Run the standalone fixture check from the repository root:

```sh
cmake -P engine/tests/test_requirements_fixtures.cmake
```

See [requirements schema documentation](../../docs/requirements.md).
