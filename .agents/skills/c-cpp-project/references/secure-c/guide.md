---
name: secure-c
description: CERT C security audits, C hazards and rule IDs. Use the local rule index for targeted checks.
---

# Secure C

Check external data before use. Trace integer ranges, buffer capacity, ownership, cleanup and error propagation.
Use structured cleanup. Keep allocation out of critical paths after initialization.

Use only local evidence. Select the smallest reference that answers the question:

- Specific hazard: search the [index](references/index.md) and open only the matching `references/cert/<ID>.md`.
- Implementation example: read the relevant section of [patterns](references/patterns.md).
- Security audit: apply the [review checklist](references/checklist.md) to changed functions and their callers.
- Build or port: see [C/C++ checks](../c-cpp/checks.md) or [portable C](../portable-c/guide.md).

Report demonstrated defects with location, trigger, effect, verified CERT ID and fix. Flag uncertain findings.
See [source notices](NOTICE.md).
