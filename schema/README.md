# L3 data formats

The formats here are owned by PoniaIdent. Samplers (PoniaMDM and others) and the ingest side
(PoniaWeb's `ponia-l3` Worker) use them as they are; nobody keeps a copy that could drift.

| File | What | Who writes it | Who reads it |
|---|---|---|---|
| `l3-report-v1.json` | one batch a sampler sends (`POST /v1/reports`) | samplers | the ingest side |
| `l3-export-v1.json` | one line of the raw export (`GET /v1/export`) | the ingest side | PoniaIdent's daily aggregation |

## Commercial consent is fixed at upload

One flag, at three places, always meaning the same thing: **box 2 of the consent screen ("aggregated
results may be used in commercial versions") as it was when the batch was uploaded.**

| Where | Field | Who sets it |
|---|---|---|
| batch (`l3-report-v1.json`) | `consent.commercial` (boolean, required) | the sampler, from box 2 at the moment it uploads |
| stored report (ingest side) | one `consent_commercial` value per report, copied from its batch | the ingest side, once, when the report is accepted |
| export line (`l3-export-v1.json`) | `consent_commercial` | the ingest side, as stored |

The rule is deliberately simple:

1. **Choose before giving data.** A person can give data and refuse commercial use from the first
   upload on: box 1 on, box 2 off is a normal, fully supported choice. Box 2 is off by default.
2. **What is uploaded keeps the status it was uploaded with.** A report sent while box 2 was on stays
   usable commercially; one sent while it was off never becomes commercial. Changing box 2 later
   only decides how *later* uploads are sent; it changes nothing already uploaded.
3. **Withdrawal is a different thing.** Deleting one's data (`DELETE /v1/users/...`) removes the raw
   reports from every future aggregation, commercial or not; aggregates already published are counts
   and are not withdrawn. That is the only way to take data back.

What each side does:

- **Sampler (PoniaMDM).** Put `consent.commercial` = box 2 *now* on every batch it uploads. Reports
  waiting in the local queue have no consent of their own: they go out under the box as it is when
  they are sent, so one upload is one consent state and no splitting is needed. Say rules 1 to 3 on
  the consent screen in plain words, next to box 2, before the first upload, for example: "Box 2
  applies to what you upload while it is on. Turning it off later stops it for future uploads; what
  was already uploaded keeps the permission it was given. To take your data back entirely, use
  'Delete my uploads'." The binding wording is the consent text of docs/17 §8 (owned by
  PoniaIdent; the app renders it, it does not rewrite it).
- **Ingest side (PoniaWeb).** Store `consent_commercial` with each report from the batch it came in,
  never update it afterwards (a later batch with another value affects only its own reports), and
  export it on every line. A report with no stored value must be exported as `false`.
- **Aggregation (PoniaIdent).** The commercial data line counts exactly the reports whose
  `consent_commercial` is `true`; anything without the field counts as `false`.

## Raw export: `GET /v1/export?day=YYYY-MM-DD`

There is no R2: the ingest side keeps raw reports in D1 for 90 days, and a daily job in the
private repository `ponia2026/PoniaIdentL3` pulls them (`prototype/tools/l3_pull.py`), keeps a
private month by month archive for twelve months (`prototype/tools/l3_archive.py`) and aggregates
it. The code is here; the data and the schedule live only in the private repository. The endpoint:

| | |
|---|---|
| Request | `GET https://l3.ponia.org/v1/export?day=YYYY-MM-DD`, `Authorization: Bearer <export token>`, `Accept-Encoding: gzip` |
| Token | a separate secret (`L3_EXPORT_TOKEN` in the private repository `PoniaIdentL3`, the same value as a Worker secret). It is not a user token and opens nothing else |
| Day | UTC date of `received_at`. Any day still held may be asked for, repeatedly: the answer for a past day never changes except by withdrawal |
| 200 | gzip JSON Lines (`Content-Type: application/x-ndjson`), one `l3-export-v1.json` object per line, every report received that day, `accepted` and `quarantine` alike |
| 404 or 204 | nothing held for that day (no traffic, or older than the 90 day retention) |
| 401 / 403 | wrong or missing token |
| 429 / 5xx | the client retries later |

Rules for the ingest side:

- **Store `consent_commercial`.** Box 2 of the batch decides whether a report may enter the
  commercial data line, so the `reports` table needs a column for it (the D1 layout in docs/18 §4
  does not have one yet).
- **Export what was stored, as it was sent.** Field names are those of the report schema
  (`device` as an object, not `device_json`), plus `user_id`, `install_id`, `batch_id`,
  `received_at`, `state`, `consent_commercial`, `client_platform` and `schema`, and
  `"export": "poniaident.l3-export/1"` on every line. No other field: in particular no IP, no
  user token or its hash, no quota data.
- **Withdrawn reports are gone.** A `DELETE /v1/users/...` removes the rows, so they are not exported
  any more; that is what makes "withdrawal stops future aggregation" true without R2.
- **Quarantined rows are exported** with `state: "quarantine"`; the aggregation never counts them.

## Day index: `GET /v1/export/index`

Same token. `{"keep_days": 90, "last_export_day": "YYYY-MM-DD", "days": [{"day": "YYYY-MM-DD", "reports": N, ...}]}`:
every day the ingest side still holds. The puller fetches exactly these days, so a day held past the
usual window because it was never pulled is pulled too (the ingest side keeps unpulled days until
they are exported). Without an index, the puller asks for every day of its range.

## What the puller accepts

`l3_pull.py` brings every line to `l3-export-v1.json` before storing it (`normalize_export_line` in
`prototype/tools/l3_contract.py`), so the ingest side may serve its stored rows as they are: `null`
for an absent field, `device_json` as a string, `received_at` with milliseconds, no `export` marker.
One thing cannot be guessed: **a line without `consent_commercial` is taken as not consenting** and
stays out of the commercial data line (see "Commercial consent is fixed at upload" above). Until the
ingest side stores box 2, the commercial results stay empty.

## Withdrawal list: `GET /v1/revoked`

Raw reports older than 90 days exist only in the private archive, so a withdrawal has to reach it
too. Same token as the export.

| | |
|---|---|
| 200 | `{"users": ["u_..."], "installs": ["<uuid>"]}`: every person and machine withdrawn so far (at least for the last 13 months) |
| 404 | the endpoint does not exist yet: the archive is then only cleaned by the 90 day replay and the 12 month retention |

## What happens with it

Every day the private job pulls the last 90 days and the withdrawal list. Days within the last 85
replace what the archive holds for them (the ingest side is the truth there, so a withdrawn report
disappears); older days only add what is missing (the oldest day may already be partly purged);
withdrawn people and machines are removed however old; anything received more than twelve months
ago is dropped. The archive (month files, user_id and install_id included) stays in a release of the
private repository and is never published. The job then aggregates the whole archive (one vote per
person, at least 3 people and 3 machines, `prototype/tools/l3_aggregate.py`) and publishes counts
only to the public `l3-data` release of PoniaIdent: `l3_results.tsv.gz`, `l3_results_rollup.tsv.gz`,
their commercial-only counterparts and the manifests.
