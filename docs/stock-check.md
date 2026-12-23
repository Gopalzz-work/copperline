# Stock check

`copperline check stock` compares the quantities for a build with the stock in one saved provider response. It is read-only and offline. It writes no file.

**The result is sourcing evidence. It is not an electrical check, a reservation, an order or an approval.**

```sh
copperline check stock <request.json>
copperline check stock <request.json> --response <response.json>
copperline check stock <request.json> --response <response.json> --max-age-hours 4
copperline check stock fixtures/stock/request.json \
  --response fixtures/stock/sufficient.json --as-of 2026-12-01T13:00:00Z
```

| Option | Meaning |
| --- | --- |
| `--response` | The saved response. Without it, each item is `unknown`, because live lookup is off. |
| `--max-age-hours` | The largest age of the response, from 1 to 168 hours. The default is 24. |
| `--as-of` | The time of the check, for a repeatable result. The default is the system clock. |

Copperline never orders, reserves, selects or replaces a part. If you use a different part, make a new part record and run [`check part`](part-evidence.md) again. `check part` and `check requirements` do not read stock data, so a stock result cannot block or change them. There is no MCP tool for this command.

## Outcomes and exit status

| `outcome` | Meaning | `ok` | Exit |
| --- | --- | --- | ---: |
| `sufficient` | Each item is `sufficient`. | `true` | 0 |
| `insufficient` | At least one item is `insufficient` or `zero`. Other items can be `unknown`. | `false` | 3 |
| `unknown` | At least one item is `unknown`, and no item has a known shortage. | `false` | 3 |
| `null` | The input or the command line is not valid. | `false` | 2 |

Exit 1 is an internal or output error. `complete` is `true` when no item is `unknown`.

**Exit 0 and `ok` do not show where the data came from.** They are the same for a synthetic response, a manual entry and a time from `--as-of`. In these cases `summary` says so. A caller that reads only the exit status must also read `response.origin` and `as_of_source`.

## Request

A request is JSON with the schema `copperline.stock-request.v1`. See [the example](../fixtures/stock/request.json).

| Member | Content |
| --- | --- |
| `schema` | `copperline.stock-request.v1` |
| `build_quantity` | The number of boards, at least 1 |
| `items` | 1 to 128 items |
| `items[].manufacturer`, `orderable_id`, `package` | The exact part. Use the texts that the response uses. |
| `items[].quantity_per_board` | At least 1 |
| `items[].provider_part_id` | Optional. The part number of the provider. |
| `items[].references` | Optional. The reference designator of each part on one board. Their number must be `quantity_per_board`. |

The requested quantity is `build_quantity` multiplied by `quantity_per_board`. It does not include assembly attrition or spare parts.

If an item has `references`, a different number of references is `reference_count_mismatch`, and a reference that the request already has is `duplicate_reference`. Both are invalid input, because a quantity that is too small hides a shortage. Copperline compares references byte for byte and does not read a range: `R1-R4` is one reference. An item without `references` has no such check.

Put each part in one item only. Two items with the same manufacturer, orderable ID and package, or with the same `provider_part_id`, are invalid input. Separate verdicts would hide a combined shortage.

## Response

A response is JSON with the schema `copperline.stock-response.v1`. Copperline defines this format. It is not the format of the provider. See [the examples](../fixtures/stock).

| Member | Content |
| --- | --- |
| `schema` | `copperline.stock-response.v1` |
| `provider` | `jlcpcb` |
| `origin` | `provider_api`, `manual_entry` or `synthetic`. The report repeats it. Copperline does not verify it. |
| `observed_at` | The time of the observation, for example `2026-12-01T12:00:00Z` |
| `results` | 0 to 256 results |
| `results[].query` | `manufacturer`, `orderable_id` and `package` of the question |
| `results[].status` | `ok`, `not_found`, `rate_limited`, `timeout`, `unavailable` or `unauthorized` |
| `results[].retry_after_s` | Optional, 0 to 604800, only for `rate_limited`, `timeout` and `unavailable` |
| `results[].parts` | Necessary for `ok`, and refused for each other status. It can be empty. |

Each part has these members:

| Member | Content |
| --- | --- |
| `provider_part_id`, `manufacturer`, `orderable_id`, `package` | The part of the provider |
| `stock` | A whole number, or `null` if the provider gave no number |
| `currency` | Optional. Three capital letters. |
| `price_breaks` | Optional, not empty. `min_quantity` increases in each entry. `unit_price` is a decimal text such as `"0.0021"`, so it is not rounded. |
| `assembly_type` | Optional. The text of the provider. |

Leave out an optional member if the provider does not state it. The report then leaves it out too. Do not write a guess.

### Common rules

- An unknown, repeated or malformed member makes the file invalid (exit 2). `error.path` names the first one.
- A whole number has digits only, and its largest value is 9007199254740991. A sign, a fraction and an exponent are refused. A requested quantity above this value is `quantity_overflow`.
- A text has 1 to 127 bytes. A reference has at most 31 bytes.
- A text has no control character (U+0000 to U+001F, U+007F to U+009F), no line or paragraph separator (U+2028, U+2029), no invisible character (U+00AD, U+200B to U+200D, U+2060 to U+206F, U+FEFF) and no character that sets the text direction (U+061C, U+200E, U+200F, U+202A to U+202E). They can make two different parts look the same. Other characters are accepted, for example `µ`, a no-break space and letters of other alphabets that look like Latin letters.
- `unit_price` has 1 to 12 digits and optionally a point with 1 to 8 digits.
- A time has the form `YYYY-MM-DDTHH:MM:SSZ` in UTC, for the years 1970 to 9999. A leap second is refused.
- One file has at most 262144 bytes, 2048 references, 512 parts and 4096 price breaks. The [JSON budgets](../engine/src/json_tree.h) also apply.

## Match

The manufacturer, the orderable ID and the package must be the same, byte for byte. If the request states `provider_part_id`, it must be the same too. Copperline does not change letter case, use a prefix or translate a package name.

The response must also agree with itself. For the matched part, Copperline reads each other part entry of the response, also in the results of other items and in results that were not requested. The item is `unknown` with the reason `conflicting_parts` if another entry has:

- the same `provider_part_id`, but a different manufacturer, orderable ID, package or `stock`. A `null` and a number are different.
- the same manufacturer, orderable ID and package, but a different `provider_part_id`, and the request does not state `provider_part_id`.

An entry that repeats the part number, the identity and the stock in another result is not a conflict. If the other entry is the matched part of another item, the reason is `shared_provider_part_id`.

If no part agrees, the report gives only the number of the other parts in `other_part_count`. It does not name them, so nothing reads as a suggested replacement.

## Verdicts

| `verdict` | Meaning |
| --- | --- |
| `sufficient` | Exactly one part agrees, the response is fresh and the stock is at least the requested quantity. |
| `insufficient` | The same, but the stock is above zero and below the requested quantity. |
| `zero` | The same, but the provider states zero stock. |
| `unknown` | One of these is not known. `reason` says which one. |

Copperline tests the reasons in this order and reports the first one:

| Order | `reason` | Meaning |
| ---: | --- | --- |
| 1 | `live_lookup_disabled` | No `--response`. |
| 2 | `not_in_response` | No result for this item. |
| 3 | `ambiguous_match` | More than one result for this item. |
| 4 | `rate_limited`, `timeout`, `unavailable`, `unauthorized` | The provider gave no answer. |
| 5 | `not_listed` | The status is `not_found`, or `ok` without a part. This is not zero stock. |
| 6 | `no_exact_match` | There are parts, but none agrees. |
| 7 | `ambiguous_match` | More than one part agrees. |
| 8 | `conflicting_parts` | Another entry of the response contradicts the matched part. See [the match](#match). |
| 9 | `shared_provider_part_id` | The matched part of another item has the same provider part number. One stock number cannot count for two items. |
| 10 | `stock_not_reported` | `stock` is `null`. |
| 11 | `clock_unavailable` | The system clock failed, so the age is not known. |
| 12 | `observed_in_future` | The observation is more than 300 seconds after the time of the check. |
| 13 | `stale` | The response is older than the limit. An age equal to the limit is fresh. |

The time is the last test. So a reason of the time says that all else is known, and the report still shows the observed stock. `response.freshness` gives the state of the time for each response, also if another reason applies.

For `conflicting_parts` and `shared_provider_part_id`, `available_stock` repeats the entry that matched. It is not a confirmed number.

`retry_after_s` is only a statement of the provider. Copperline does not wait and does not try again.

## Report

The report has the schema `copperline.stock-check.v1`:

- `summary`: the outcome in one line. It also says if the response is synthetic or a manual entry, and if the time is from `--as-of`.
- `as_of`, `as_of_source` (`argument` or `system_clock`) and `max_age_hours`.
- `request` and `response` with a `content_hash` of the bytes of each file. `response` also has the provider, the origin, the time, the freshness, the age and `results_not_requested`.
- `live_lookup`: `enabled` and `contract_verified` are `false`.
- `counts` for each verdict.
- `items`, in the order of the request: the identity, the references, `requested_quantity`, `verdict`, `reason`, `provider`, `provider_part_id`, `observed_at` and `available_stock`. A value that is not known is `null`.
- `result_count`, `exact_match_count` and `other_part_count` for each item.
- `currency`, `price_breaks`, `applicable_price_break`, `assembly_type` and `retry_after_s`, only if the response states them.
- `not_checked`: what the result does not show.

`applicable_price_break` is the last price break that the requested quantity reaches. It is `null` if the quantity is below each one. Copperline does not calculate a total price.

The content hash finds a changed file. It is not a signature.

## Unsupported fields

These have no member in the formats. A file that has them is invalid.

- Stock for each warehouse or region, stock reserved for the account, and incoming stock
- Lead time, minimum order quantity, order multiple and reel size
- Assembly fees, extended part fees, tax, duty and shipping
- Lifecycle state, data sheet links, parameters and images
- Alternative or recommended parts
- Any field name of the provider. No contract was read, so none is known.

## Live lookup

Live lookup is off. Copperline contains no network code for it, no credentials and no JLCPCB field names. Nobody has verified a live lookup.

The public JLCPCB pages were read on 2026-12-23:

| Subject | What the public pages say |
| --- | --- |
| Access | You need a JLCPCB account and an application at [api.jlcpcb.com](https://api.jlcpcb.com/). That page says "apply for free API access". The [help article](https://jlcpcb.com/help/article/jlcpcb-online-api-available-now) says that "not all applications will be approved" and that the review uses previous orders and the business situation. |
| Content | "specifications, availability, and pricing" of the parts library, without field names |
| Endpoints, authentication, error codes, rate limits | Not found. The [public documentation page](https://api.jlcpcb.com/docs/start) has no content without an account. |
| Data use | No API terms found. The [general terms](https://jlcpcb.com/help/article/Terms-%26-Conditions) limit copying of site information and permit "personal, informational, and noncommercial purposes only". They do not name stock or price data. Ask JLCPCB before you store or share it. |
| Accuracy | The general terms do not guarantee "the currency or accuracy" of site information. |

Third-party client code exists. It is not a contract, so Copperline does not use its endpoints or field names.

### Authorized live verification

Do these steps before the live adapter is enabled. A person with an approved account must do steps 1 to 3.

1. Get approved API access. Read the API documentation and terms behind the account.
2. Confirm in writing that the terms permit this use, and whether a response can be stored. Do not commit real JLCPCB responses to this repository.
3. Record the endpoint, authentication method, field names, units, currency, error codes and rate limits, with the date and the document version.
4. Map each documented field to `copperline.stock-response.v1`. Leave out each optional field that the documentation does not define. `stock` is necessary, so it is `null` if the documentation does not define it.
5. Keep the credentials outside the project, prompts, logs and CI. Use only a read operation. Do not request a permission to order.
6. Query one part that is in stock, one with zero stock and one unknown part number. Compare each result with the JLCPCB website at the same time.
7. Cause a rate limit and a timeout only as the terms permit. Confirm that both give `unknown`.
8. A reviewer checks the evidence. Only then change the adapter.

Until then, a person or an agent with authorized access can write the response file. State its `origin`.

## Verification

No test needs a network, an account or a credential. All fixtures are synthetic.

| Claim | Test |
| --- | --- |
| Dates, clock failure, file rules, characters, references, limits, overflow, each verdict and reason, contradictions in a response, the summary, and no pass without fresh, exact and sufficient stock | `unit_stock` |
| The installed command for one recorded response per result, the age limits, the system clock, invalid input, unchanged files, and equal results of `check part` and `check requirements` before and after | `installed_stock` |
| Hostile input to both readers and the check | `fuzz_replay` and `engine-fuzz`, mode `stock` |
