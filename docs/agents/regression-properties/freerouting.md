# Regression properties of the Freerouting adapter

The [rule](../regression-properties.md) applies to these rows. The tests run in the production, engine and Windows jobs.

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| #68 review-1 class without a via | A job with via types is refused when a class for the router has no via, because Freerouting then uses a via of its own choice. Vary a routed and a sensitive class. | [Session tests](../../../engine/tests/test_ses.c), `test_jobs` and `test_design` |
| #68 review-1 old copper | An unlocked track or via that stays at its place is accepted with its old width, via type, layer and place. A new one of the same kind on a different net is refused. | [Session tests](../../../engine/tests/test_ses.c), `test_unlocked` |
| #68 review-1 false locked copper | A locked item in the session that is not on the board is refused. Vary the net, layer, width, place and via type. | [Session tests](../../../engine/tests/test_ses.c), `test_false_locked` |
| #68 review-1 environment | Each usual name of a variable that changes the network, a file place or a server stops the run before the router starts. | [Process test](../../../engine/tests/case_freerouting.cmake) |
| #68 review-1 far origin | A point more than 600 mm from the origin is refused, and an origin near the board gives the same result as zero. Vary pads, vias, tracks and areas on both sides. | [Session tests](../../../engine/tests/test_ses.c), `test_origin` and `test_jobs` |
| #68 result file brackets | A bracket must close the same kind of bracket. Vary the kind, and nest 59 and 60 arrays. | [Process tests](../../../engine/tests/test_freerouting.c), `test_result_file` |
| #68 review-2 layer without routing | Each class lists its layers. Reproduced with a `power` layer without a zone: Freerouting put tracks on it, and the valid session was refused. | [Session tests](../../../engine/tests/test_ses.c), `test_design` compares the [design file](../../../fixtures/router/copperline.dsn) |
| #68 review-2 tracks to a pad centre | Each part of the line from the end of a locked track to the centre of its pad or via is accepted while it is in that copper. Vary one and two locked tracks, one and two parts, the net, the layer, a place beside the line and a place past the centre. | [Session tests](../../../engine/tests/test_ses.c), `test_stubs`, `test_two_stubs` and `test_split_stub` |
| #68 review-2 edge contact | Copper is connected only when a track end or a via centre is in the other copper. Vary an end in the pad and an end beside it. | [Session tests](../../../engine/tests/test_ses.c), `test_touch` |
| #68 review-2 no net to route | A job without a net for the router is refused with `no_nets`, and the report gives the numbers of examined and skipped nets. Vary nets with zero, one and two pads. | [Session tests](../../../engine/tests/test_ses.c), `test_no_net`; [process tests](../../../engine/tests/test_freerouting.c), `test_requests` |
| #68 random session changes | An accepted session keeps every locked track of the sensitive net and adds nothing to it. 20,000 changed sessions and 20,000 changed result files in each run. | [Changed inputs](../../../engine/tests/test_ses_changes.c) |
