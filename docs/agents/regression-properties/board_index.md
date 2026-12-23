# Regression properties of the board index

The [rule](../regression-properties.md) applies to these rows.

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| #54 index memory of a dense board | An open gives the index enough memory for each board that KiCad writes, also if it has almost only one kind of object. Reproduced with 10,000 vias and no part, which returned `limit_exceeded`; vary seven kinds of objects and two numbers of objects. | Production, engine and Windows jobs: [index tests](../../../engine/tests/test_board_index.c), `test_dense_boards` |
| #54 position on another processor | The position of a rotated pad does not depend on a joined step for a product and a sum. Reproduced with Clang and `-mfma`, which moved a pad by 1 nm; vary six angles with sums that are almost a half nanometre. The expected value rounds each product alone. Only a processor and compiler that join the steps, such as Apple Clang on arm64, can show the defect. | Engine job on macOS: [index tests](../../../engine/tests/test_board_index.c), `test_rotation` |
