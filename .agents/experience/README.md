# MeshX Agent Experience Ledger

Compact, cumulative project memory for AI maintainers (`<= 60` lines per card).

## Protocol
1. **Scan first:** Read `INDEX.tsv` before planning edits (~30 tokens per lesson).
2. **Load selectively:** Open only `EXP-###.md` cards matching your touched `Area` or `Symptom`.
3. **Add sparingly:** Create a new `EXP-###.md` + `INDEX.tsv` row only when you uncover a non-obvious root cause, build/CI trap, or invariant. Prefer adding an automated test/hygiene check alongside the card.
4. **Cite in commits (AI agents; optional for humans):** On non-trivial commits, include only the applicable trailer(s) below the commit body:
   - Applied existing lesson(s) only → include `Experience-Cited: EXP-002` and **omit `Experience-Added:`** (never write `none` or invent a duplicate card).
   - Recorded a new card → include `Experience-Added: EXP-010` (plus `Experience-Cited:` if prior cards also helped).
   - Neither applies → omit both trailers.
5. **Prune bloat:** If an invariant is fully covered by code/tests, keep the card concise and point directly to the enforcing test.
