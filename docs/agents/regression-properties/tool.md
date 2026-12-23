# Regression properties of the board tools

The [rule](../regression-properties.md) applies to these rows. All defects were found before the tools had a user.

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| #60 cut texts | A text in a board report is complete, or it ends with `...`. Reproduced with a path and a line about a picture of more than 1,024 bytes, which lost their end without a mark. Vary the length around 1,024 and 4,096 bytes. | Board job: [tools](../../../engine/tests/test_tool.c) |
| #60 finding larger than a page | A finding that is larger than its page is in the list with its main facts and the member `cut`, and the pages after it are complete. Reproduced with an obligation with 60 long net names, where the list stopped. Vary the place of the finding and the size of the page. | Board job: [tools](../../../engine/tests/test_tool.c), [session](../../../engine/tests/case_tool_session.cmake) |
| #60 member that contradicts its schema | Each member of a report has the type of the output schema, also when a file does not exist. Reproduced with `profile` as `null` for a board without a profile. Vary the files and the errors. | Board job: [session](../../../engine/tests/case_tool_session.cmake) |
| #60 default reply too large | A reply of a board tool without a limit from the caller has at most 3,000 bytes. Reproduced with the text of a picture: 4,494 bytes were 1,800 tokens. Vary the tool and the subject. | Board job: [session](../../../engine/tests/case_tool_session.cmake), [pictures](../../../engine/tests/case_view.cmake) |
| #60 work without a stop | Each long loop of a board command ends soon after the caller stops the operation. Reproduced with a board of 125 MB and with a picture with many objects, where the server did not answer until the end. Vary the reader, the picture and the obligations. | Board job: [tools](../../../engine/tests/test_tool.c) |
