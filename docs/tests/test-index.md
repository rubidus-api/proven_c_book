# Test Index

| ID | Purpose | Command or method | Status |
|---|---|---|---|
| T001 | Build the Korean and English editions | Project build script documented in `README.md` | active |
| T002 | Compile and run chapter examples | Project example-check script | active |
| T003 | Check links, structure, and generated-edition consistency | `scripts/project-check.sh` | active |
| T005 | Exercises: kind/form/level, ratios, chapter minimums, mixed practice, order, both editions, answer code and gist on finished parts (RFC-0065) | `python3 scripts/check-exercises.py --self-test`; live: default (finished parts) and `--strict` | active |
| T004 | Section-order allow list: listed site leaves the review list, unlisted stays, stale line reported (RFC-0063) | `python3 scripts/section-map.py --self-test`; live: `--check` | active |

Add a detailed case under `docs/tests/cases/` when a check needs fixtures or a longer
procedure. Keep run logs out of this index.
