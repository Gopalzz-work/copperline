# Domain docs

Copperline uses a single-context layout.

## Before exploring the codebase

1. Read `GLOSSARY.md` at the repository root.
2. Read the relevant architecture decision records in `docs/adr/`.

If these files do not exist, proceed silently.
Do not create empty placeholders.

The domain-modeling skill creates these documents when
the team agrees on terms or decisions.

## File structure

    copperline/
    ├── GLOSSARY.md
    └── docs/
        └── adr/
            ├── 0001-<decision>.md
            └── 0002-<decision>.md

## Domain vocabulary

Use the terms defined in `GLOSSARY.md` for issue titles,
specifications, design proposals, code and tests.

Avoid synonyms that the glossary explicitly excludes.

If a necessary term is missing, identify the gap for
the domain-modeling skill.

## Architecture decisions

Identify any conflict with an existing decision record.
Reference its number and explain why the decision may
need revision.

Do not silently override an existing decision.
