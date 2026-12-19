# Requirements fixtures

These files are synthetic and redistributable. They contain no private design data or credentials.

| File | Purpose |
| --- | --- |
| `brief.md` | Design brief with labeled source clauses. |
| `requirements-ambiguous.json` | Requirements document with a load current of 2 A and no load mode. |
| `requirements-resolved.json` | Resolved form with nominal, worst-case and transient operating points and a resolution trace. |

The ambiguous fixture must produce one `ambiguous_load_mode` question for `PWR-01`.
The question cites `brief#load` and the 2 A load value.
The resolved fixture records the continuous choice from `engineer:review-1` and keeps the original brief clause.

See [requirements schema documentation](../../docs/requirements.md).
