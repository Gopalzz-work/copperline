# Regression properties of newer KiCad versions

The [rule](../regression-properties.md) applies to these rows. All were found during the development of #76, before a release.

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| #76 position of a KiCad 11 footprint | A board format whose positions the index does not know gives no answer with a position. Reproduced with a board of KiCad 11.0.0-rc1, where the index found a part without a place; vary the question, the command and the board. | [Boards](../../../engine/tests/case_versions_board.cmake) and [format data](../../../engine/tests/case_board_format_data.cmake) |
| #76 newer project without a supported KiCad | The explanation of a project that a newer KiCad saved does not need an installed KiCad. Reproduced with the refusal `no_supported_kicad` after the installer removed the old version; vary the installed builds and `--to`. | [Newer project](../../../engine/tests/upgrade_newer_helpers.cmake), steps 1 and 5 |
