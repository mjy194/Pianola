# Decode benchmarks

Measuring this decoder on a hybrid (P/E core) CPU with `powersave` governor is
easy to get wrong. Rules learned the hard way:

- **Pin to a P-core.** `lscpu`/`cpufreq` max frequency separates P-cores from
  E-cores; on the Ultra 9 185H, cpu12-15 are E-cores (3.8GHz).
- **Run long.** Short (3ms) runs let the governor ramp mid-measurement; the
  same binary then varies by +/-36% in cycles. Repeating the scan in-process
  (`scan_loop <file> <reps>`) drops the spread to ~7%.
- **Interleave A and B and take the median**, never a single run or a min.
- **Hybrid PMUs.** `perf stat -e cycles` expands to both `cpu_atom/*` and
  `cpu_core/*`; read the `cpu_core/*` line.
- **cycles / decoded-instruction**, not cycles / perf-instructions.

`scan_loop.c` is the harness: it linear-scans a corpus `reps` times and prints
the *per-rep* decode count, so cycles-per-instruction is
`cpu_core/cycles / (printed_count * reps)`.

`vex-optimization-2026-10-20.json` records the VEX/EVEX continuation:
all candidate trials (including rejected ones), final 20-corpus iced comparison,
hardware counters, profiles, paired timing confirmation, source patches and
self-contained benchmark/equivalence harness sources. Only the known-family
inline vector core is retained; scalar decoder object `.text` is byte-identical to the
continuation baseline. The report includes fixture hashes and exact oracle
outputs for the six added synthetic corpora.

`transaction-optimization-2026-10-20.json` records the parse-before-commit
continuation: all candidate timings and rejected regressions, the retained
25-corpus full/probe/iced comparison, nine-round controls with a byte-identical
baseline executable, hardware counters, guarded rollback tests and oracle
outputs. The retained implementation commits bare 64-bit vectors directly
after all fallible parsing, retains BMI staging, and avoids blanket clearing
of temporary results. VEX memory forwarding blocks fall from about eight to
one per instruction; integer controls pass. A remaining legacy SSE register
regression and the unoptimized vector probe path are explicitly reported.

`sse-register-optimization-2026-10-20.json` follows up the SSE register
regression: it records all five candidate experiments, a final 26-corpus
full/probe/iced comparison and counters showing about 188 -> 166 host
instructions per SSE-register instruction. Retained changes consume the
already-classified first 66/CS prefix and select register values into fixed
result slots. In-process paired controls share descriptor tables, inputs and
output addresses, include an identical baseline clone, and cover different
output alignments. Integer and VEX/EVEX memory gains are protected. The report
also includes the seven new oracle-probed boundary cases, 4,232,160-input
baseline/Release/ASan/pattern equivalence results and self-contained harness
sources. Earlier reports and their SSE regression numbers remain historical.

`memory-optimization-2026-10-21.json` continues from the post-SSE baseline.
It retains shared private checked-read/address-parser headers, allowing vector
emitters to inline memory parsing while scalar decoder object `.text` stays
byte-identical. It includes all four candidate experiments (three rejected),
the 26-corpus full/probe/iced comparison, paired A/A and output-alignment
controls, PMU counters, nine oracle-probed address boundary cases and expanded
SIB/truncation equivalence checks. The text/rodata growth of about 35 KiB and
the remaining gap to iced are explicit tradeoffs. Previous reports are preserved.

`compact-memory-optimization-2026-10-21.json` controls the preceding memory
optimization's code growth. The retained generator budgets inlining by
operand shape: basic two-operand vector forms keep full parsing inline,
while larger forms share the cold legacy-16 branch and expand visible hot
helpers. Only two common packed REG/RM shapes add a local mode-64 entry;
unrelated vector paths use the original dispatch table. The transaction boundary and ordinary parameter types are preserved.
Scalar source and object `.text` match the starting baseline; prefix bit
packing is rejected for a reproducible integer slow-path regression. The
report includes all candidate records, explicitly invalidated/superseded
incremental-build measurements, corrected clean rebuilds, 29 standalone iced
comparisons, paired A/A and link-layout controls, section sizes, PMU results
and 8,717,280-input baseline/Release/ASan/pattern equivalence checks.


`dispatch-optimization-2026-10-21.json` quantifies and reduces the bare64
vector collect/dispatch frames. It retains two incremental changes: a small
entry using the identical shared prefix collector, then inlining the shared
vector-prefix core into that entry. Local collect/dispatch frames shrink
from 200 + 88 to 120 bytes; the public 504-byte frame and emitter ABI remain.
Only the existing bare-vector fallback call target changes in scalar machine
code. Production text grows 2,576 bytes and rodata 256 bytes, with no extra
emitter table. The report includes per-step tests/iced comparisons, all 29
final corpora, three-build rollback/equivalence gates, PMU counters, matched
page and reversed-link A/A controls, and extended scalar-mix sampling that
does not reproduce the initial ~1% timing increase. No claim of iced parity.


`emitter-optimization-2026-10-21.json` quantifies outgoing argument traffic
and the remaining 24-byte memory temporary copy. The retained six-argument
SysV ABI eliminates three stack arguments, trading loads/stores for bit
operations. Immediate templates fix up committed output after every fallible
read, reducing rare RIP/EIP helper-call liveness. The normal copy and roughly
one forwarding block remain. Seven measured candidates include rejected
seven-argument packing, nine-argument reordering, and hot/cold local-copy
experiments. Production text grows 704 bytes, with no new table or readonly
data. Per-step iced/tests, all 29 final corpora, three-build rollback and
8,717,280-input equivalence gates, PMUs, source/library/executable bindings,
matched-page A/A and reversed-link controls are preserved.

`copy-optimization-2026-10-21.json` investigates the remaining 24-byte memory
payload copy and overlapping-store forwarding event. All nine candidates are
rejected; the final engine and generator equal the preceding retained baseline.
Exact field reads, packed headers and scalar replacement can remove forwarding
events but add work; compiler widening can also recreate them. Early snapshots
hide some EVEX latency but do not give a stable VEX/RIP win across output offsets.
The report preserves per-candidate tests and 17 iced comparisons, PMUs, paired
A/A/offset controls, the final 29-corpus comparison and Release/ASan/pattern
equivalence and rollback gates. Code size does not grow. A partial exited-143
measurement is explicitly scoped, and four post-extraction SFrame metadata
rewrites are documented with exact original-hash relinking and code/data proofs.
No new throughput gain or iced parity is claimed.

`address-intermediate-2026-10-21.json` compares iced's checked memory parsing
and direct result writes with Pno's rollback contract before evaluating compact
address intermediates. Three prototypes use a 16-byte record, an 8-byte record,
then a single 64-bit packed value across the final immediate check. All pass
correctness but lose overall throughput and are reverted; final engine code
and size equal baseline. The report includes local iced source/assembly evidence,
range analysis, per-step tests and 17 iced comparisons, PMUs, paired A/A/offset
controls, final 29-corpus results and three-build validation. Five oracle-probed
boundary goldens are retained, with 738,560 additional equivalence inputs and
1,521 guarded full/probe pairs. Stack figures use consistent accounting:
64 local + 40 saved-register bytes and 56 + 48 both total 104 bytes.

`read-optimization-2026-10-21.json` quantifies separate SIB/displacement reads
and repeated bounds checks, then retains only SIB+disp8 batching in h28.
A complete two-byte span uses one input load and cursor advance; rejected
spans preserve sequential TOO_LONG/TRUNCATED precedence through an error-only
helper. Early mod=1 SIB materialization removes generic displacement work.
Five-byte batching and a clamped-limit alternative are rejected. Shared address
and SIB text keep scalar machine code unchanged; production text grows only
272 bytes, with no new table or production alignment. The report includes five
per-step tests/iced comparisons, reader-model timing, PMUs, paired A/A/offset
and reverse-link controls, final 29 corpora, three-build validation and nine
new oracle-probed classification cases. Guarded pairs total 1,656 and the five
equivalence matrices total 9,487,547 inputs per final build. The 24-byte payload
copy remains; no iced parity is claimed.


`disp32-optimization-2026-10-21.json` continues from retained SIB+disp8.
It retains checked five-byte SIB+disp32 reads for known mod=2 h28 forms,
an error-only rejected-span helper and early SIB materialization/return.
Loads are exactly 1+4 bytes after both guards; sequential TOO_LONG/TRUNCATED
precedence and rollback remain intact. Production text grows 256 bytes;
tables and the 104-byte h28 frame are unchanged. The report preserves both
per-step tests/17 iced comparisons, the neutral reader microbenchmark,
all PMU samples plus full-scheduling summaries, paired baseline-clone/output-
offset and reverse-link controls, final 30 corpora and three-build validation.
It includes the oracle-probed EVEX disp32 fixture and unchanged 9,487,547-input
matrices/1,656 guarded pairs. Protected paths show no stable regression;
RIP immediate layout sensitivity and standalone ALU noise are disclosed.
The 24-byte copy and remaining gap to iced are explicit.


`rip-immediate-optimization-2026-10-21.json` diagnoses the preceding RIP-immediate
regression before changing code. The current path has one fewer retired
instruction and unchanged memory traffic versus the historical version;
unchanged-code relocation controls can reverse their relative timing.
It retains shared known-base RIP/EIP arithmetic only in h28, removing an
external fixup call and repeated base classification after successful parsing.
Scalar machine code stays identical; a precomputed-target variant that changed
scalar code is rejected. All three per-step tests/17 iced comparisons, layout
and paired baseline-clone/output-offset controls, PMUs, final 30 corpora,
three-build validation and executable bindings are preserved. RIP paired gains
are 5.16%/6.23% under forward/reverse linking and 4.99% versus the historical
reference. Production text grows 48 bytes, tables and the 104-byte fixed frame
are unchanged. The report includes raw standalone noise, scaling limitations
and a corrected manual preflight flag mismatch; no alignment padding ships.
The 24-byte copy and remaining iced gap are explicit.

`rip-tail-optimization-2026-10-21.json` quantifies the remaining RIP-immediate
work against the locally locked iced 1.21 decoder, then records nine sequential
production trials, each with tests, five equivalence matrices and 17 iced
comparisons. The retained implementation batches the checked disp32+imm8 tail,
uses an error-only rejected-span exit and writes IP operands directly after all
fallible reads. Terminal reg/IP emitters bypass the generic addressing frame;
inlining the remaining non-IP body removes a SIB tail jump and argument moves.
Shared post-success header commit bounds specialization: production text falls
1,264 bytes, GNU text including unwind falls 1,168, tables stay unchanged.

Final VEX/EVEX RIP counts fall 413/451 to 368/404 host instructions, with about
one whole-path forwarding block reduced to zero. Forward/reverse paired gains
are 6.84/6.13% and 7.97/9.63%; EIP gains 14.84/13.30%, although its whole-path
forwarding counter remains about 7→8. Final standalone RIP remains 23.7/18.4%
slower than iced. SIB8/32 improve under both link orders; integer/SSE/C5 measured
variations and standalone outliers are disclosed, with immutable scalar bytes.
The report preserves superseded trials and the first full audit, final 32
corpora, three-build 7/7 validation, 9,487,547 equivalence inputs per build,
six oracle/baseline-confirmed goldens, 50 goldens/1,742 guarded pairs, raw PMUs
and full-scheduling summaries, all source/executable bindings and reproduction
sources. The early 44-case trials are explicitly distinguished from subsequent
expanded-test replays. Non-IP memory retains its 24-byte intermediate/copy;
there is no production alignment padding or iced parity claim.

`rip-dispatch-optimization-2026-10-21.json` rebuilds the previous delivered
baseline from permanent report bindings after temporary artifacts were removed.
Unchanged-code tier kernels quantify generic lookup/dispatch/header work and
header stores; their preparsed inputs and loop costs are explicitly excluded
from causal latency claims. Five sequential trials each run tests, five
9,487,547-input equivalence matrices and 17 iced comparisons.

The retained version exposes only the small h28 terminal selector/IP body in
constant-64-mode callers, keeps complex memory parsing out of line, omits unused
info packing and commits metadata once for compile-time-known EVEX families.
Generic callers keep guarded header semantics. VEX/EVEX RIP host counts fall
368/404 to 320/373; forward/reverse paired gains are 15.43/14.90% and 7.17/7.26%.
Final standalone times 11.481/14.044 ns versus iced 10.807/12.948 ns leave 6.2/8.5%
gaps. Text grows 928 bytes, unwind shrinks 64, tables and scalar bytes stay fixed.

The report includes all rejected prototypes, raw outliers, final 32 corpora,
three-build 7/7 checks, existing 50 goldens/1,742 guarded pairs, oracle-probed
reconstructed fixture recipes, explicit five-fixture hash changes, PMUs plus
full-scheduling subsets, source/archive/executable bindings and reproduction
sources. Selected and final runtime sections match; final reverse code also
matches the fully measured selected reverse executable. Additional final SSE,
mixed-immediate and EVEX SIB32 pairs address standalone timing noise. Small
EVEX-register variation and the remaining non-IP 24-byte copy are disclosed;
no new table, production alignment or general iced parity is claimed.

## RIP prefix collection and validation (2026-10-22)

`rip-prefix-optimization-2026-10-22.json` preserves source snapshots, stage patches,
immutable artifact bindings, exact fixture recipes, prefix-only diagnostic models,
all raw timing/PMU samples and reproduction sources. All 35 fixture hashes and the
baseline runtime sections match the preceding report.

The shared collector body specializes only the already-classified bare 64-bit
C4/C5/62 entry; a second change combines inverted R/X/B extraction into one shift.
All encoding checks retain their order. Complete-decode host instructions fall
320→281→267 for VEX RIP and 373→330→323 for EVEX RIP. The unchecked prefix kernel
is a model only; VEX code generation gets worse, so validation is retained.

Final 32-corpus times are VEX 12.260→10.308 ns (iced 11.607) and EVEX
14.777→12.571 ns (iced 13.565). Forward/reverse paired changes are −16.69/−15.88%
and −16.10/−16.16%. Protected integer/SSE/C5/SIB paths show no stable regression;
all outliers, including a +1.08% reverse VEX SIB32 result, remain in the report.
Supplemental SIB32 pairs are −1.63/−0.89%. Real workloads and SIB still trail iced.

Text shrinks 704 B, read-only data shrinks 256 B, unwind grows 8 B (GNU text −952 B).
Scalar text/public functions remain identical. Tests include 64 goldens/1,819 guard
pairs, all 24 EVEX prefix bits, extra short/error-order inputs, and 32,949,435
matrix inputs per Release/sanitized/pattern build. Every build passes 7/7 tests.
Selected, final and CMake-registered delivery runtime sections are byte-identical.

## SIB staging and forwarding (2026-10-22)

`sib-direct-optimization-2026-10-22.json` records the previous delivered source
and corpus bindings, width-overlap/checked-tail models, all seven prototypes,
two final checkpoints, raw PMU/timing records and reproduction sources.

The retained h28 SIB mod1/2 entry defers field materialisation until all checked
reads succeed. It keeps raw SIB/disp/imm values, then writes the final operand,
removing the 24-byte staging copy and approximately one store-forwarding block.
Early existing ModRM checks avoid repeated mode work on fallback; original
terminal order and fallback parsing stay intact. Merged guards, prefix snapshots,
smaller fallback and selector-routing alternatives were not retained.

Forward/reverse paired gains for VEX SIB8/SIB32 are 5.39/3.40% and 10.67/10.27%;
EVEX gains are 1.20/4.82% and 4.75/5.42%. Full 36-corpus standalone medians and
iced values are tabulated in `pno/docs/TESTING.md`. Scalar/SSE/C5/RIP checks pass;
the integer/vector mixed stream retains small diagnostic-layout variation,
explicitly reported alongside every outlier. No universal zero-regression or
iced-parity claim is made.

Native text grows 848 B (0.62%), unwind/header another 120 B; tables are unchanged.
The direct frame is 48 B versus the old104 B, excluding return addresses.
Three-build 7/7 checks each cover 32,949,435 equivalence inputs, 68 goldens and
1,861 guarded pairs. Selected and delivered standalone/paired runtime sections
match. Other operand shapes and SIB mod0 can retain staging.

## Mixed-stream layout regression (2026-10-22)

`mixed-layout-optimization-2026-10-22.json` preserves two references, six source
prototypes, a fixed-address redundant-store NOP diagnostic and all raw timing/PMU
records. The final `final-cold` stage uses known64-bit-mode SIB materialisation,
commits the immediate after all fallible reads, then maps address fields, and
marks only the two error-only SIB exits cold. The save area shrinks48→32B; native
text shrinks208B and GNU text136B including extra unwind information. No production
alignment or binary patch is used. `delivery` and `balanced` are unselected checkpoints.

Residual slowdowns are under about0.5% over natural/page/
reverse links and output offsets0/8/32, with each overall result improved. Full36
iced comparisons,23 protected corpora, long RIP and mixed-reference checks,
three-build7/7 tests,32,949,435 public and887,808 private matrix inputs per final
build and exact runtime bindings are documented in `pno/docs/TESTING.md`.
16/32-bit semantic support stays in the shared fallback; no timing improvement
is claimed for those modes or all untested layouts. All outliers remain visible.

## SIB commit alias information (2026-10-22)

`sib-commit-optimization-2026-10-22.json` continues from the exact `final-cold`
runtime and unchanged 39 corpora. Exclusive cycle samples put about 24–26% in
the SIB emitter and 54–57% in the inlined prefix/dispatch/header entry. SIB
store-forwarding events remain near zero; the remaining gap includes more
instructions and stores than iced, rather than the already removed payload copy.
These boundaries differ from iced's inlining and are not additive cycle models.

The retained change gives the always-inlined, post-read commit helper private
no-alias information. It removes a duplicate transaction flag store and about
two retired host instructions per target decode. There is no new call, table,
production alignment or padding; the 32-byte save area and total native text
size stay unchanged. Every text-byte change is confined to the private SIB
function. Single-write displacement prototypes were tested but not retained:
some change other emitters/layouts, and another performs an unnecessary multiply
on EVEX disp32. Raw successes, regressions and A/A variability are preserved.

The report includes per-step tests and iced comparisons, final protected-layout
pairs, full-scheduling PMU subsets, source/runtime bindings and reproduction
sources. Exact results and validation limits are in `pno/docs/TESTING.md`.

## Vector entry dispatch and header (2026-10-22)

`entry-dispatch-optimization-2026-10-22.json` starts from the exact preceding
SIB-commit runtime and39 unchanged corpora. Source-attributed cycle samples,
rechecked with a second period, locate about15–18% of whole-loop cycles in prefix
parsing,25–34% in dispatch/ModRM/width/call preparation,2–6% in header commit and
4–8% in save/restore. These approximate work locations are not additive costs.
The anomalous first EVEX SIB32 sample remains visible.

The retained changes skip an EVEX recheck for known VEX, commit lock0 for validated
vector prefixes, and prepare mandatory ModRM/shared width early for the generated
four-operand shape. VEX0F/C5 uses generic preparation and the existing table.
Prefix validation, fixed128 handling, VZERO validation and BMI fallback remain.

The initial `early-shape`/`final` checkpoint is explicitly rejected: C5 register
reverse offset8 regressed +0.81%, then +2.03% in the long followup. The selected
`map-table`, delivered as `delivery`, fixes that case; all old records remain.
`map-prepare` is another unselected checkpoint with extra duplicated code.
Only `delivery-checks/validation.json` represents final three-build validation.

Each source step runs7/7 tests, six public matrices, real iced differentials and
25-corpus iced timings. The delivery rebuild expands to36 corpora and matches
selected runtime sections in standalone and three paired images. Final two-layout
25-corpus guards, long sensitive streams, targeted C5 checks, raw outliers and
failed-output/cursor tests are detailed in `pno/docs/TESTING.md`.

Final native text grows448B (0.32%), unwind88B and GNU text536B; no production
padding, alignment or new table is used. Scalar/public and unchanged SIB-emitter
code bindings are verified; other entry code and addresses can change. C5 may
retire more instructions while reducing branches and memory traffic, so acceptance
uses measured throughput rather than one event count.


### Entry prefix/dispatch follow-up — 2026-10-22

`entry-prefix-optimization-2026-10-22.json` measures the prior report's delivered
runtime, then records twelve rejected/intermediate source steps. **No production
optimization is selected.** Final is a clean rebuild of the initial baseline,
with identical source hashes and five runtime sections in standalone and three
paired images. Rejected-candidate speedups must not be attributed to final.

Repeated SIB sampling puts prefix parse/validation at15–20% of whole-loop cycles,
dispatch/ModRM/width/call at21–33%, and header commit at2–5%. These approximate
source locations include sampling skid; they are not independent removable costs.
Experiments cover row offsets, prefix fields/reads, cached keys, C5 splitting,
checked-first-byte forwarding and a compact exact-tag dispatch representation.
The latter saves13KiB rodata but adds hash/tag instructions and branches; it also
fails throughput guards. Full patches and generated metadata are retained by hash.

Every step has7/7 tests, four real iced semantic differentials with unchanged
unsupported sets, six public matrices (32,949,435 inputs), and25-corpus iced timings.
The last tag experiment expands standalone to28; checked-word and tag paired guards
use28, including generic SIB fallbacks. Final36-corpus iced timings are A/A.
Final three-build semantic validation and private transaction matrices are included.
All CPU-heavy work is serialized. Paired variants retain their own table objects;
diagnostic page alignment is byte-verified, never applied to production.
Original outliers, longer rejection followups, PMU scheduling coverage, prior-report
bindings and source snapshots remain available. See `pno/docs/TESTING.md` for scope.

### Actual iced entry/prefix representation comparison — 2026-10-22

`iced-prefix-optimization-2026-10-22.json` binds the actual timed registry
iced-x861.21.0 sources, prior delivered baseline, all candidate snapshots,
full native single-step traces, PMU scheduling coverage and unfiltered timings.
**No production optimization is selected.** Five source variants are rejected;
final is a clean rebuild of baseline. Candidate EVEX gains are not final gains.

Representative SIB dynamic instruction counts are337/390 for PNO VEX/EVEX and
242/313 for iced; combined entry/prefix/dispatch/header costs224/265 vs174/218.
These exclude the harness and apply to the first valid fixture instruction,
not corpus-average cycles. Iced public entry alone is not consistently cheaper.
It also expands fields, uses several handler lookups, and has different invalid
output/cursor semantics, so early public output writes cannot be copied safely.

Experiments cover compact raw P2, deferred mask/zero, a private header commit,
a two-byte output-ready pair, and raw-position EVEX register extensions.
Each has7/7 Release tests,4 real iced differential sets,6 public matrices
(32,949,435 inputs),28-corpus iced timings and private-state equivalence
(21,307,392 cases with equivalent representation-aware inputs).
Paired guards use two link orders, output-buffer offsets of 0/8/32 bytes and
an identical control. The offsets are relative to 64-byte-aligned output storage;
the input byte buffer is not offset. These checks cover output-buffer alignment;
coverage varies by rejected stage and is explicitly preserved in raw records.
Packed-header has full28-stream guards and targeted/partial long rechecks;
raw-ext has13-stream guards plus long VEX/integer/SSE rejection followups.
The packed-header long sequence stops once protection fails, not after completion.
Its repeated C5-store regressions of +1.68%/+1.51% correspond to output-buffer
offsets of 8/32 bytes, respectively; they do not describe input-stream alignment.

Final36-corpus timing is A/A. Release, ASan/UBSan, pattern-initialized builds,
Debug-O0, source/generator checks, public/private rollback matrices and runtime
identity proofs are recorded. All CPU-heavy work is sequential. No production
alignment/padding is introduced; diagnostic alignment retains object byte proofs.
