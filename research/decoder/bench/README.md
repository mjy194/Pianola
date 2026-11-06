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

### Dispatch and shape-width preparation — 2026-10-22

`shape-preparation-optimization-2026-10-22.json` records the resumed validation
of EVEX-only static immediate-shape width policy. **The candidate is rejected;
final production sources and five runtime sections equal the committed baseline.**
Candidate gains must not be attributed to final.

Baseline first-instruction traces attribute 22/18 instructions to VEX/EVEX key
construction plus lookup, and 10/11/12 to VEX/EVEX/C5 width preparation. These are
inline-source instruction counts, not removable cycle percentages. Iced's typed
handlers carry register bases, code and EVEX tuple policy, but still use forwarding
and table loads. The candidate removes one instruction from representative EVEX
SIB/RIP paths, leaves VEX/C5 counts unchanged, and reduces text by 16 bytes.
The 120-byte entry stack allocation and metadata sizes do not change.

EVEX SIB+disp8 short paired results improve 0.34%/0.32% in the two link orders;
long results improve 0.02%/0.46%. However, the integer/SSE/vector-memory mixed
stream at output-buffer offset 0 slows in all four collections: short forward
+0.71%, short reverse +0.36%, long forward +0.33%, long reverse +0.68%. Identical
controls are -0.08%/-0.84%/-0.41%/+0.46%, respectively. This is a conservative
rejection of a marginal, layout-sensitive tradeoff, not a claim of statistical
significance or a universal regression. C5 and RIP anomalies mostly do not repeat;
neutral results and outliers are retained.

The earlier temporary experiment directory was lost during interruption. This
report uses fresh candidate measurements, recovered fixtures verified against
prior hashes, and baseline traces bound to identical source/runtime sections.
Earlier discarded shape variants are not reconstructed or used as acceptance
evidence. Fresh artifacts are in the persistent workspace `.work/shape-20261022`.

Validation includes 36-corpus before/after/iced/probe timing; 28 paired streams in
both link orders at output-buffer offsets 0/8/32 bytes; targeted long followups;
public/private rollback matrices; Release, ASan/UBSan, pattern-init and Debug-O0
tests. Offsets are relative to 64-byte-aligned output storage; input bytes are
not shifted. Diagnostic alignment is byte-verified and never applied to production.
Final runtime identity is verified; no additional final A/A timing is claimed.


### BMI result commit and slow-integer diagnosis — 2026-10-22 (completed Oct 23)

`bmi-slow-optimization-2026-10-22.json` records three rejected candidates.
**Final production decoder sources and runtime sections equal baseline.** Only
three oracle-confirmed RORX transaction tests and diagnostic documentation remain.
No candidate improvement is attributed to final.

The original `bmi` fixture repeats ANDN, not all BMI instructions. Initial baseline
costs were 25.64 ns/instruction vs iced 9.52; slow mix was 20.39 vs 7.56. Split
fixtures identify SHLD, XADD and LOCK ADD as expensive, while BSF already takes the
fast path. First-instruction visits after collapsing REP iteration stops are
PNO/iced: ANDN 407/201, SHLD 392/125, XADD 380/108, LOCK ADD 350/162, BSF 153/135.
Raw SHLD/XADD traces contain seven additional REP stops. These counts are not
PMU retired instructions, cycle percentages, or corpus averages.

ANDN visits: public entry 71, vector entry including prefix/lookup 92, BMI bridge
86, BMI decoder 123, finishing 35. The first candidate completes every fallible
read, including RORX's final immediate, before directly writing output. It removes
152-byte instruction staging/initialization/copy; bridge visits fall to 44, total
to 365, explicit bridge stack allocation 176→24 bytes. Candidate `.text` shrinks
192 bytes, GNU aggregate text 208 bytes. Final text remains baseline 138659 bytes.
SHLD/XADD each spend 127 visits in the public attempt before general decoding;
general decoding repeats prefix/width preparation and commits a staged result.
Iced uses specialized handlers with fewer construction/commit steps. Source roles
overlap: native-function counts must not be labeled pure dispatch or pure stores.

The second candidate removes operand temporary clears from BMI and three general
paths. It improves target throughput but expands the BMI helper 156 bytes and
moves the unchanged public entry by 160 bytes; SSE register timing regresses
1.07%/1.48% in two link orders. The third restricts clear removal to general paths,
keeps about 10% slow-mix improvement and fixes SSE, but long scalar-mix results
regress 0.79%/0.65% (identical controls 0.07%/0.29%). Both are rejected.

The first candidate alone improves standalone ANDN 25.95→19.45 ns, iced 9.38;
BMI family 25.89→19.26, iced 9.50; BMI memory 27.24→20.62, iced 11.31. These are
25.0%/25.6%/24.3% candidate gains; remaining iced gaps 107%/103%/82%. Slow mix is
18.10→18.21 vs iced 7.14, not an improvement. Paired ANDN gains are 26.88%/25.80%.
However, RIP long paired changes are +0.38%/+0.27% (controls +0.05%/+0.02%).
All-baseline role calibration is -0.05%/-0.03%, so it does not explain away this
small repeated regression. Scalar long timing also remains sensitive. Under the
no-regression constraint, the first candidate is conservatively rejected too.
This is not a claim of universal statistical significance or an identified cache
stall. Standalone outliers and neutral/reversed results remain in raw evidence.

Each candidate has Release tests, four real-binary iced differential checks,
public equivalence matrices and before/after/iced/probe timing. The direct-result
candidate has 18-stream paired protection in both link orders at output-buffer
offsets 0/8/32 from 64-byte-aligned storage; input buffers are not shifted. Its
long followups cover RIP/scalar/SHLD/ls, with separate all-baseline RIP/scalar role
calibration. Earlier pilots and rejected stages have different recorded coverage.
Diagnostic page alignment retains each variant's own tables and object-byte proofs;
no production alignment/padding is introduced. All CPU-heavy work is serialized.

Both direct-result candidate and restored final pass Release, ASan/UBSan,
pattern-init and Debug-O0 tests (7/7 each), seven public matrices (53,396,667 inputs)
and private vector checks (21,307,392 inputs) in the first three builds. Successful
comparisons use active fields; failures compare all output bytes and cursor/IP.
Three new RORX cases bring transactions to 71 cases/1888 guarded full/probe pairs.
Final source and five runtime sections match baseline. No additional final A/A
performance run is claimed. The report retains candidate source snapshots, timings,
trace correction, rejected variants, calibration and final restoration evidence.


### Slow-integer repeated dispatch — 2026-10-23

`slow-dispatch-optimization-2026-10-23.json` records three rejected experiments.
Final decoder source and five runtime sections equal baseline; no production
optimization from this experiment remains.

SHLD/XADD each spend 44 instruction visits in the declining fast core (127 in the
whole public entry); LOCK ADD spends 15 (94). General prefix collection costs
26/26/48 visits, and width preparation 12 each. Width preparation and much of LOCK
prefix state construction are necessary, not duplicated work. Redundant work is
classification already attempted by the fast core, followed by outer opcode-table
lookup and dispatch into the 0F table. Counts are first-instruction visits with REP
iteration stops collapsed, not PMU retired instructions or cycle percentages.
Baseline traces are reused only with identical binary/source binding; candidates
have fresh traces.

| Candidate | SHLD/XADD/LOCK visits | .text delta | Result |
|---|---|---:|---|
| baseline | 392 / 380 / 350 | 0 | retained |
| bare 0F bypasses collector | 380 / 369 / 359 | +80 bytes | rejected |
| bare 0F enters two-byte body directly | 344 / 342 / 352 | +1072 bytes | rejected |
| 0F terminal case in existing collector | 385 / 373 / 351 | +800 bytes | rejected |

The first candidate improves SHLD about 0.3–1.0% and XADD 1.9–2.6% in paired
measurements, but slows LOCK ADD 12.8–15.8% and the slow mix 2.3–2.7%. The second
removes more visits, yet standalone SHLD/LOCK/slow mix changes are +4.8/+16.3/+2.2%.
The third's corresponding standalone changes are -0.9/+19.5/+1.2%. Standalone
samples are noisy; they are not presented as universal regression percentages.
The latter candidates also expand GNU size aggregate text by 1600/1432 bytes
(including unwind data), distinct from the .text growth above. The experiments
show that shorter source dispatch and fewer visits do not ensure cheaper compiled
execution. No particular cache or store-forwarding cause is proven here.

Every candidate has 7/7 Release tests, four real-binary iced differential sets,
six public matrices and 12-corpus before/after/iced/probe timing. A new 0F matrix
adds 26,738,688 inputs (all second opcodes/ModRM, three modes, eight prefix shapes,
lengths 0..16) with identical hash 5240ef74288ffd81 across all four versions.
Success comparisons use active fields; failures compare all output bytes/cursor/IP.
The first candidate also has four target streams paired in both link orders with
output-buffer offsets 0/8/32 relative to 64-byte-aligned storage, identical controls
and byte-proven diagnostic page alignment. Inputs are not shifted. Other candidates
were rejected before a full protection sweep; no unrun coverage is claimed.

Restored final passes Release, ASan/UBSan, pattern-init and Debug-O0 tests (7/7 each).
The first three builds pass eight public matrices (80,135,355 inputs) and private
vector checks (21,307,392), strict warnings and generator reproducibility. Source
and .text/.rodata/.data.rel.ro/.eh_frame/.eh_frame_hdr identity confirms restoration;
no extra final A/A timing is claimed. All heavy work is serialized, and no padding,
alignment or output/cursor contract changes enter production.


### LOCK ADD stack traffic and scheduling — 2026-10-23

`lock-stalls-optimization-2026-10-23.json` identifies a scheduling dependency behind
the previous dispatch regressions. All three new source candidates are rejected;
final production sources and five runtime sections equal baseline. Diagnostic ELF
edits, NOPs and scoped empty-assembly constraints are not shipped.

For the repeated `F0 01 08` fixture, baseline/bare0f/direct0f/terminal0f general
frames are 200/200/200/184 bytes. All save and restore six callee-saved registers.
General-function stack memory reads/writes are 23/27, 21/27, 25/29, 22/26 respectively
(excluding LEA). Scalar-stack/outgoing categories are not all proven register spills.
Whole-process normalized PMU initially measures 91.2/102.2/105.8/104.3 cycles per
decode. Terminal0f has fewer loads/stores than baseline, and fewer blocked-forward
load events: 74/71 and 7.12 versus 75/72 and 9.30. Thus neither frame growth, traffic
count nor blocked-load count alone explains its regression.

A fixed-address diagnostic replaces bare0f's one r11 spill/reload around finish with
callee-saved r15, dead until its unconditional restore. Two 2-byte NOPs preserve
addresses and add two retired instructions. Cycles change 102.49→101.90; this small
effect cannot explain the entire regression (it is not a pure zero-overhead spill
cost estimate). Four linked text offsets crossed with four dynamic stack gaps,
five alternating rounds, retain terminal0f's 12.5–19.9% slowdown. General/public
normalized instructions match across text offsets; this tests overall placement,
not every possible internal basic-block layout. Branch mispredictions are near
zero, and frontend supply events do not track the slowdown consistently.

The decisive diagnostic commutes two independent instructions in terminal0f:
store the temporary's displacement at [rsp+0x78] before its first 16-byte read at
[rsp+0x60]. The displacement value is zero in this fixture, not an encoded disp32.
The accessed ranges and registers are disjoint. Code size and all other bytes stay
fixed, with unchanged retired-instruction/load/store counts. Cycles fall
103.33→91.23; a separate frontend-counter collection gives 104.72→89.21 with near-zero
mispredictions. Forward-block events increase 7.11→9.00, demonstrating why counts
must not be treated as blocked cycles. The evidence isolates the temporary-copy
scheduling dependency; it does not assign an exact cycle cost to each individual
hardware hazard. PEBS conditional load samples are retained but not used to claim
stall-cycle shares.

Source experiments:

| Candidate | Target result | Rejection |
|---|---|---|
| direct operand construction in existing transaction buffer | LOCK paired -23.22%/-15.99%; PMU 88.72→68.07 cycles | SSE +2.20%/+1.52%, scalar +0.68%/+0.89% |
| unified register operand write after direct construction | LOCK -24.31%/-24.57%; PMU 91.51→69.18 | SSE +1.35%/+1.53%, scalar +1.10%/+2.59% |
| scoped temporary materialization on bare0f candidate | bare0f PMU 102.44→88.39, baseline 87.70; LOCK paired -3.29%/-3.27% | scalar +3.71%/+2.82%, SSE +1.76%/+1.57% |

Machine `.text` sizes are baseline 138659, direct 138563, unified 138451,
and materialization 138803 bytes; aggregate GNU size text also includes unwind changes.

Every source candidate has 7/7 Release tests, four real iced differential sets,
eight public matrices (80,135,355 inputs) and 20-corpus before/after/iced/probe timing.
Direct/unified have 18 paired streams in both link orders; materialization has four
rejection targets. Output-buffer offsets 0/8/32 are relative to 64-byte-aligned
storage; input is unshifted. Identical controls and all raw outliers remain. The
standalone runs show host noise; percentages are not universal guarantees.

PMU events use explicit cpu_core on CPU0, five alternating rounds, whole-process
counts divided by count*(1+warm+reps), including small harness/startup overhead.
Diagnostic patches have byte proofs and disjoint-register/range or dead-register
arguments; they are not claimed to have the full production equivalence matrix.
PEBS uses ldlat=3, period1009, -d -W, one record per version; conditional samples
with many zero weights are not whole-stream latency attribution. All heavy work
is serialized. Page alignment is diagnostic only and object-byte verified.

Restored final passes four build configurations (7/7 CTest each); the first three
pass eight public matrices plus private vector checks (21,307,392). Strict warnings,
generator reproducibility and source/five-section runtime identity pass. No extra
final A/A timing is claimed, and rejected target gains are not final gains.

All three source candidates also have normalized public decode/probe disassembly
identical to baseline except addresses. Their ordinary/SSE regressions therefore
remain a code/data-placement concern rather than extra public-entry instructions;
this does not identify a particular cache-set mechanism.


### Public-entry isolation experiment (2026-10-23)

Evidence: [entry-isolation-optimization-2026-10-23.json](entry-isolation-optimization-2026-10-23.json).
All three source candidates were rejected; production decoder source is restored
to the original baseline. LOCK ADD gains below are experimental, not retained gains.

The first layout puts only `pno_decode_general` in `.text.pno_decode_general`.
It moves public decode/probe from 0x98e0/0x122e0 to 0x33d0/0xbdd0 in the
standalone executable; their sizes remain 35,326/13,733 bytes. Their normalized
instructions are identical after removing relocation addresses. General decoding
also has identical normalized instructions and remains 25,861 bytes. This isolates
a placement effect, not extra fast-path work; it does not identify a specific
cache-set or frontend hazard.

| Experiment vs original baseline | LOCK ADD, forward/reverse | scalar mix | SSE register |
|---|---:|---:|---:|
| slow section only | -1.06% / -0.83% | +0.66% / +0.54% | +1.52% / +1.15% |
| slow section + direct transaction operand | -25.75% / -23.13% | +2.19% / +2.15% | +1.16% / +1.17% |
| slow section + public hot section, no operand optimization | -1.00% / -0.90% | +1.56% / +2.33% | +0.86% / +0.63% |

Within the first isolated layout, direct operand construction gives LOCK ADD
-25.53%, slow mix -6.14%, scalar -0.41%, SSE -0.10%, and ALU +0.15% in one
18-stream paired run. Public addresses stay fixed; probe machine bytes are identical.
Decode differs only in the relative call to the vector decoder, which still moves
by 96 bytes in the standalone binary. Thus this section does not isolate all
subsequent vector code. Relative-to-isolated success does not override regression
against the original baseline, and it is not a universal no-regression guarantee.

Five alternating PMU rounds give original/isolated/direct LOCK ADD cycles
90.98/90.28/71.66, retired instructions 359/359/362, loads 75/75/73 and stores
72/72/67. These are whole-process counts per decoded instruction including driver
and startup work; forwarding-event counts are not stall-cycle shares. Standalone
direct LOCK ADD timing is 14.75 ns versus iced 7.96 ns, with original baseline
20.28 ns in that collection; noisy standalone observations are retained in full.
Machine `.text` is 138,659/138,659/138,563/138,659 bytes for original, isolated,
isolated-direct and hot-isolated. GNU aggregate text for direct increases by 48
bytes because it includes other read-only/unwind sections.

Each source candidate passes 7/7 Release tests, four real iced differential sets,
and eight public equivalence matrices (80,135,355 inputs), followed by 18-stream
before/after/iced/probe timing. Slow-section-only has both link orders over all18
paired streams. Direct-vs-isolated has one18-stream paired run; direct-vs-original
and hot-vs-original have four rejection targets in both orders. No unrun full paired
coverage is claimed for those rejected variants; hot-plus-direct was not attempted.
Paired runs rotate before/after/identical-control, with nine80ms rounds and output
buffer offsets0/8/32 from64-byte-aligned storage. Inputs are unchanged. Diagnostic
page alignment covers every introduced text section and verifies object bytes;
no production padding or forced page alignment is retained. All heavy work is serial.

Restored final validation covers Release, ASan/UBSan, automatic-pattern initialization
and Debug (7/7 CTest each); the first three also pass all eight public matrices and
21,307,392 private vector checks. Strict warnings, generator reproducibility and
five runtime-section identity checks bind final code to the measured original
baseline. No additional final A/A performance run is claimed.


### Complete fallback isolation and fusion diagnosis (2026-10-23)

Evidence: [full-isolation-optimization-2026-10-23.json](full-isolation-optimization-2026-10-23.json).
All source candidates are rejected or superseded; production source is restored.
The LOCK ADD improvements below are experimental, not retained performance gains.

Seven diagnostic layouts independently relocate the `dec.c` text group (public
entries **and same-section helpers**) and `dec_vec.c` text, using unchanged object
instruction bytes and a fixed general-fallback address. Low-bit shifts 16/32 bytes
and the previous actual deltas +0x6510/-96 bytes are tested. The no-shift A/A cell
and identical controls are retained. This identifies group-placement effects, not
an exact cycle share for the public function alone. Diagnostic fixed addresses and
page alignment are never production changes.

For SSE, moving the entry group by +0x6510 gives paired -1.83% (control +0.23%);
moving only vector text by -96 gives +0.52% (control +0.08%). Independent runs and
controls vary, so these numbers must not be added into an attribution percentage.
PMU provides a clearer mechanism: original baseline / isolated entry / restored
entry / vector-only shift have 26/25/26/25 macro-fused instructions per decode.
Retired instructions stay 165.674 including driver overhead; retired slots change
139.69/140.69/139.69/140.69. Moving vector code alone does not recover the lost fusion.
The first SSE instruction has identical 162-instruction execution traces. One
plausible contributor is `cmp r8b,0x70` at decode+0x55ac: it and its following jump
straddle a 64-byte boundary in the adverse entry layout. The trace and aggregate
fusion count do not uniquely attribute all cycles to that individual pair.

A new executable `.pno_decode_slow` section puts general decoding after all ordinary
and vector `.text` under the tested ELF linker. Adding 32-byte decode/probe entry
alignment restores SSE fusion to 26 and reduces its PMU count from 27.62 to 27.20
cycles (original 27.32). It adds 32 bytes to `.text` in this build. Adding direct
RM operand construction in the existing private transaction buffer then leaves
**all 112,819 bytes of ordinary/vector `.text` identical**, with identical function
addresses. This fixes the earlier incidental 96-byte vector-code movement for
this change; it is not a guarantee about arbitrary future metadata/linker changes.

| Candidate | Relevant result | Gate outcome |
|---|---|---|
| complete slow section only | SSE paired +1.03% / +0.92% | rejected |
| complete section + 32-byte public alignment | SSE -0.06% / -0.45%; scalar +0.62% / +0.12% | scaffold, superseded |
| preceding layout + direct operand construction | LOCK -23.28% / -22.79%; slow mix -6.95% / -6.49% | SHLD +1.16% / +1.35%; rejected |
| direct construction + 64-byte public alignment | LOCK -22.88% / -24.38% | scalar +0.29% / +2.60%; SSE +0.90% / +2.31%; rejected |

For the 32-byte direct candidate, targeted long runs give scalar +0.51%/+0.08%
(controls +0.22%/-0.31%) and SSE +0.32%/-0.14% (controls -0.32%/-0.49%). Every
output-offset sample remains in the report; aggregate medians are not a claim that
each offset is unchanged. BMI and XADD do not show the repeated SHLD regression.
SHLD also changes 95.43→96.61 cycles in standalone PMU, with the same 401.013
retired instructions, 85.003 loads and 74.001 stores. Thus its regression cannot
be dismissed solely as the diagnostic page alignment. A unique cause within the
remaining SHLD layout sensitivity has not been established.

LOCK ADD PMU gives original / 32-byte aligned baseline / direct 91.14/90.81/67.02
cycles, loads 75/75/73 and stores 72/72/67; retired instructions are 359/359/362.
Direct standalone time is 15.27 ns versus iced 7.87 ns (original 19.81 ns in that
collection). PMU is whole-process CPU0 `cpu_core` measurement, five alternating
rounds, normalized by count*(1+warm+reps); driver/startup are included. Event counts
are not stall-cycle attribution, and single-binary timing outliers are retained.

Count both `.text` and `.pno_decode_slow`: original 138,659 bytes, complete section
138,648, aligned32 138,680, direct32 138,592, direct64 138,624. GNU aggregate text,
which includes read-only/unwind sections, is respectively 229,764 / 229,753 /
229,785 / 229,841 / 229,873. No enlarged production code is retained.

Validation/coverage: each of seven diagnostic layouts has eight public matrices,
guarded transaction checks and seven-stream iced timing. Each of four source
candidates passes 7/7 Release CTest, four real iced differential sets and eight
public matrices (80,135,355 inputs). First three candidates have 18-stream iced
comparisons; direct64 has 21. All have paired screening in both link orders (four
targets initially, six for direct64). Direct32 additionally has 18 paired streams
both orders, four long-run targets both orders, three extra BMI/SHLD/XADD streams
with iced and both paired orders, and six streams paired against aligned32.
No full paired gate is claimed for direct64. Output offsets 0/8/32 are relative to
64-byte-aligned output storage; inputs are unchanged. All heavy work is serial.

Restored final Release, ASan/UBSan, pattern initialization and Debug pass 7/7 CTest
each; the first three also pass eight public matrices and 21,307,392 private vector
checks. Strict warnings, generator reproducibility and five runtime-section hashes
bind final code to the measured original baseline; no extra final A/A run is claimed.


## 2026-10-23：libm 标量浮点 / FMA 覆盖扩展

报告：[`scalar-fma-coverage-2026-10-23.json`](scalar-fma-coverage-2026-10-23.json)。
基线为 `06338fc`，Oracle 和计时对手均为此前使用的本地 iced-x86 1.21.0。
按 libm 出现频率逐项增加 25 个 form（21 个操作，其中 VMOVSD 已有其他形式），
每步运行 CTest、四个真实语料 iced 差分、保护路径与新增路径的 iced 性能对比。
FMA4 的两个 W 顺序作为同一操作的配套形式实现；未扩展 EVEX 或 packed FMA。

| 新增能力 | 消除的 libm 未支持实例 |
|---|---:|
| VMULSD | 1,139 |
| VMOVSD xmm,m64 | 1,092 |
| VADDSD | 1,030 |
| 样本中的标量 FMA3/FMA4 形式 | 1,448 |
| VCOMISD | 246 |
| CVTSD2SS | 134 |
| VDIVSD | 78 |
| SQRTSD | 50 |
| 合计 | 5,217 |

同一 libm `.text` 样本共 143,370 条，未支持数 **6,670 → 1,453**，减少 78.2%；
这是出现次数，不是 ISA 覆盖率。libc/bash/ls 的未支持集合保持 0/1/50，
四个语料的已支持指令均无长度、操作数、寄存器、位移或立即数差异。

实现复用既有发射器，只有四种新 shape。VMOVSD 采用直接分派，经统一受检读取器读取 ModRM，
保证第 15 字节处 TOO_LONG 优先于 TRUNCATED；有效但未实现的寄存器兄弟形式
仍为 UNSUPPORTED。FMA3 精确 W 表独立于 WIG，FMA4
先读寻址、后读 /is4，完成全部可失败解析后才写结果。将新函数仅放入独立
section 仍会改变编译器排列；最终使用独立 `dec_vec_ext.c`。旧向量对象 `.text`
和公共 decode/probe 函数的未链接机器码与原始基线逐字节相同。
原 `.text` 仍为 138,659 B，新增 `.pno_decode_ext` 为 4,616 B（机器码 +3.33%）；
`.rodata` 增加 4,104 B，GNU size 的 text 合计增加 9,216 B。

探索阶段独立进程时序受到明显机器负载波动影响，完整原始记录保留在 JSON，
不以这些单轮百分比判定通过。最终在 CPU8 上执行 29 个语料的交替独立进程
对比，并进行同进程 before/after/control 复核：每种**输出缓冲区偏移** 0/8/32 B
各 9 轮、每轮每模式约 80 ms。control 为原始基线的第二份独立链接副本；它
衡量布局和测量波动，不代表输入偏移或 C5 回退处的字节位置。

| 保护路径 | 同进程 after / before 变化 | control / before 变化 |
|---|---:|---:|
| 普通整数混合 | -0.12% | -0.22% |
| SSE 寄存器 | +0.51% | +1.00% |
| C5 内存加载 | +0.12% | -0.34% |
| C5 内存存储 | +0.55% | +0.87% |
| VEX SIB disp8（vex_mem） | -0.22% | +0.12% |
| RIP 立即数 | +0.24% | +0.98% |
| VEX SIB disp32 | -0.26% | -0.47% |
| EVEX 内存 | -0.23% | -0.09% |
| 整数/SSE/向量内存混合 | +0.31% | +0.22% |

另以页对齐的相同机器码复核，普通整数混合 −0.07%、SSE −0.12%、C5 +0.30%、
RIP −0.30%、SIB disp32 −0.11%、EVEX 内存 +0.63%、混合流 −0.15%、
慢整数混合 −0.13%。普通链接布局下慢整数 after/control 分别为 +1.54%/+4.69%，
说明仅凭独立副本的位置不能判断代码退化；页对齐对照的 section 内容 hash 保持不变。

新增的 5,217 个指令实例按原顺序构成混合流，最终 PNO **18.71 ns/条**，
iced **15.87 ns/条**（PNO 约慢 17.9%）；基线不支持这些形式，不能计算其优化
前速度。保护路径没有新增入口指令，最终测量未发现可复现的显著退化；原始
对照波动和单独复核记录保留在报告中，不将亚百分比结果描述成绝对零退化。

Release、ASan/UBSan（环境限制下关闭 LeakSanitizer）、pattern 初始化均 8/8
CTest 通过；3,237 组保护页 full/probe 边界对照验证全输出/cursor/IP 回滚。
新增 70,656 个编码查询的有界矩阵，68,864 个 iced 有效输入中支持 51,968 个，
其余是尚未实现的相邻形式。新增形式不允许被 unsupported 豁免隐藏。
差分器新增标量语义名称/宽度检查；故意保留的错误 WIG 原型会被严格门禁拒绝，
证明同形状 SS/SD 误分派可以被检出。详细范围和限制见 TESTING.md。

## 2026-10-23：libm 第二批高频指令

报告：[`libm-frequency-coverage-2026-10-23.json`](libm-frequency-coverage-2026-10-23.json)。
本轮起点是上一节已接受的标量浮点/FMA 工作树，不是 Git HEAD；报告记录基线库 hash。
先统计剩余 1,453 个实例，按频率完成前三个操作，FSUB 同时覆盖两个寄存器方向。

| 新增能力 | 消除的 libm 未支持实例 | 新增路径 PNO / iced（ns/条） |
|---|---:|---:|
| VEX VXORPD，XMM/YMM、寄存器/内存 | 291 | 15.739 / 11.723 |
| FSUB ST(0),ST(i) 与 ST(i),ST(0) | 118（99+19） | 16.197 / 6.402 |
| FDIVRP ST(i),ST(0) | 71 | 16.730 / 6.779 |
| 合计 | 480 | — |

每行性能来自本步骤同批七轮中位数，不横跨批次比较绝对耗时。
libm 同一 143,370 条样本未支持数 **1,453 → 973**，剩余缺口减少 33.0%；
libc/bash/ls 未支持数为 **0/1/49**，ls 也补上一条 FDIVRP。
这是出现次数，不是 ISA 覆盖率。本轮未修改 Lift。

三个 form 复用现有发射器，FSUB 与 FADD 共用 D8/DC 的寄存器顺序，
FDIVRP 与 FDIVP 共用 ST(i),ST(0) 的构造模板；描述表的操作仍各自独立。
发射器保持 72 个，key 表保持 33 个。`.text` 仍为 138,659 B，
`.pno_decode_ext` 仍为 4,616 B；`.rodata` 80,712 → 80,832 B，增加 120 B。
两个向量对象的执行代码、公共 decode/probe 函数字节与本轮基线相同，
正式执行文件中既有 `pno_*` 符号地址也全部相同，无生产对齐填充。

三步各跑 8/8 CTest、四个真实程序 iced 差分、十组保护路径和新路径的 iced 计时。
最终扩展到 30 组保护流，包含上轮全部新增标量/FMA 实例组成的保护流。
所有已支持真实指令的长度、形状、寄存器、位移和立即数差异为零。
最终 ASan/UBSan、pattern-auto-init 均 8/8；LeakSanitizer 在沙箱中关闭。
35 个新增 golden 先经 iced probe 确认，guard-page 全部 3,373 对 full/probe
边界和 71 个专门事务案例通过，保持读取错误顺序及完整输出/cursor/IP 回滚。
有界矩阵覆盖 75,264 个输入，具体有效/未支持/INVALID 统计和限制见报告。

独立进程计时出现过 RIP +4%、整数 +4% 和整数大幅“加速”，原始样本全部保留。
同进程复制基线和对齐诊断用于区分波动；三个偏移 0/8/32 都是**输出缓冲区偏移**。
对齐诊断中十组保护路径累计变化为 −0.81% 到 +0.17%，其中 scalar/FMA −0.34%；
未对齐同进程中为 −0.17% 到 +0.58%，其中 scalar/FMA +0.58%，
对应相同基线副本为 +1.04%；没有复现独立进程中的明显退化。
不将这些小幅变化宣称为性能优化，两种布局的全部结果均保存在报告中。
新增 x87 路径本身仍明显慢于 iced，覆盖提升不意味着性能差距已经消除。

后续按频率的主要缺口：VSTMXCSR/VLDMXCSR 各 48、FSQRT 45、VUCOMISD 41、
VCMPSD/VBLENDVPD 各 40、ANDNPD 37、VCVTTSD2SI r32 34、UNPCKLPD 33。
这些形式以及 FSUB 内存形式仍未实现；报告含完整剩余分布。

## 2026-10-23：libm MXCSR / FSQRT / VUCOMISD

报告：[`libm-control-coverage-2026-10-23.json`](libm-control-coverage-2026-10-23.json)。
基线是上一节已接受的 VXORPD/FSUB/FDIVRP 工作树，报告记录库 hash。
按剩余频率分三步完成四条指令：

| 新增能力 | 消除的 libm 未支持实例 | 本步骤 PNO / iced（ns/条） |
|---|---:|---:|
| VSTMXCSR / VLDMXCSR m32 | 48 + 48 | 13.823 / 9.765 |
| FSQRT | 45 | 14.544 / 5.564 |
| VUCOMISD xmm,xmm/m64 | 41 | 12.549 / 9.675 |
| 合计 | 182 | — |

性能为各步骤同批七轮中位数，不横跨批次比较绝对值。libm 同一 143,370 条样本
未支持数 **973 → 791**；libc/bash/ls 维持 **0/1/49**，已支持项差异均为零。
新增路径仍慢于 iced，尤其 FSQRT；本轮扩展 Decode，不增加 Lift。

新增四个 form（255 → 259），只增加一个共享发射器（72 → 73）。MXCSR 共用
独立扩展发射器，在寻址前校验保留 vvvv 和 L=0；FSQRT 复用无显式操作数模板，
VUCOMISD 复用 VCOMISD 模板，并保持独立操作标识、fixed-128 和 W/L 忽略语义。
`.text` 保持 138,659 B，`.pno_decode_ext` 4,616 → 5,644 B（+1,028），
`.rodata` 80,832 → 81,632 B（+800）。公共 decode/probe、原向量对象 `.text`、
旧扩展发射器函数机器码逐字节不变。新增分组表移动了部分数据符号，报告保存
实际地址变化；不把“机器码不变”当作性能必然不变的证明。

每步运行 8/8 CTest、四份真实语料 iced 差分、11 组保护路径及新增路径的 iced 计时。
最后扩展到 31 组保护流，包含上一轮标量/FMA 和 VXORPD/FSUB/FDIVRP 实例流。
同进程 before/after/control 九轮对照使用三个**输出缓冲区偏移** 0/8/32，
十一组累计变化为 −0.31% 到 +0.29%；scalar/FMA −0.19%、上一轮 packed/x87 −0.31%。
未复现独立进程中 RIP、EVEX 或 packed/x87 的明显退化；原始波动全部保留，
不将这些小幅变化解释为优化收益。本轮未增加生产布局对齐。
完整独立进程批次另出现整数 +10.9%、SSE 内存 +2.4% 的异常；单独交替复测为
+0.1% / −0.1%，同进程复测为 +0.50% / −0.16%（整数基线副本 +0.31%），
没有复现原异常幅度。三组针对性复测原始数据也保存在报告中。

Release、ASan/UBSan、pattern-auto-init 均 8/8，沙箱下关闭 LeakSanitizer。
23 个有效 golden 均先由 iced probe 确认，另新增 15 个错误顺序/保留位用例；
共 86 个专门事务案例、3,661 对 full/probe guard-page 检查通过。
MXCSR 保持已有分组预读规则：缺少选择字节时返回 TRUNCATED；后续受检读取
保持 TOO_LONG 优先于 TRUNCATED。VUCOMISD 直接分派在长度上限缺少 ModRM 时
返回 TOO_LONG。测试分别锁定这两种路径，失败输出全字节、cursor、IP 不变。

有界矩阵 79,360 个输入：iced 有效 74,500、INVALID 4,860；有效项中支持 57,400、
未实现邻接形式 17,100，差异为零。INVALID 仅计数，不声称全面的非法编码等价。
下一批主要缺口是 VCMPSD/VBLENDVPD 各 40、ANDNPD 37、VCVTTSD2SI r32 34、
UNPCKLPD 33；完整剩余分布见报告。

## 2026-10-23：libm 比较、混合选择与转换

报告：[`libm-compare-convert-2026-10-23.json`](libm-compare-convert-2026-10-23.json)。
基线为上一轮已接受的 MXCSR/FSQRT/VUCOMISD 工作树，报告记录库 hash，不能用
Git HEAD 代替。按各编码形式的出现频率分八步实现，32/64 位配套形式一并补齐。

| 新增操作 | 消除的 libm 未支持实例 | 最终 PNO / iced（ns/条） |
|---|---:|---:|
| VCMPSD | 40 | 12.277 / 9.927 |
| VBLENDVPD | 40 | 12.666 / 11.237 |
| ANDNPD | 37 | 18.001 / 9.524 |
| VCVTTSD2SI | 36 | 13.042 / 10.001 |
| CVTTSD2SI | 55 | 19.386 / 10.551 |
| VCVTSI2SD | 21 | 13.386 / 8.995 |
| VCVTSD2SS | 16 | 11.949 / 8.953 |
| VCVTSS2SD | 11 | 11.320 / 8.511 |
| 合计 | 256 | — |

每行是最终版本对对应实际 libm 子流的同批七轮中位数；不是跨批次耗时比较。
整批 256 条新增实例构成的流为 PNO **15.422 ns**、iced **10.116 ns**，仍有性能差距。
同一 143,370 条 libm 样本未支持数 **791 → 535**；libc/bash/ls 维持 **0/1/49**，
四份真实语料的已支持指令差异全部为零。这是出现次数，不是 ISA 覆盖率。

新增八个操作、11 个 form（259 → 270），只增加两个隔离发射器（73 → 75）。
VCMPSD、VBLENDVPD、ANDNPD 和两个纯浮点转换复用既有模板。三个含 GPR 的
转换各有 32/64 位 form，descriptor.width 表示整数宽度，vec_width 仍为 128，
不增加实例字段或公共写回。VEX 整数转换 W1 目前只支持 64 位模式；16/32 位模式
的合法 W1 形式仍返回 UNSUPPORTED，不误标 INVALID。未扩展 EVEX 形式或 Lift。

VCVTSI2SD 初期漏入旧编译单元，导致 `.text` 增加 1,424 B；隔离修正作为独立步骤
重跑全部门禁，原型和原始计时没有删除。最终公共 decode/probe、原向量对象 `.text`
和旧扩展发射器机器码均与基线逐字节相同。`.text` 仍 138,659 B，
`.pno_decode_ext` 5,644 → 8,324 B（+2,680），`.rodata` 81,632 → 83,096 B（+1,464）。
WIG 表合并消除不必要副本，最终只多一个必要的 legacy 精确 W 表（33 → 34）。
生产未增加布局对齐，数据地址移动及完整 section 体积保存在报告中。

每个功能步骤和隔离/合表修正均跑 8/8 CTest、四份真实语料差分、12 组保护路径
及新增路径 iced 计时。最终扩大到 32 组，并逐项比较新增操作的初始与最终版本。
同进程 before/after/control 九轮对照的 0/8/32 均为**输出缓冲区偏移**；12 组
主要保护路径累计变化为 −0.12% 到 +0.39%，其中 C5 +0.12%、RIP −0.07%、
scalar/FMA +0.16%、上一轮 MXCSR/FSQRT/VUCOMISD 流 +0.23%。不把小幅波动算作收益。
独立进程计时有明显异常（例如初期 C5 +9%、最终 NOP +21.5%）；保留所有原始值，
并使用针对性复测和同进程基线副本复核，不根据单批计时断言退化或优化。

Release、ASan/UBSan、pattern-auto-init 均 8/8（沙箱下 LeakSanitizer 关闭）。
69 个有效 golden 先由 iced probe 确认，13 个新增错误/范围案例使事务套件达到
99 个专门案例和 4,337 对 guard-page 检查。尾部 imm8、/is4、保留位拒绝、
15 字节超长顺序以及失败的输出全字节/cursor/IP 回滚均通过。
矩阵共 102,656 个 64 位输入，有效 94,724、INVALID 7,932；有效项中支持 77,624、
未实现邻接形式 17,100，已支持差异为零。INVALID 仅计数，不是全面非法编码等价验证。
六个操作名/整数宽度负对照被拒绝，避免归一化寄存器掩盖 r32/r64 差异。

当前主要剩余缺口：UNPCKLPD 33、SQRTSS 31、FRNDINT/CMPSD 各 30、FPATAN 27；
完整分布及本轮支持范围限制见报告。

针对性复测中，NOP / SSE 内存 / RIP 的独立进程变化为 −1.1% / +0.0% / −0.6%，
同进程为 +0.03% / +0.06% / −0.51%，未复现原异常；详见报告 recheck 字段。


## 2026-10-23：UNPCKLPD / SQRTSS / FRNDINT / CMPSD / FPATAN

报告：[libm-legacy-coverage-2026-10-23.json](libm-legacy-coverage-2026-10-23.json)。
基线为上一轮比较/转换完成后的工作区快照，不是 Git HEAD。按实际 libm 频率
完成五个 legacy 操作、五个 form：535 → 502 → 471 → 441 → 411 → 384 个
未支持实例，新增覆盖 151 个；libm 已支持 142,986 / 143,370。libc/bash/ls
未支持数仍为 0/1/49，已支持指令的长度、形状、寄存器、位移、立即数差异为零。

下表使用最终版本、真实 libm 对应实例重复成流，与 iced 同批交替计时；单位
ns/条，倍率为 PNO/iced。这些路径仍明显慢于 iced，本轮没有宣称优化收益。

| 操作 | libm 次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| UNPCKLPD | 33 | 18.41 | 9.31 | 1.98× |
| SQRTSS | 31 | 17.46 | 10.08 | 1.73× |
| FRNDINT | 30 | 13.76 | 5.04 | 2.73× |
| CMPSD | 30 | 17.03 | 9.74 | 1.75× |
| FPATAN | 27 | 13.59 | 5.17 | 2.63× |

五项合并的 151 个真实实例流：PNO 16.73 ns/条，iced 8.44 ns/条。
每步均跑 8/8 CTest、四份真实语料差分、13 组保护路径和新增路径 iced 计时。
最终扩大至 33 组；另对照五项各自首次实现与最终版本，保留全部原始样本。
同进程 before/after/control 使用九轮和 0/8/32 **输出缓冲区偏移**，13 组主要
保护路径累计变化为 −0.18% 到 +0.80%；普通整数 +0.41%、SSE 寄存器 +0.04%、
C5 +0.34%、RIP +0.17%、SIB+disp32 −0.11%、混合流 −0.02%、比较/转换 +0.42%。
scalar/FMA 候选 +0.80%，同一基线副本 +1.41%，不将此波动解释为确定退化。
首步普通整数独立进程 +7.7% 异常经同进程复测为候选 +0.83%、基线副本 +1.11%。
最终异常路径另做针对性复测，原始值和复测值均保留，不依据单批波动下结论。

全程复用现有 75 个发射器与 34 个分派表，vector form 数 270 → 275。
公共 decode/probe、向量对象 `.text` 及旧扩展发射器机器码逐字节不变；既有函数
地址未移动。`.text` 保持 138,659 B，`.pno_decode_ext` 保持 8,324 B；
`.rodata` 83,096 → 83,328 B，仅增加 232 B。两个既有描述表地址移动 32 B，
详情见报告 layout / existing_layout，生产未加入布局填充。

新增 39 个 iced probe 确认的有效 golden、17 个专门错误顺序案例。
最终 116 个事务案例、4,782 对 full/probe guard-page 检查通过；Release、
ASan/UBSan、pattern-auto-init 均 8/8（沙箱关闭 LeakSanitizer）。覆盖三种模式、
REX 扩展、SIB/RIP、15 字节上限和尾部立即数；失败比较完整输出及 cursor/IP。
直接 opcode 路径保持 TOO_LONG 优先，x87 分组选择缺字节保持既有 TRUNCATED
优先。CMPSD 读取尾部 imm8 后再提交，使用最终长度计算 RIP 目标。

64 位矩阵 107,008 个输入：有效 99,076、INVALID 7,932；有效项支持 81,978、
邻接未实现形式 17,098，支持项差异为零。CMPSD 寄存器/RIP 各枚举全部 imm8。
INVALID 仅计数，错误次序由专门用例验证；五个操作名负对照全部被拒绝，避免
零操作数 x87 误映射漏检。本轮未增加 VEX/EVEX 兄弟形式或 Lift；上一轮非
64 位模式 VEX 整数转换 W1 的限制不变。

下一批主要缺口：VXORPS 24、FSUBR ST0/STi 22、FCMOVNE 和 FSUB m32fp 各 17、
FNCLEX 16。完整分布见报告 coverage.after。

针对性复测：慢整数/C5 store 独立进程变化为 −0.1%/+0.0%，同进程为
+0.26%/+0.17%；NOP 独立进程先 −5.8% 后 +7.4%，同进程为 −0.19%，说明
独立进程异常不能直接归因于本次修改。新增 UNPCKLPD/SQRTSS 相对两项刚完成
时的同进程变化为 +0.51%/−0.03%，未复现 SQRTSS 独立进程 +1.3% 的波动。
综合复测未发现可重复的明显退化，仍不把小幅测量差异视为性能收益。


## 2026-10-23：VXORPS / FSUBR / FCMOVNE / FSUB m32fp / FNCLEX

报告：[libm-x87-coverage-2026-10-23.json](libm-x87-coverage-2026-10-23.json)。
基线为上一轮五项 legacy 浮点完成后的工作区快照，不是 Git HEAD。
按高频形式逐项补齐，FSUBR 同时覆盖 ST0,STi（22 次）与 STi,ST0（7 次）；
本轮新增覆盖 103 个 libm 实例，未支持数 384 → 360 → 331 → 314 → 297 → 281。
libm 已支持 143,089 / 143,370；ls 未支持数 49 → 46，libc/bash 仍为 0/1，
已支持指令的长度、形状、寄存器、位移、立即数差异为零。

最终版本的真实 libm 对应指令流，与 iced 同批交替计时，单位 ns/条。
FSUB32 表示 FSUB m32fp；倍率为 PNO/iced。新路径仍有显著差距，本轮不宣称性能优化。

| 操作 | libm 次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| VXORPS | 24 | 11.98 | 9.11 | 1.31× |
| FSUBR | 29 | 14.83 | 5.66 | 2.62× |
| FCMOVNE | 17 | 14.31 | 5.48 | 2.61× |
| FSUB32 | 17 | 19.09 | 6.96 | 2.74× |
| FNCLEX | 16 | 13.91 | 5.03 | 2.76× |

103 个实例合并流：PNO 15.19 ns/条，iced 6.96 ns/条。
五个步骤分别跑 8/8 CTest、四份真实语料差分、14 组保护流及新指令 iced 计时。
最终保护集扩大到 34 组，包含上一轮五项 legacy 浮点，以及之前比较/转换、
scalar/FMA、整数、SSE、C5、RIP、SIB、混合流。另逐项比较本轮新增流的初始与最终版本。

同进程 before/after/control 九轮对照使用 0/8/32 **输出缓冲区偏移**，14 组
主要保护流累计变化 -0.47% 到 +0.92%。普通整数 +0.52%、
SSE 寄存器 +0.09%、C5 -0.10%、RIP +0.12%、
SIB+disp32 -0.09%、混合流 +0.92%、
上一轮浮点流 +0.25%、比较/转换流 -0.47%。
不把小幅波动当作优化收益。FSUBR 步骤浮点流独立进程曾 +7.3%，复测独立进程
+0.1%、同进程 +0.06%；FSUB m32 步骤整数曾 +12.2%，复测同进程候选 +0.51%、
同一基线副本 +0.49%。该步浮点流独立进程 +2.4%，同进程候选 +0.06%、副本 +0.05%。
全部原始样本和复测都保留，没有删除不利结果。

五个新 form 令 vector form 数 275 → 280，仍复用 75 个发射器和 34 个分派表。
公共 decode/probe、向量对象 `.text` 和旧扩展发射器机器码逐字节不变，既有符号
地址未移动。`.text` 保持 138,659 B，`.pno_decode_ext` 保持 8,324 B，
`.rodata` 83,328 → 83,528 B，仅 +200 B。未引入布局填充。
FSUB_M32 以独立 form 区分 m32fp，但复用 FMUL 内存发射器，避免生成重复代码。
FSUBR/FCMOVNE 分别复用 FADD/FCMOVE 的寄存器顺序逻辑，操作名保持独立。

最终 Release、ASan/UBSan、pattern-auto-init 均 8/8（沙箱关闭 LeakSanitizer）。
55 个有效 golden 经 iced probe 确认；44 个新增错误/范围案例令事务套件达到
160 个专门案例、5,459 对 full/probe guard-page 检查，失败比较完整输出及 cursor/IP。
x87 分组缺 ModRM 仍先 TRUNCATED，匹配后的受检读取保持原有超长/截断顺序。
64 位矩阵 112,256 个输入：有效 104,324、INVALID 7,932；有效项支持 86,315、
邻接未实现形式 18,009，支持项差异为零。INVALID 仅计数，不声称全面非法编码等价。
九个操作名/内存数据宽度负对照全部被拒绝；加强旧 FADD/FMUL/FCMOVE 的语义
检查，防止新操作误映射到旧操作时跳过比较。独立静态审查结论保存在报告中。

未扩展 EVEX VXORPS、FSUBR 内存、FSUB m64fp 或 Lift，保留此前非 64 位模式
VEX 整数转换 W1 的范围限制。下一批主要缺口为 FADD m32fp/MULPD（各 15）、
FISTP m32int/ADDPD/VADDSS（各 11）；完整分布见 coverage.after。

针对性复测：SSE 内存 / scalar-FMA / 整数-SSE-向量混合流的同进程变化为
+0.01% / +1.03% / +0.08%，对应同一基线副本为 −0.01% / +1.18% / +0.03%。
结合原始样本、基线副本和复测，未发现可重复的明显退化。
FNCLEX 初始/最终计时程序逐字节相同，其独立进程 +1.1% 也不能解释为实现退化。


## 2026-10-23：FADD m32fp / MULPD / FISTP m32int / ADDPD / VADDSS

报告：[libm-arithmetic-coverage-2026-10-23.json](libm-arithmetic-coverage-2026-10-23.json)。
基线是上一轮 VXORPS/x87 完成后的工作区快照，不是 Git HEAD。按15/15/11/11/11
的频率增加五个 form，libm 新增覆盖63个实例，未支持数281→218（143,152 /
143,370已支持），ls未支持46→37，libc/bash仍为0/1；已支持项差异均为零。

最终版本的真实 libm 对应指令流，与 iced 同批交替计时，单位 ns/条；倍率为
PNO/iced。FADD32/FISTP32 分别表示 m32fp/m32int。本轮完成覆盖，仍有解码开销差距。

| 操作 | libm 次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| FADD32 | 15 | 21.37 | 8.03 | 2.66× |
| MULPD | 15 | 20.69 | 10.72 | 1.93× |
| FISTP32 | 11 | 21.27 | 7.59 | 2.80× |
| ADDPD | 11 | 24.07 | 11.50 | 2.09× |
| VADDSS | 11 | 14.67 | 10.45 | 1.40× |

63个实例合并流：PNO 21.24 ns/条，iced 10.13 ns/条。
每步8/8 CTest、四份真实语料差分、15组保护流与新增流计时完成；最终扩为35组。
同进程 before/after/control 九轮使用0/8/32**输出缓冲区偏移**，15组累计变化
-0.50%到+0.89%。整数+0.44%、SSE寄存器+0.20%、
C5 +0.49%、RIP +0.08%、SIB+disp32 +0.39%、
混合流+0.04%、上一轮VXORPS/x87流+0.89%、
此前浮点流+0.18%、比较/转换+0.44%。
保留所有原始样本及复测，不把小幅波动当作收益。首步C5独立进程曾+5.2%，
复测同进程−0.13%；FISTP步骤整数曾+11.5%，复测独立进程−0.5%，同进程
候选+0.73%、同一基线副本+1.31%，未复现异常幅度。

vector form 280→285，发射器仍75、分派表仍34。公共decode/probe、向量对象
`.text`及旧扩展发射器机器码逐字节不变，代码段不增长：`.text` 138,659 B、
`.pno_decode_ext` 8,324 B；`.rodata` 83,528→83,728 B（+200）。
静态地址移动详见existing_layout，未加生产布局填充。FADD_M32复用FMUL内存
模板，FISTP_M32复用单内存模板；独立form区分数据类型，不改变动态地址宽度。
VADDSS固定128、WIG/LIG，包括16/32位模式W1，不继承此前整数转换的W1限制。

46个有效golden和85个错误/范围用例已确认，最终245个专门事务案例、
6662对full/probe guard-page检查通过；失败检查完整输出及cursor/IP。三种构建
均8/8，沙箱关闭LeakSanitizer。保留x87分组缺ModRM先TRUNCATED，flat受检
读取及SIB/位移的原有TOO_LONG/TRUNCATED次序。
矩阵119,492输入：有效111,416、INVALID 8,076；支持93,335、
邻接未实现18,081，支持项差异为零。INVALID仅计数，不声称全面非法编码等价。
加强从iced预期操作触发的语义核对，16个负对照拒绝旧形式误映射、浮点/整数
内存类型及m32/m64混淆。静态审查见报告review字段。

本轮未扩展FADD m64fp、FISTP m16/m64、VEX packed-double、EVEX VADDSS或Lift。
完整剩余缺口见coverage.after。

最终针对性复测：BMI/慢整数独立进程变化为−0.2%/+0.0%，同进程为+0.18%/+0.55%；
NOP独立进程由−13.8%变为+1.4%，同进程为+0.01%。结合基线副本和复测，
未发现可重复的明显退化，不把单批异常解释为收益。上一轮VXORPS/x87同进程
候选+0.89%，同一基线副本+1.13%。VADDSS初始/最终计时程序逐字节相同，
其+0.8%独立进程波动也不是实现改变造成的。

## 2026-10-24：FISTP m64int / ANDNPS / UNPCKLPS / MOVLPS store / FYL2XP1

报告：[libm-store-coverage-2026-10-24.json](libm-store-coverage-2026-10-24.json)。
本轮跨10月23日至24日。基线是上一轮FADD/MULPD/FISTP m32int/ADDPD/VADDSS
完成后的工作区快照，不是Git HEAD。按9/9/9/9/8频率新增五个form，libm未支持
实例218→174（143,196 / 143,370已支持），ls 37→31，libc/bash仍0/1。已支持项
所有差分为零；五步各跑8/8 CTest、四份真实语料差分、16组保护流及新增流计时。

最终版本与iced同批交替计时，单位ns/条；倍率为PNO/iced，取真实libm中对应
实例组成流。本轮补覆盖，新增路径仍有明显性能差距。

| 操作 | libm次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| FISTP m64int | 9 | 21.69 | 7.74 | 2.80× |
| ANDNPS | 9 | 20.32 | 9.27 | 2.19× |
| UNPCKLPS | 9 | 19.75 | 9.21 | 2.14× |
| MOVLPS store | 9 | 24.84 | 9.70 | 2.56× |
| FYL2XP1 | 8 | 16.14 | 6.04 | 2.67× |

44个实例合并流：PNO 20.81 ns/条，iced 8.85 ns/条。
累计36组保护流，16组同进程before/after/control九轮复测，0/8/32均指**输出缓冲区
偏移**，输入不随该参数移动。配对累计变化-0.72%到+0.86%；
整数+0.86%、SSE寄存器-0.17%、C5 +0.33%、RIP -0.36%、
SIB+disp32 -0.48%、混合流-0.11%、上一轮算术浮点流
+0.31%。小幅波动不计作收益；全部样本和基线副本control均保留。
MOVLPS步骤首次整数+8.5%、通用VEX内存+4.4%，独立复测约0%/−0.7%；RIP
独立复测仍+2.3%，同进程为−0.17%。FYL2XP1步骤control_float首次+2.5%，配对
复测−0.12%。最终追加独立复测：libc −0.1%、RIP +0.3%、整数−0.3%；整数同进程
约+0.8%，两种测法没有形成一致的退化证据。UNPCKLPS新增流首次到最终版本曾
+2.0%，独立复测+0.6%。全部累计与追加复测均在报告中，不声称逐样本零变化。

vector form 285→290，发射器75、分派表34、分组19不变。五项复用既有模板。
同时修复0F12误把MOVLPS load当成MOVHLPS寄存器形式接受：保留flat受检读取，
仅在该发射器写出前拒绝未支持的内存形式。`.text` 138,659→138,675 B（+16），
`.pno_decode_ext` 8,324 B不变，`.rodata` 83,728→83,992 B（+264）。
公共decode/probe机器码、旧扩展发射器正文逐字节不变，后续向量代码地址移动16字节；
未加布局填充。MOVHLPS有效寄存器形式和修复后的失败回滚另有回归覆盖。

新增42+6个有效golden、201个错误/范围用例；最终445个专门事务案例、
8351对保护页full/probe检查，三种构建均通过。错误保留x87组缺ModRM先TRUNCATED、
flat受检ModRM长度限制先TOO_LONG以及SIB/位移既有次序。矩阵125,192输入，
有效116,796、INVALID 8,396，支持97,396、邻接未实现19,400；支持项零差异。
INVALID仅计数。22组操作名、数据宽度和存储方向负对照均拒绝；LeakSanitizer因沙箱
关闭，ASan/UBSan仍开启。静态审查未发现本轮新缺陷，记录见review字段。

本轮未实现MOVLPS load、FISTP m16、未列出的VEX/EVEX兄弟形式或Lift。

## 2026-10-24：CMPSS / FCMOVNBE / VMULPD / FSUBR m32fp / FCOMP m64fp

报告：[libm-cmp-coverage-2026-10-24.json](libm-cmp-coverage-2026-10-24.json)。基线为上一轮 FISTP m64int/ANDNPS/UNPCKLPS/
MOVLPS store/FYL2XP1 完成后的工作区快照，不是 Git HEAD。按8/8/8/7/7频率
新增五个 form，libm 未支持实例 174→166→158→150→143→136，最终 143,234/143,370 已支持；
libc/bash/ls 未支持数保持0/1/31。每步8/8 CTest、四份真实语料差分、22组保护流
及新增流对比完成，支持项差异全部为零。

最终版本与 iced 同批交替计时，单位 ns/条；倍率为 PNO/iced。各流由真实 libm
对应实例组成。VMULPD 实现支持128/256位，但本次8个 libm 实例都是 XMM，
下表不能外推 YMM 性能。

| 操作 | libm次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| CMPSS | 8 | 17.83 | 9.98 | 1.79× |
| FCMOVNBE | 8 | 14.59 | 5.64 | 2.59× |
| VMULPD（XMM 实例） | 8 | 11.95 | 9.12 | 1.31× |
| FSUBR m32fp | 7 | 19.90 | 7.49 | 2.66× |
| FCOMP m64fp | 7 | 19.65 | 7.45 | 2.64× |

38个实例的合并流：PNO 17.26 ns/条，iced 8.37 ns/条
（2.06×）。新增单流首次实现到最终版本的独立变化：CMPSS -1.08%、FCMOVNBE +0.42%、VMULPD +0.02%、FSUBR m32fp +0.79%、FCOMP m64fp +0.51%。
这些新路径仍需后续性能工作，覆盖扩展本身不表示追平 iced。

最终累计 42 组独立计时；22 组同进程
before/after/control 九轮配对，0/8/32 均为**输出缓冲区偏移**，输入字节不移动。
配对累计变化 -1.14%～+1.02%，基线副本 control
范围 -1.08%～+0.65%。整数 -0.53%、
SSE 寄存器 -1.00%、C5 +0.00%、RIP -0.25%、
SIB+disp32 +0.34%、混合流 -0.43%、
上一轮之前的算术浮点合并流 +0.44%。

| 上一轮新增保护流 | 本轮累计配对变化 | 基线副本 control |
|---|---:|---:|
| 上一轮五项合并 | +0.41% | +0.08% |
| FISTP m64int | +0.22% | -0.01% |
| ANDNPS | +0.26% | +0.03% |
| UNPCKLPS | +0.50% | +0.22% |
| MOVLPS store | +0.32% | +0.28% |
| FYL2XP1 | -0.03% | +0.00% |

各步骤初测超过 +2% 的路径及对应复测如下。正值表示变慢；缺失复测显示为“—”，不能当作通过。

| 步骤 / 路径 | 初测 | 独立复测 | 同进程复测 | 基线副本 control |
|---|---:|---:|---:|---:|
| cmpss / control_float | +2.83% | +0.50% | +0.36% | +0.25% |
| cmpss / store_movlps | +3.00% | -0.03% | +0.64% | +0.26% |
| fcmovnbe / integer_sse_vec_mem_mix | +4.03% | -0.88% | -0.46% | +0.50% |
| fcmovnbe / legacy_float | +2.29% | -0.67% | +0.10% | -0.11% |
| fcmovnbe / store_fyl2xp1 | +6.32% | -0.53% | -0.12% | -0.33% |
| vmulpd / vex_sib_disp32 | +2.51% | -0.86% | -0.04% | -0.04% |
| fsubr32 / sse_reg | +2.25% | +0.94% | -1.08% | +0.04% |
| fsubr32 / control_float | +2.95% | -1.97% | +0.35% | +0.16% |
| fsubr32 / compare_convert | +3.96% | -0.57% | +0.14% | +0.34% |
| fsubr32 / vxorps_x87 | +3.99% | +0.49% | +0.75% | -0.35% |
| fsubr32 / store_andnps | +3.03% | +1.26% | +0.24% | +0.61% |
| fsubr32 / store_unpcklps | +2.95% | -1.14% | +0.16% | +0.56% |
| fcomp64 / alu | +2.94% | -2.82% | -0.47% | -0.02% |
| fcomp64 / vxorps_x87 | +2.16% | +0.79% | +1.09% | +0.13% |
| fcomp64 / store_movlps | +3.31% | +1.07% | +0.51% | +0.50% |

最终独立初测超过 +2% 的路径：store_unpcklps +2.42%、store_movlps +4.38%。


追加复测记录：

- `final-recheck-paired.json`：store_unpcklps +0.22%（control +0.08%）、store_movlps +0.14%（control +0.35%）、vxorps_x87 +0.89%（control +0.02%）。
- `final-recheck-performance.json`：store_unpcklps +1.48%、store_movlps -0.43%、vxorps_x87 +0.71%。
- `vxorps-identical-recheck-paired.json`：A/A 放置对照：before/after/control 均为最终版本；以下差异反映槽位/计时波动，不是版本变化。vxorps_x87 +0.76%（control +0.69%）。
- `vxorps-reverse-recheck-paired.json`：反向放置：before/control=最终版本，after=旧基线；以下为旧/新比例，正值表示旧版较慢。vxorps_x87 +0.82%（control +0.21%）。

VXORPS/x87 的正向新/旧配对为 +0.89%，交换库位置后的反向旧/新仍为
+0.82%，三份均为最终版本的 A/A 为 +0.76%。交换版本后正差异
没有反转，同版本对照也出现相近偏差，支持 after 槽位/代码布局贡献了这部分残差。
原始正向、反向、A/A 和 control 记录是主要证据。若假设正反配置具有相同的乘性
槽位偏差，sqrt(正向新/旧 ÷ 反向旧/新) 给出约 +0.04% 的平衡诊断估计；
它不是直接实测结果，也不表示精确消除了偏差或证明绝对零退化。


独立进程计时受主机频率、负载和布局影响；同进程 control 也保留原始样本。
小幅变化不作为收益，单批正向异常也不能单独证明退化；异常的初测与复测均保留，
不声称逐样本零退化。

vector form 290→295，发射器
75、分派表 34、分组 19。
`.text` 138,675→138,675 B（+0），`.pno_decode_ext`
8,324→8,324 B（+0），
`.rodata` 83,992→84,192 B（+200）。
逐字节核对最终可执行文件，`.text` 的 138,675 B 中仅 3 个立即数字节变化：pno_finish_ins 的 0x4129、pno_decode_general 的 0x9a9c、pno_form_info 的 0x23ea0，均由 0x302→0x307。五个向量 form 插入在 SYSEXIT64/FORM_COUNT 之前，因此两处 form 边界比较和一处 SYSEXIT64 form 赋值更新常量；没有增加、删除或改变指令长度。公共 decode/probe 入口、向量解析与扩展发射器代码不变；已有 PNO 符号地址不变。各阶段哈希和大小均收录在报告。

新增 50 个有效 golden、314 个错误/范围案例；移除3条旧未支持断言。
最终 756 个专门事务案例、11,591 对保护页 full/probe 检查；三种构建各8/8。
x87 组缺 ModRM 先 TRUNCATED，flat 受检读取到长度限制先 TOO_LONG，SIB/位移
及尾部 imm8 的顺序保持；失败完整回滚输出、cursor/IP。矩阵 131,081 输入，
有效 122,685、INVALID 8,396；支持 103,437、邻接未实现
19,248，支持项零差异。INVALID 仅计数。24 个
操作名/条件/数据宽度/向量宽度负对照和 30 个完整 imm8 负对照均被拒绝。
LeakSanitizer 因沙箱关闭，ASan/UBSan 保留。本轮仅 Decode，未添加 Lift 或其他
未列出的邻接形式。

## 2026-10-24：VMULSS / FSUB m64fp / FADD m64fp / VCOMISS / VUNPCKLPD

报告：[libm-mul-coverage-2026-10-24.json](libm-mul-coverage-2026-10-24.json)。基线为上一轮 CMPSS/FCMOVNBE/VMULPD/
FSUBR m32fp/FCOMP m64fp 完成后的工作区快照，不是 Git HEAD。按7/6/6/6/6频率
新增五个 form，libm 未支持实例 136→129→123→117→111→105，最终 143,265/143,370 已支持；
libc/bash/ls 未支持数保持0/1/31。每步8/8 CTest、四份真实语料差分、28组保护流
及新增流对比完成，支持项差异全部为零。

最终版本与 iced 同批交替计时，单位 ns/条；倍率为 PNO/iced。各流由真实 libm
对应实例组成。VUNPCKLPD 实现支持128/256位；VUNPCKLPD 真实 libm 流含 XMM 6条、YMM 0条，不能据此推断样本中缺失宽度的性能。

| 操作 | libm次数 | PNO | iced | 倍率 |
|---|---:|---:|---:|---:|
| VMULSS | 7 | 14.33 | 10.24 | 1.40× |
| FSUB m64fp | 6 | 21.25 | 8.02 | 2.65× |
| FADD m64fp | 6 | 21.34 | 7.91 | 2.70× |
| VCOMISS | 6 | 13.29 | 9.90 | 1.34× |
| VUNPCKLPD（XMM 6/YMM 0） | 6 | 13.10 | 9.82 | 1.33× |

31个实例的合并流：PNO 16.83 ns/条，iced 9.82 ns/条
（1.71×）。新增单流首次实现到最终版本的独立变化：VMULSS -0.86%、FSUB m64fp +0.59%、FADD m64fp +0.03%、VCOMISS -0.16%、VUNPCKLPD +0.29%。
这些新路径仍需后续性能工作，覆盖扩展本身不表示追平 iced。

最终累计 48 组独立计时；28 组同进程
before/after/control 九轮配对，0/8/32 均为**输出缓冲区偏移**，输入字节不移动。
配对累计变化 -1.24%～+1.28%，基线副本 control
范围 -1.05%～+0.76%。整数 +0.17%、
SSE 寄存器 -1.24%、C5 -0.08%、RIP -0.04%、
SIB+disp32 -0.23%、混合流 -0.24%、
上一轮之前的算术浮点合并流 +0.35%。

| 上一轮新增保护流 | 本轮累计配对变化 | 基线副本 control |
|---|---:|---:|
| 上一轮五项合并 | +0.46% | -0.88% |
| CMPSS | +1.28% | -0.45% |
| FCMOVNBE | +0.04% | -0.33% |
| VMULPD | +0.07% | -0.16% |
| FSUBR m32fp | -0.08% | +0.05% |
| FCOMP m64fp | +0.23% | -0.13% |

各步骤初测超过 +2% 的路径及对应复测如下。正值表示变慢；缺失复测显示为“—”，不能当作通过。

| 步骤 / 路径 | 初测 | 独立复测 | 同进程复测 | 基线副本 control |
|---|---:|---:|---:|---:|
| vmulss / cmp_fcmovnbe | +2.41% | -1.39% | -0.02% | -0.14% |
| vmulss / cmp_vmulpd | +2.10% | -0.34% | +0.14% | +0.03% |
| fadd64 / store_unpcklps | +2.70% | +3.73% | +0.19% | +0.76% |
| fadd64 / store_movlps | +3.47% | -0.11% | +0.61% | +0.48% |
| fadd64 / cmp_fcmovnbe | +2.93% | -1.32% | +0.15% | -0.49% |
| vcomiss / store_movlps | +2.68% | +2.08% | +0.34% | +0.44% |
| vcomiss / cmp_fsubr32 | +2.44% | +0.74% | -0.02% | -0.06% |
| vunpcklpd / store_float | +9.28% | +0.62% | +0.56% | +0.07% |
| vunpcklpd / store_movlps | +2.94% | +2.51% | +0.25% | +0.33% |

最终独立初测超过 +2% 的路径：packed_x87 +6.19%、store_unpcklps +2.07%。


追加复测记录：

- `cmpss-identical-recheck-paired.json`：before=accepted、after=accepted、control=accepted；比例为 accepted/accepted。cmp_cmpss +0.82%（control -0.32%）（A/A：同版本放置对照，不是版本变化）。
- `cmpss-reverse-recheck-paired.json`：before=accepted、after=baseline、control=accepted；比例为 baseline/accepted。cmp_cmpss +0.82%（control -0.23%）。
- `final-recheck-paired.json`：before=baseline、after=accepted、control=baseline；比例为 accepted/baseline。packed_x87 -0.53%（control -0.07%）、store_unpcklps +0.25%（control +0.30%）、cmp_cmpss +0.83%（control -0.07%）。
- `final-recheck-performance.json`：packed_x87 -0.01%、store_unpcklps -0.94%、cmp_cmpss +0.14%。

CMPSS 正向新/旧为 +0.83%，反向旧/新为 +0.82%，同版本 A/A 为 +0.82%。交换或统一版本后仍有相近的 after 槽位差异，支持位置/布局贡献了这部分残差，没有形成稳定的版本退化证据；原始比值与 control 均保留，不据此声称绝对零退化。


独立进程计时受主机频率、负载和布局影响；同进程 control 也保留原始样本。
小幅变化不作为收益，单批正向异常也不能单独证明退化；异常的初测与复测均保留，
不声称逐样本零退化。

vector form 295→300，发射器
75、分派表 34、分组 19。
`.text` 138,675→138,675 B（+0），`.pno_decode_ext`
8,324→8,324 B（+0），
`.rodata` 84,192→84,392 B（+200）。
逐字节核对实际可执行文件，`.text` 138,675 B 中3 个字节变化；变化均为立即数：pno_finish_ins 0x4129 的 0x307→0x30c、pno_decode_general 0x9a9c 的 0x307→0x30c、pno_form_info 0x23ea0 的 0x307→0x30c；完整反汇编的指令地址和长度保持一致，没有增加或删除指令；公共 decode/probe 入口逐字节不变；向量解析及扩展发射器代码段逐字节不变；已有 PNO 符号地址不变。各阶段哈希和大小均收录在报告。

新增 52 个有效 golden、655 个错误/范围案例；移除 3条旧未支持断言。
最终 1408 个专门事务案例、17,971 对保护页 full/probe 检查；三种构建各8/8。
x87 组缺 ModRM 先 TRUNCATED，flat 受检读取到长度限制先 TOO_LONG，SIB/位移
的顺序保持；失败完整回滚输出、cursor/IP。矩阵 141,321 输入，
有效 131,901、INVALID 9,420；支持 112,797、邻接未实现
19,104，支持项零差异。INVALID 仅计数。29个负对照均被拒绝（shape_bad 29个）。
LeakSanitizer 因沙箱关闭，ASan/UBSan 保留。本轮仅 Decode，未添加 Lift 或其他
未列出的邻接形式。

## 2026-10-25：VFMADD132PD / F2XM1 / MOV r8, imm8 / UNPCKHPD / FDIVR ST0, ST(i)

报告：[libm-next-coverage-2026-10-25.json](libm-next-coverage-2026-10-25.json)。

按 libm 出现频率 6/5/5/5/4 逐项补齐，新增四个 vector/FPU form 和一个基础整数 form；vector form 300→304，发射器75→78，分派表34、分组19保持不变。libm 未支持数105→99→94→89→84→80，最终143,290/143,370已支持；libc/bash/ls未支持数保持0/1/31。基线为上一批完成后的工作区快照，不是 Git HEAD。

VFMADD132PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，W0 packed-single及EVEX兄弟形式不在本次范围；性能语料只有6个XMM实例，YMM只做正确性验证。MOV B0–B7覆盖三种模式、AH–BH、REX低字节寄存器和REX.B扩展，66不改变立即数字节数；保留已有通用整数的REP策略，F2/F3前缀MOV仍为UNSUPPORTED。FDIVR仅新增D8 /7的ST0,ST(i)，DC反向形式和内存形式仍未实现。

| 操作 | libm次数 | PNO ns/条 | iced ns/条 | 倍率 |
|---|---:|---:|---:|---:|
| VFMADD132PD（XMM） | 6 | 12.71 | 9.71 | 1.31× |
| F2XM1 | 5 | 12.69 | 4.91 | 2.58× |
| MOV r8, imm8 | 5 | 11.17 | 4.08 | 2.74× |
| UNPCKHPD | 5 | 16.79 | 9.10 | 1.85× |
| FDIVR ST0, ST(i) | 4 | 12.98 | 4.99 | 2.60× |

所有计时顺序执行并固定CPU8；独立进程7轮交替、3轮预热、每样本至少80ms目标。同进程before/after/control为9轮，0/8/32均指**输出缓冲区偏移**，输入字节不移动。每一步保护流数33/34/35/36/37，随新形式加入；最终累计54组独立对比及37组配对，异常另行复测。绝对耗时受本次机器状态影响，不能跨批次推断优化幅度。

最终37组配对的after/before范围-0.86%～+1.39%；基线副本control范围-1.43%～+0.99%。关键路径：普通整数-0.02%、SSE寄存器-0.23%、C5+0.30%、RIP-0.29%、SIB+disp32-0.05%、整数/SSE/向量混合流+0.47%、慢整数混合流+0.91%。

上一批保护项：vmulss-0.59%、fsub64+0.14%、fadd64+0.16%、vcomiss-0.04%、vunpcklpd+0.28%。

主配对中超过1%的packed_x87、vxorps_x87和cmp_float均追加独立/配对复测；复测after/control分别为packed_x87 +0.16%/-0.10%、vxorps_x87 +1.18%/+1.30%、cmp_float +0.97%/+0.92%，残余变化与基线副本偏差相近。

慢整数首版独立/配对约+9–11%的退化已消除。最终独立对比+0.54%，主配对+0.91%（control +0.35%）；方向互换后旧版相对新版仍为+0.63%（control +0.55%），相同新版的A/A为+0.10%（control +0.14%）。这些结果不支持把残余差异稳定归因于新版；位置/布局和运行波动有影响，但不能据此宣称绝对零退化。保护流未发现稳定的版本退化证据。

代码体积相对基线：.text +48 B，.pno_decode_ext +1786 B，合计+1834 B；.rodata +232 B。VFMADD132PD复用现有发射器。三个新legacy发射器隔离在扩展段，避免把LOCK检查加入旧热点。F2XM1删去不可达内存解析后只增加63 B。MOV首版直接加入大switch使.text增加800 B，并在最终累计检查中确认慢整数混合流约9–11%退化；switch内调用小函数的试验体积更大，亦舍弃。最终在原大switch之前单独分流MOV，解析、LOCK校验、操作数构造和收尾都在扩展函数完成；公共.text增量降至48 B，原慢整数switch不再增加case。

每步8/8 CTest、四份真实语料iced差分和保护流性能对比均完成。新增51个有效golden（先iced probe）、237个错误/范围用例；最终1,645个事务用例、20,455对full/probe守护页检查通过。Release、ASan/UBSan、pattern初始化各8/8通过，生成器幂等，40个语义负向对照被正确拒绝。最终矩阵146,953个查询，其中137,533有效、9,420 INVALID；支持116,390，未覆盖邻居21,143，所有支持项长度/操作数/寄存器/位移/立即数差异为零。INVALID仅统计，错误顺序由专门事务用例断言。ASan在本环境关闭LeakSanitizer，其余ASan/UBSan检查启用。

错误顺序保持既有解析规则：x87分组缺失选择字节在15字节边界仍先返回TRUNCATED；平面SSE/VEX的ModRM及MOV立即数读取保持TOO_LONG先于TRUNCATED；SIB缺失与后续位移超长顺序不变。新增F2XM1、UNPCKHPD、FDIVR在已读ModRM后、操作数解析/写入前拒绝LOCK；MOV读取imm8成功后拒绝LOCK，再写输出。失败时输出、cursor及IP完整回滚。未扩大旧x87/SSE发射器的LOCK校验范围。

## 2026-10-25：FCMOVNU / FPREM / FYL2X / VUCOMISS / FNSTSW m16

按 libm 出现频率4/4/4/4/3逐项补齐，新增5个form、19个实例。libm未支持数80→76→72→68→64→61，最终143,309/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 304→309，发射器78→79，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FCMOVNU复用FDIVR的ST0、ST(i)输出形状；FPREM和FYL2X复用F2XM1的固定编码无操作数形状。VUCOMISS复用VCOMISD的保留vvvv校验和寄存器/内存解析，支持C5/C4、WIG/LIG、固定128位向量宽度。FNSTSW m16为DD /7内存形式，使用独立扩展段发射器；既有DF E0的AX形式保持不变，两个form在差分中分别匹配Fnstsw_m2byte和Fnstsw_AX。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +1006 B，合计+1006 B；.rodata +200 B。前四项复用已有发射器；新增内存发射器的全部可失败解析位于输出写入之前。

| 指令 | libm实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FCMOVNU | 4 | 13.42 | 5.18 | 2.59× |
| FPREM | 4 | 12.85 | 4.78 | 2.69× |
| FYL2X | 4 | 13.02 | 4.76 | 2.73× |
| VUCOMISS | 4 | 11.40 | 8.51 | 1.34× |
| FNSTSW m16 | 3 | 18.44 | 6.16 | 2.99× |

独立计时固定CPU8，每组7轮交错、3次预热；同进程before/after/control配对9轮，输出缓冲区偏移0/8/32字节，输入字节位置不变。control为原始基线副本。C5回退的偏移同样指输出缓冲区相对64字节对齐地址的偏移，不能解释为输入偏移。新增指令计时重复真实libm实例，不代表所有寻址/前缀组合的性能。

最终59组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-1.11%～+1.30%，基线副本control范围-1.43%～+1.78%。关键路径：普通整数-0.76%、SSE寄存器-0.66%、C5 -0.20%、RIP +0.12%、VEX内存+0.04%、SIB+disp32 -0.17%、整数/SSE/向量混合流-0.75%、慢整数-0.38%、BMI约0.00%。上一批保护项VFMADD132PD +0.07%、F2XM1约0.00%、MOV r8,imm8 -0.01%、UNPCKHPD -0.21%、FDIVR -0.02%。

VCOMISS是主配对唯一超过+1%的项目：after +1.30%、control +1.78%；追加独立复测+1.4%，配对复测+0.49%、control +2.04%。交换版本位置后，旧版相对新版仍慢+0.23%（control +1.26%）；相同新版A/A为-0.22%（control -0.12%）。这些结果显示位置/布局和运行波动影响，未发现稳定归因于新版的退化证据，不能宣称所有布局下绝对零退化。

前四步只新增表项，现有发射器复用；最终仅新增FNSTSW内存发射器。现有函数地址和大小保持不变，机器码变化限于四个函数中的form编号、数量上限及相应表偏移，没有增加公共入口指令或移动后续向量代码。所有逐步超2%的独立计时异常均追加复测和配对检查，详细原始样本保存在JSON。

每步8/8 CTest、四份真实语料iced差分和保护流性能对比均完成。新增58个有效golden及105个错误用例均先用iced probe核对，移除被新支持形式取代的旧UNSUPPORTED断言。Release、ASan/UBSan、pattern初始化各8/8通过，生成器幂等，51个语义负向对照被正确拒绝。

最终矩阵149,577个查询，139,061有效、10,516 INVALID；结果：`checked=139061  len_ok=117640  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=21421  invalid=0  trunc=0  error=0`。INVALID仅统计，错误顺序由事务用例断言，包括group selector在15字节边界缺失、flat ModRM的TOO_LONG优先、SIB/位移错误顺序、reserved-vvvv先于内存读取及LOCK拒绝。逐字节守护页检查同时验证full/probe结果、输出、cursor和IP失败回滚。ASan只关闭本环境不适用的LeakSanitizer。

```text
[PASS] transaction_operands         (1744 cases)
[PASS] vector guarded boundaries: 21640 full/probe pairs
```

[完整JSON报告](libm-status-coverage-2026-10-25.json)。

## 2026-10-25：FXTRACT / FLDLN2 / FFREEP / MAXSD / VMOVDDUP

按libm出现频率3/3/3/3/3逐项补齐，新增5个form、15个实例。libm未支持数61→58→55→52→49→46，最终143,324/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 309→314，发射器79→80，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

FXTRACT、FLDLN2复用带LOCK校验的固定x87无操作数发射器。FFREEP为DF /0寄存器形式，独立小发射器输出ST(i)，不隐式添加ST0。MAXSD为F2 0F 5F，复用UNPCKHPD的校验和寄存器/内存形状；固定128位向量宽度，内存数据宽度由MAXSD操作标识为64位。VMOVDDUP复用VCOMISD的保留vvvv校验及操作数形状，但保留动态向量宽度：XMM形式读取xmm/m64，YMM形式读取ymm/m256，WIG。性能语料仅有3个XMM实例；YMM通过golden和iced矩阵验证。legacy MOVDDUP、EVEX VMOVDDUP及MAXPD/MAXPS/MAXSS未在本轮增加。此轮仅扩展Decode。

代码体积相对基线：.text +0 B，.pno_decode_ext +82 B，合计+82 B；.rodata +200 B。四项复用现有发射器，只有FFREEP增加扩展段函数。保持所有可失败解析及校验先于输出写入。

| 指令 | libm实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FXTRACT | 3 | 15.59 | 6.36 | 2.45× |
| FLDLN2 | 3 | 18.99 | 8.43 | 2.25× |
| FFREEP | 3 | 20.96 | 9.21 | 2.27× |
| MAXSD | 3 | 16.80 | 11.56 | 1.45× |
| VMOVDDUP | 3 | 12.92 | 11.59 | 1.11× |

独立计时固定CPU8，每组7轮交错、3次预热；同进程before/after/control配对9轮，输出缓冲区偏移0/8/32字节，输入字节位置不变。control为原始基线副本。C5回退的偏移同样指输出缓冲区相对64字节对齐地址的偏移，不能解释为输入偏移。新增指令计时重复真实libm实例，不代表所有寻址/前缀组合的性能。

最终64组原始基线/最终版本独立计时及同进程配对均完成。主配对after/before范围-0.83%～+0.40%，基线副本control范围-0.83%～+1.52%。关键路径：普通整数-0.01%、整数混合流+0.09%、SSE寄存器-0.66%、C5约0.00%、RIP -0.09%、VEX内存-0.10%、SIB+disp32 -0.21%、整数/SSE/向量混合流+0.40%、慢整数+0.06%、BMI +0.06%。

上一批保护项FCMOVNU -0.05%、FPREM约0.00%、FYL2X +0.06%、VUCOMISS -0.05%、FNSTSW m16 +0.04%。未发现稳定的版本退化证据，但不能据此承诺所有布局下绝对零退化。

累计独立首轮异常为scalar_mix +4.92%、无基址SIB +6.50%、MOV r8,imm8 +2.67%；额外独立复测分别为-0.3%、-1.6%、-6.9%，追加配对分别为-0.38%、-0.11%、+0.02%（control -0.44%、-0.05%、+0.07%），未复现首轮变慢。负值不作为本轮提速结论，保留原始波动样本。每个步骤独立计时超过+2%的异常也均追加独立复测和同进程配对。

现有函数地址和大小保持不变，四个已有函数的机器码变化仅为form编号、数量上限和对应表偏移常量，没有增加公共入口指令或移动后续向量代码。新增FFREEP发射器隔离在扩展段；其余四项复用现有发射器。

每步8/8 CTest、四份真实语料iced差分和保护流性能对比均完成。新增62个有效golden及203个错误用例均先用iced probe核对，移除被新支持形式取代的旧UNSUPPORTED断言。Release、ASan/UBSan、pattern初始化各8/8通过，生成器幂等，67个语义负向对照被正确拒绝。

最终矩阵152,906个查询，141,366有效、11,540 INVALID；结果：`checked=141366  len_ok=119955  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=21411  invalid=0  trunc=0  error=0`。INVALID仅统计，错误顺序由事务用例断言，包括group selector在15字节边界缺失、flat ModRM的TOO_LONG优先、SIB/位移错误顺序、reserved-vvvv先于内存读取及LOCK拒绝。逐字节守护页检查同时验证full/probe结果、输出、cursor和IP失败回滚。ASan只关闭本环境不适用的LeakSanitizer。

```text
[PASS] transaction_operands         (1946 cases)
[PASS] vector guarded boundaries: 23848 full/probe pairs
```

[完整JSON报告](libm-extract-coverage-2026-10-25.json)。

## 2026-10-25：VFMADD213PD / VCVTPD2PS / VEXTRACTPS / FCMOVBE / FLDL2E

按libm出现频率3/3/3/2/2逐项补齐，新增6个form、13个实例。libm未支持数46→43→40→37→35→33，最终143,337/143,370已支持；libc/bash/ls未支持数保持0/1/31。vector form 314→320，发射器80→81，分派表34、分组19不变。基线为上一批完成后的工作区快照，不是Git HEAD。

VFMADD213PD覆盖VEX.W1的XMM/YMM寄存器和内存形式，复用已有FMA发射器；W0 packed-single及EVEX形式不在本轮范围。VCVTPD2PS支持C5/C4、WIG、L0/L1，复用保留vvvv校验的比较形状；其vec_width记录源/编码宽度128或256，目标始终XMM（128位）。差分同时约束源宽度和目标XMM，不能把vec_width一律解释成所有操作数的位宽。

VEXTRACTPS分为MG32和MG64两个静态form：W0支持16/32/64位模式，W1支持64位模式；沿用已有混合GPR/向量转换策略，W1在16/32位模式返回UNSUPPORTED，专门测试确认回滚。静态width为寄存器目标的32/64位宽，内存目标始终m32，向量源始终XMM。L必须为0且vvvv保留；这些检查先于内存/立即数读取，W1非64位的范围检查在编码合法性检查之后。保留完整imm8，RIP修正使用包含立即数的最终长度。独立扩展发射器在全部可失败读取完成后才写输出。

FCMOVBE为DA /2寄存器形式，复用带LOCK拒绝的ST0、ST(i)形状；FLDL2E精确匹配D9 EA，复用固定x87无操作数形状。此轮仅扩展Decode，不新增Lift。真实计时中的FMA、VCVTPD2PS仅含XMM源，VEXTRACTPS仅含W0；YMM和W1范围由golden及iced矩阵验证。

代码体积相对基线：.text +0 B，.pno_decode_ext +1434 B，合计+1434 B；.rodata +304 B。四项复用现有发射器，只有VEXTRACTPS新增发射器。

| 指令 | libm实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| VFMADD213PD | 3 | 13.90 | 10.43 | 1.33× |
| VCVTPD2PS | 3 | 10.61 | 8.24 | 1.29× |
| VEXTRACTPS | 3 | 14.34 | 10.60 | 1.35× |
| FCMOVBE | 2 | 13.05 | 5.20 | 2.51× |
| FLDL2E | 2 | 12.99 | 4.73 | 2.75× |

独立计时固定CPU8，每组7轮交错、3次预热；同进程before/after/control配对9轮，输出缓冲区偏移0/8/32字节，输入字节位置不变。control为原始基线副本。C5回退的偏移同样指输出缓冲区相对64字节对齐地址的偏移，不能解释为输入偏移。新增指令计时重复真实libm实例，不代表所有寻址/前缀组合的性能。

最终版本与本轮原始基线比较，69条保护流的同进程before/after/control配对中，after中位变化范围为−1.94%至+0.48%，未观察到可复现的保护路径退化。上一批FXTRACT、FLDLN2、FFREEP、MAXSD、VMOVDDUP的配对变化依次为−0.05%、+0.03%、+0.19%、−0.04%、+0.04%。逐项独立计时中的异常均进行了独立重测及基线副本配对；最终独立计时超过+2%的SSE内存、整数/向量内存混合流、FDIVR、FXTRACT、FLDLN2另行复查，独立重测分别为+1.3%、+1.9%、+0.8%、−3.0%、+1.3%，配对复查分别为−0.06%、−0.05%、−0.20%、+0.04%、−0.04%。独立进程仍有布局/运行波动，不能据单轮数值宣称严格零退化。

已有函数的地址、大小及静态指令条数均保持不变。VEXTRACTPS新增1434字节扩展发射器，使.rodata起址后移4096字节；23个已有函数的字节变化仅包含142处RIP相对数据寻址位移和4处form/数量常量，没有新增旧路径指令或栈访问。.text增量0字节，.pno_decode_ext增量1434字节，.rodata增量304字节。新增指令真实libm实例的PNO/iced中位耗时比约1.33×、1.29×、1.35×、2.51×、2.75×，本轮补齐能力，并未消除新路径与iced的性能差距。

每步8/8 CTest、四份真实语料iced差分和保护流性能对比均完成。新增75个有效golden及281个错误用例均先用iced probe核对，移除被新支持形式取代的旧UNSUPPORTED断言。Release、ASan/UBSan、pattern初始化各8/8通过，生成器幂等，83个语义负向对照被正确拒绝。

最终矩阵162,122个查询，148,022有效、14,100 INVALID；结果：`checked=148022  len_ok=124572  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23450  invalid=0  trunc=0  error=0`。INVALID仅统计，错误顺序由事务用例断言，包括group selector在15字节边界缺失、flat ModRM的TOO_LONG优先、SIB/位移错误顺序、reserved-vvvv先于内存读取及LOCK拒绝。逐字节守护页检查同时验证full/probe结果、输出、cursor和IP失败回滚。ASan只关闭本环境不适用的LeakSanitizer。

```text
[PASS] transaction_operands         (2226 cases)
[PASS] vector guarded boundaries: 27049 full/probe pairs
```

[完整JSON报告](libm-convert-coverage-2026-10-25.json)。

## 2026-10-28：普通整数与混合流退化修复

根因包含公共出口的额外控制流和明显的布局敏感性。SSE vec_width正确性修复把form范围判断放到所有快速路径的提交出口，普通ALU也执行；硬件计数器中ALU分支数由22增到24。最终ALU指令数约136→133、分支24→22、周期24.3→20.6；整数混合流分支28.0→26.7、SSE寄存器分支35.0→33.7，回到旧基线水平。MOVD/MOVQ两种源代码写法生成的.text与.pno_decode_ext完全相同，不能解释退化。仅将原有代码链接位置移动16字节，ALU两轮独立计时分别快14.3%和16.7%；移动64字节基本不变。纯布局效应不可忽略，不能将所有周期差异归于新增指令，也不能把不同实验的百分比相加分摊。

先尝试在解析时准备局部宽度，整数获益但SSE相对旧基线仍慢约1–1.7%，没有保留该方案。最终把整数、SSE、VZERO的宽度写入分成成功出口，仍共享头部提交；分别写0、128、256，不将宽度变量跨解析过程保活，不再在普通整数出口比较form。所有出口都在可失败读取完成后执行，未改动错误判定与事务回滚逻辑，也没有新增填充或对齐要求。

相对本轮修改前版本，最终方案的配对中ALU快7.6%、整数混合流快5.2%、SSE寄存器快2.6%、整数/SSE/向量混合流快2.2%、整数/向量混合流快3.4%。相对10月25日退化前基线，两种链接顺序下ALU变化−0.27%/−3.11%，整数混合流+0.01%/+0.14%，SSE寄存器−0.76%/−0.18%；两条向量混合流均恢复到约±1%内。C5/RIP/SIB换序复查分别+0.38%/+0.56%/+0.65%，未观察到此前量级的稳定退化。MAXSD和EVEX掩码首轮配对异常在换序后分别−2.65%/−0.03%，仍保留原始样本，不宣称每种布局绝对零退化。

最近新增的VFMADD213PD、VCVTPD2PS、VEXTRACTPS、FCMOVBE、FLDL2E包含在74条保护流中。另对PEXTRW、PCMPGTW、PCMPGTD与本轮修改前版本单独比较：配对约+0.43%（同源control +1.62%）、−4.25%、−4.27%。主代码段减少752字节，扩展段与.rodata不变，form/发射器数量不变。

每个源代码实验都跑8项Release测试、四份真实语料iced差分及iced性能对比。最终ASan/UBSan、pattern初始化各8项通过；保留2226个事务用例和27116组守护页full/probe检查，83个语义负向对照通过。新增15条连续解码元数据用例，经iced probe核对编码，验证SSE/整数/VZERO交替复用输出时宽度不会残留。真实语料未支持数libc/bash/ls/libm为0/0/3/33，无长度、语义、寄存器、位移、立即数差异。

性能固定CPU8并串行运行；独立计时每组7轮交错、3轮预热；配对9轮，含字节相同的基线副本control，额外交换库链接顺序。配对offset 0/8/32始终表示输出缓冲区相对64字节对齐地址的偏移，C5同理，输入位置不变。硬件计数以整个基准进程计数除以实际解码条数（含预热/首次计数），包含基准循环及少量进程开销；用于同语料差异，不等于独立解码函数的绝对指令数。

[完整实验与验证报告](alu-width-optimization-2026-10-28.json)。

## 2026-10-28：FDIVR ST(i), ST0 / FLDLG2 / FDIV m64fp / MINSD / MAXSS

按libm频率2/2/2/2/2补齐五项，共10个实例；未支持数33→31→29→27→25→23，最终143,347/143,370已支持。libc/bash/ls未支持数保持0/0/3。基线是刚完成公共出口修复的工作区快照，不是Git HEAD。按源码统计，vector form由323增至328（此前摘要322未计全）；发射器82→83，分派表34、分组19不变。

FDIVR ST(i),ST0覆盖DC /6寄存器形式，保留既有D8 /7的ST0,ST(i)形式，新增小型隔离发射器明确区分操作数顺序并拒绝LOCK；FLDLG2精确匹配D9 EC，复用带校验的无操作数发射器。FDIV m64fp覆盖DC /6内存形式，复用FNSTSW内存形状的地址解析和LOCK校验；FDIV_M64身份保留64位浮点内存语义，内存操作数的addr_width仍表示寻址宽度。FDIV m32fp仍未支持。MINSD（F2 0F 5D，m64）和MAXSS（F3 0F 5F，m32）复用已校验的SSE形状，向量宽度固定128，内存数据宽度由操作标识区分，支持寄存器/内存、REX扩展、三种模式；本轮不增加VEX/EVEX变体。仅扩展Decode，不新增Lift。

重新生成时发现PEXTRW的手改发射器未完整反映在生成器中：已把ModRM.rm+REX.B来源、LOCK及mod=11检查纳入生成器，并将描述表来源从OPC更正为RM；保持既有h82编号和机器码，后续生成器幂等检查通过。其余旧发射器编号保持不变。移除被新FDIVR和MAXSS形式取代的两条旧UNSUPPORTED断言。

代码体积相对基线：.text +0 B，.pno_decode_ext +106 B，.rodata +200 B。只有FDIVR反向形式新增发射器，另外四项复用现有实现；公共入口及刚修复的整数/SSE提交逻辑没有改动。

| 指令 | libm实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FDIVR ST(i),ST0 | 2 | 14.78 | 5.64 | 2.62× |
| FLDLG2 | 2 | 14.37 | 5.35 | 2.69× |
| FDIV m64fp | 2 | 20.11 | 7.59 | 2.65× |
| MINSD | 2 | 17.52 | 9.86 | 1.78× |
| MAXSS | 2 | 18.54 | 11.52 | 1.61× |

计时固定CPU8、串行运行，独立进程7轮交错并预热；配对9轮，包含原基线的同源control。输出缓冲区偏移0/8/32指相对64字节对齐存储的偏移，输入位置不变，C5也使用相同含义。新增指令性能仅重复真实libm实例，不代表全部支持编码的速度。

最终以刚修复整数/混合流的原始快照为基线，对77条既有保护流进行独立进程PNO/iced对比，并对14条关键路径及7条独立计时异常路径进行同进程before/after/control复核。21条配对结果中位变化为−1.17%～+0.89%：ALU +0.04%，普通整数混合流−1.17%，SSE寄存器+0.81%，C5内存+0.06%，RIP立即数−0.42%，VEX内存−0.02%，SIB+disp32 −0.23%，EVEX内存+0.06%，整数/SSE/向量混合流+0.53%，整数/向量混合流+0.23%。这些测量未发现可重复的明显退化；不把亚百分比变化解释为确定的性能收益或损失。

独立进程计时中7条路径曾慢2.14%～13.50%，复核配对均回落至−0.30%～+0.89%。各步骤同样做异常复核：FDIV m64阶段simd_imm首次配对+2.27%，复测+0.63%；MAXSS阶段混合流首次+1.09%，复测+0.77%，同源control也为+0.73%。因此保留这些原始异常及复核数据，不按单轮结果认定回归。主机绝对耗时波动较大，新增五项的PNO/iced差距仍约1.61～2.69倍，此次是覆盖补齐，未解决这些路径的性能差距。

静态比较确认所有既有函数的地址、大小和指令数量保持不变；公共入口、旧向量发射器及PEXTRW h82机器码逐字节一致。四个既有辅助函数仅因新增5个form而改变边界/ID立即数和对应表项引用位移，没有为已有路径增加指令。新增反向FDIVR代码位于独立扩展段。错误判定顺序和失败回滚由逐步事务测试及最终2330个事务用例、28331对受保护边界测试验证；性能结论只适用于本次语料、机器和测量范围。

每一步8/8 Release测试、四份真实语料iced差分及性能对比通过。新增61个有效golden和106个错误用例，均先经iced probe核对；包含操作数方向、内存宽度、LOCK先于寻址、x87 selector缺失、TOO_LONG/TRUNCATED边界顺序与失败回滚。最终ASan/UBSan和pattern初始化各8/8，生成器幂等；93个操作/宽度语义负向对照全部被拒绝。ASan只关闭当前环境不适用的LeakSanitizer。

矩阵164,682个查询，150,582有效、14,100 INVALID，结果：`checked=150582  len_ok=127213  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23369  invalid=0  trunc=0  error=0`。INVALID行仅统计，错误优先级由事务用例验证。

```text
[PASS] transaction_operands         (2330 cases)
[PASS] vector guarded boundaries: 28331 full/probe pairs
```


[完整报告](libm-div-minmax-coverage-2026-10-28.json)。

## 2026-11-04：CVTDQ2PD / CVTTPD2DQ / CVTPD2PS / VPERMILPD / VUNPCKHPD

按libm频率补齐CVTDQ2PD、CVTTPD2DQ、CVTPD2PS、VPERMILPD立即数形式和VUNPCKHPD，各2个实例，共10个。未支持数23→21→19→17→15→13，最终143,357/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批FDIVR/FLDLG2/FDIV m64fp/MINSD/MAXSS完成后的工作区快照。vector form由328增至333，发射器83→84，分派表34、分组19不变。

前三项为legacy SSE2形式：CVTDQ2PD使用F3 0F E6，源内存64位；CVTTPD2DQ使用66 0F E6，源内存128位，区别于F2 0F E6的CVTPD2DQ；CVTPD2PS使用66 0F 5A，源内存128位。三者输出均为XMM，vec_width固定128；内存addr_width表示寻址宽度，数据宽度由form身份区分。复用已有带LOCK检查的SSE发射器。

VPERMILPD仅补齐VEX 66 0F3A 05 /r ib立即数形式，支持XMM/YMM、W0（W1为INVALID），要求保留vvvv字段为1111b。其“REG/RM/IMM+reserved-vvvv”形状新增一个扩展段发射器，复用已有保留vvvv校验与立即数读取器，并额外检查W=0；寄存器控制向量形式、EVEX形式仍未补齐。VUNPCKHPD补齐VEX 66 0F 15三操作数XMM/YMM形式，复用既有三操作数发射器。两者保留全部立即数或vvvv源寄存器信息，支持16/32/64模式、扩展寄存器、SIB、RIP/EIP及地址宽度覆盖。移除被新支持形式取代的VUNPCKHPD旧UNSUPPORTED断言。本轮仅Decode，没有增加Lift。

相对本轮基线，.text +0 B，.pno_decode_ext +1148 B，.rodata +200 B。详细函数布局及反汇编比较保存在报告中。

| 指令 | 实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| CVTDQ2PD | 2 | 16.27 | 9.84 | 1.65× |
| CVTTPD2DQ | 2 | 17.75 | 9.15 | 1.94× |
| CVTPD2PS | 2 | 17.87 | 9.29 | 1.92× |
| VPERMILPD | 2 | 11.88 | 10.45 | 1.14× |
| VUNPCKHPD | 2 | 11.50 | 8.60 | 1.34× |

性能固定CPU8串行运行：独立进程7轮交错、3次预热、至少80ms目标；异常使用9轮同进程before/after/control复核。配对输出缓冲区偏移0/8/32均相对64字节对齐存储，输入位置不变，C5含义相同。新增指令计时重复各自2条真实libm实例。

每一步分别对82、83、84、85、86条既有保护流进行PNO/iced对比，并将新补齐形式加入后续保护集；独立计时异常经同进程配对复核。CVTPD2PS阶段FMA213PD首次配对+1.15%，复测+0.16%（同源control +0.07%）；VUNPCKHPD阶段ALU独立复测+2.9%，配对−0.30%（control −0.38%），未重现退化。

最终版本相对本轮起始基线再次对比82条保护流，并对19条关键路径和额外异常流进行共23条同进程配对复核。最终配对中位变化为-2.33%～+0.56%：ALU −1.15%，整数混合流−2.33%，SSE寄存器+0.10%，C5内存−0.01%，RIP立即数−0.75%，VEX内存−0.10%，SIB+disp32 +0.52%（control +0.79%），EVEX内存+0.41%（control +0.27%），整数/SSE/向量混合流+0.27%，整数/向量混合流+0.02%。上一批FDIVR反向形式、FLDLG2、FDIV m64fp、MINSD、MAXSS均参与最终配对，未发现稳定退化。

最终独立计时中6条流曾出现2.64%～12.36%的变慢，交错复测及配对后均回到基线附近；原始结果和复测数据一并保留。配对中的负向变化不作为确定优化收益，本轮目标为覆盖补齐。新增五项实际libm实例的PNO/iced耗时比约1.14～1.94倍，尚有性能差距。

反汇编确认全部既有函数地址、大小和指令数量保持不变；差异为142处RIP相对表引用位移、四处form编号或边界立即数，没有新增旧路径指令。新VPERMILPD发射器位于扩展段，前三项转换与VUNPCKHPD复用既有实现。错误顺序和失败回滚由逐步事务测试及最终2506个事务用例、30374对受保护边界测试验证。

五个阶段分别通过8/8 Release测试、四份真实程序语料的严格iced差分以及PNO/iced性能比较。新增53个先经iced probe核对的有效golden、177个错误用例；覆盖LOCK/保留vvvv先于寻址、缺失ModRM/SIB/位移/立即数、15字节边界TOO_LONG/TRUNCATED判定顺序、输出/cursor失败回滚。矩阵覆盖全部ModRM及W/L/vvvv组合，VPERMILPD额外检查256种立即数的XMM/YMM寄存器和RIP形式。

最终ASan/UBSan与pattern初始化各8/8，生成器可幂等重建；105个篡改操作或数据/向量宽度的语义负向对照全部被拒绝。ASan关闭当前环境不适用的LeakSanitizer。矩阵175,690次查询，160,054有效，15,636 INVALID；INVALID行只统计，判定顺序由事务测试验证。

```text
[PASS] transaction_operands         (2506 cases)
[PASS] vector guarded boundaries: 30374 full/probe pairs
checked=160054  len_ok=136685  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23369  invalid=0  trunc=0  error=0
```


[完整报告](libm-packed-coverage-2026-11-04.json)。

## 2026-11-04：FDIVR m32/m64 / FLDL2T / FUCOMPP / FPREM1

按libm频率继续补齐FDIVR m32fp、FLDL2T、FDIVR m64fp、FUCOMPP和FPREM1，各1个实例。未支持数13→12→11→10→9→8，最终143,362/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批CVTDQ2PD/CVTTPD2DQ/CVTPD2PS/VPERMILPD/VUNPCKHPD完成后的工作区快照。vector form由333增至338，发射器仍84，分派表34、分组19不变。

FDIVR m32fp与m64fp分别使用D8 /7和DC /7的内存形式，复用现有checked内存发射器；严格区分m32、m64和两种寄存器方向。FLDL2T精确匹配D9 E9，FUCOMPP为DA E9，FPREM1为D9 F5，均复用带LOCK检查的无操作数发射器，输出op_count=0、vec_width=0。支持16/32/64模式、可适用的前缀、16/32/64位寻址和RIP/EIP/SIB；数据宽度由form身份区分，内存addr_width表示寻址宽度。本轮仅Decode，没有增加Lift。

五项覆盖本身不新增机器码，只读表与操作名称增加232 B。最终接受版本相对本轮基线：.text +0 B，.pno_decode_ext +0 B，.rodata +232 B。性能定位与专用入口试验结论见下文。

| 指令 | 实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FDIVR m32fp | 1 | 22.25 | 8.12 | 2.74× |
| FLDL2T | 1 | 15.40 | 5.80 | 2.65× |
| FDIVR m64fp | 1 | 20.76 | 8.37 | 2.48× |
| FUCOMPP | 1 | 15.87 | 5.66 | 2.80× |
| FPREM1 | 1 | 13.51 | 4.94 | 2.74× |

性能固定CPU8串行运行：独立进程7轮交错、3次预热、至少80ms目标；异常使用9轮同进程before/after/control复核。配对输出缓冲区偏移0/8/32均相对64字节对齐存储，输入位置不变，C5含义相同。新增指令计时重复各自1条真实libm实例。

每一步分别对87、88、89、90、91条既有保护流进行PNO/iced对比，并把新补齐形式纳入后续保护集。FDIVR m32阶段标量FMA首次配对+1.25%，复测+0.59%（同源control −0.01%）；其他独立进程异常均经交错计时和配对复核，未发现稳定退化。

分层微基准首先测得FLDL2T完整API约15.37ns、预解码vector入口7.62ns、发射器+头部写回3.21ns；FDIVR RIP内存形式分别约20.92/12.07/8.39ns。复测相同基线分别为13.77/7.10/3.11ns与18.73/10.54/7.97ns，说明绝对耗时存在环境波动。这些实验每次重置单条解码状态，只用于定位入口和分派范围，收益判断以真实流的配对计时为准。

尝试并撤回两种专用入口：第一种保留原通用体，新增512B扩展段的x87分派，虽然部分x87流加速，但字符串流重复配对稳定变慢5.35%/6.44%（control +0.10%/+0.35%），因此不保留。第二种改为共享legacy单字节入口，增加752B，正确性通过；16条目标流及7条同进程配对中，新增x87多数改善仅0.49%～0.88%，FPREM1与一条字符串流有反向波动，收益不足以支持代码增长，也不保留。最终仅保留五项复用已有发射器的指令覆盖和连续流回归测试。

最终版本对本轮起始基线再次跑完87条保护流，并对关键路径及独立计时异常做26条同进程配对。配对中位变化范围-2.62%～+0.62%，各路径的原始结果与control均保存在报告中；整数、混合流、SSE、C5、RIP、SIB及上一批转换/重排路径未发现稳定退化。不把小幅负向变化解释为确定性能优化。新增五项实际libm实例仍约为iced耗时的2.48～2.80倍，性能差距主要仍在公共入口、分派和结果提交链路。

代码体积相对基线：.text +0B、.pno_decode_ext +0B、.rodata +232B，.data.rel.ro不变。所有既有函数地址、大小和指令数量保持不变；机器码差异仅三处表引用位移、四处form编号或边界常量。两种入口原型的源码改动已撤回。连续流测试扩为20条指令，验证带掩码EVEX→x87→SSE→x87内存→整数时的宽度、掩码、清零属性及full/probe一致性。最终2581个事务用例、31152对边界测试、115个语义负向对照通过，错误顺序和失败回滚正确。

五个阶段分别通过8/8 Release测试、四份真实程序语料的严格iced差分以及PNO/iced性能比较。新增35个先经iced probe核对的有效golden、75个错误用例；覆盖LOCK先于寻址、缺失selector/SIB/位移、15字节边界TOO_LONG/TRUNCATED判定顺序、输出/cursor失败回滚。矩阵保留既有向量W/L/vvvv/ModRM组合，并覆盖所有x87寄存器selector及相关内存组；新增无操作数形式均要求被完整支持。

最终ASan/UBSan与pattern初始化各8/8，生成器可幂等重建；115个篡改操作或数据/向量宽度的语义负向对照全部被拒绝。ASan关闭当前环境不适用的LeakSanitizer。矩阵175,690次查询，160,054有效，15,636 INVALID；INVALID行只统计，判定顺序由事务测试验证。

```text
[PASS] transaction_operands         (2581 cases)
[PASS] vector guarded boundaries: 31152 full/probe pairs
checked=160054  len_ok=136832  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23222  invalid=0  trunc=0  error=0
```


[完整报告](libm-x87-tail-coverage-2026-11-04.json)。

## 2026-11-04：FCOMPP / CVTSD2SI / ADDPS / MINSS / CVTSS2SI

按libm出现频率逐项补齐FCOMPP、CVTSD2SI、ADDPS、MINSS和CVTSS2SI，各1个实例。未支持数8→7→6→5→4→3，最终143,367/143,370已支持；libc/bash/ls未支持数仍为0/0/3。基线为上一批FDIVR m32/m64、FLDL2T、FUCOMPP和FPREM1完成后的工作区快照。vector form由338增至345（两种转换各含r32/r64），发射器84→85，分派表34→35，唯一ModRM分组仍19。

FCOMPP精确匹配DE D9，复用checked无操作数发射器，op_count=0、vec_width=0。ADDPS使用0F 58、MINSS使用F3 0F 5D，复用checked SSE发射器，均为XMM；对应内存数据宽度128/32位，支持WIG与扩展寄存器。

CVTSD2SI使用F2 0F 2D（m64）、CVTSS2SI使用F3 0F 2D（m32），补齐32位与64位整数目标，共四个form；64位目标仅由64位模式下有效REX.W选择。66不产生16位目标。form.width保留GPR目标32/64，vec_width为128，内存addr_width仍表示寻址宽度，浮点源精度与转换/截断身份由op及form区分。本轮不增加VEX/EVEX形式或Lift。

iced确认66+F2/F3以及反向顺序均由F2/F3选择标量转换；旧mandatory-prefix选择优先66，导致这些有效编码返回UNSUPPORTED。仅在legacy 0F 2D修正该选择，其他opcode的选择规则保留。新转换共用一个追加于扩展段的checked GPR/VEC发射器，LOCK在寻址前拒绝，所有可能失败的读取完成后才写操作数，原有发射器编号保留。

CVTSS2SI将F3的W1分派从共享表3分离为表34，复制旧平坦行并保留W0/WIG映射。生成器将与WIG父表完全一致的三个ModRM分组复用原组号；已有19组的编号和原有selector绑定保持不变，DE组仅增加新FCOMPP的selector，避免复制864B分组单元。新增两条F3+W1保护流覆盖旧SSE行和CET分组。

相对基线：.text +112 B，.pno_decode_ext +1086 B，.rodata +1304 B，.data.rel.ro +8 B。详细布局、反汇编及分组一致性证据保存在报告。

| 指令 | 实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FCOMPP | 1 | 13.56 | 5.31 | 2.55× |
| CVTSD2SI r64 | 1 | 17.75 | 10.60 | 1.67× |
| ADDPS | 1 | 16.89 | 8.12 | 2.08× |
| MINSS | 1 | 16.46 | 9.68 | 1.70× |
| CVTSS2SI r64 | 1 | 17.30 | 10.72 | 1.61× |

性能固定CPU8串行运行：独立进程7轮交错、3次预热、至少80ms目标；异常使用9轮同进程before/after/control复核。配对输出缓冲区偏移0/8/32均相对64字节对齐存储，输入位置不变，C5含义相同。新增指令计时重复各自1条真实libm实例；转换计时样本均为实际出现的r64形式，r32本轮未单独计时。

每一步分别对94、95、96、97、98条既有保护流进行PNO/iced对比，把新补齐形式纳入后续保护集。CVTSD2SI阶段旧SSE内存样本独立复测+2.2%，配对回到+0.19%（同源control +0.02%）；其他独立计时异常均复核，未发现稳定退化。

最终版相对本轮起始基线再次跑完94条保护流，关键路径及异常流共37条同进程配对，中位变化范围-3.01%～+0.89%。ALU −0.27%，整数混合流−3.01%，SSE寄存器+0.33%，C5内存−0.32%，RIP立即数−0.41%，VEX内存+0.02%，SIB+disp32 −0.08%。SIB无基址独立计时+3.3%，配对+0.23%（control +0.27%），未重现退化。上一批FDIVR m32、FLDL2T、FDIVR m64、FUCOMPP、FPREM1均纳入最终配对，未发现稳定退化；W1旧SSE保护流+0.09%，旧CET分组−0.54%。这些小幅或负向变化不作为确定性能优化收益，全部原始结果与control一并保留。

代码仅新增一份受校验GPR/VEC发射器及必要的0F 2D组合前缀选择：.text +112B（含对齐），.pno_decode_ext +1086B（含对齐），合计1198B；.rodata +1304B、.data.rel.ro +8B，合计只读数据1312B。只有pno_vec_try_legacy_0f本体增大106B，其他既有函数大小和指令数量不变；后续向量代码地址随之移动，因此用性能门禁验证布局影响。三份W1 ModRM组共享原WIG组，避免864B复制，原组号和原selector绑定不变，DE组仅新增FCOMPP槽位。

新增五项真实libm实例的PNO/iced耗时比约1.61～2.55倍：FCOMPP仍有较大的公共入口开销；转换、ADDPS、MINSS也尚未追平iced。转换性能样本为真实出现的r64编码，r32与组合前缀由正确性及边界用例覆盖。133个语义负向对照检查比较/转换身份、截断区别、源精度和GPR宽度，均被拒绝。最终2914个事务用例、34838对受保护边界测试通过，错误顺序和失败回滚保持正确。

五个阶段分别通过8/8 Release测试、四份真实程序语料的严格iced差分以及PNO/iced性能比较。新增73个先经iced probe核对的有效golden、333个错误用例；覆盖LOCK先于寻址、缺失selector/ModRM/SIB/位移、15字节边界TOO_LONG/TRUNCATED判定顺序、输出/cursor失败回滚。矩阵新增四项SSE编码的全部ModRM与五种REX组合，验证GPR宽度、WIG和扩展字段，并保留此前x87、向量W/L/vvvv及立即数覆盖；组合前缀的两种顺序、REX.W与三种模式另有golden和事务用例。

最终ASan/UBSan与pattern初始化各8/8，生成器可幂等重建；133个篡改操作或数据/向量宽度的语义负向对照全部被拒绝。ASan关闭当前环境不适用的LeakSanitizer。矩阵180,810次查询，165,174有效，15,636 INVALID；INVALID行只统计，判定顺序由事务测试验证。

```text
[PASS] transaction_operands         (2914 cases)
[PASS] vector guarded boundaries: 34838 full/probe pairs
checked=165174  len_ok=141953  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23221  invalid=0  trunc=0  error=0
```


[完整报告](libm-round-min-coverage-2026-11-04.json)。

## 2026-11-04：FSUBR m64fp / MOVUPD / VDIVSS

按 libm 样本频率逐项补齐 FSUBR m64fp、MOVUPD 和 VDIVSS，各出现 1 个实例。未支持数 3→2→1→0，最终 143,370/143,370 全部支持；libc/bash/ls 未支持数保持 0/0/3，ls 剩余 PACKUSWB×2、PSRLD imm×1。这里统计固定语料覆盖，完整 ISA 和 iced 的全部能力仍有差距。基线为上一批 FCOMPP、CVTSD2SI、ADDPS、MINSS、CVTSS2SI 完成后的工作区快照，不是 Git HEAD。vector form 345→349，发射器 85→86，分派表保持 35，唯一 ModRM 分组保持 19。

FSUBR m64fp 使用 DC /5，复用 checked x87 内存发射器，先完成读取再写结果，LOCK 在寻址前拒绝。严格差分区分 m32/m64、FSUB/FSUBR。MOVUPD 同时补齐 66 0F 10 加载与 66 0F 11 存储，支持寄存器/内存、WIG、扩展寄存器与 16/32/64 位模式；加载复用发射器，反向存储只新增一个扩展段发射器。VDIVSS 仅补 VEX F3 0F 5E，复用三操作数发射器，WIG/LIG、固定 XMM，全部 vvvv 源寄存器有效。本轮不增加 EVEX 或 Lift。

MOVUPD 和 VDIVSS 的 vec_width 均为 128，FSUBR 为 0；内存 addr_width 表示寻址宽度；FSUBR m64fp、MOVUPD、VDIVSS 的内存数据宽度由 op/form 区分，分别是 64、128、32 位。旧 ModRM 分组编号和单元绑定全部保留，只在原 DC 分组加入 FSUBR m64 的 /5 单元。

iced 确认 66 与 F2/F3 混用时，0F 10/11 由 F2/F3 选择 MOVSD/MOVSS，两种前缀顺序均如此。新增 MOVUPD 表行会暴露旧前缀优先级错误，因此在该 opcode 分支集中修正选择；原 0F 2D 转换规则保留。所有 legacy 0F 10/11 的 LOCK 在 checked ModRM 读取后、寻址与结果写入前拒绝：缺少 ModRM 时保留 TOO_LONG/TRUNCATED 优先级，已有 ModRM 时 INVALID 先于后续地址读取，失败恢复 cursor 和输出。

相对基线：.text +64 B，.pno_decode_ext +1072 B，.rodata +160 B，.data.rel.ro +8 B。只有存储形状增加发射器；已有公共入口之外的函数尺寸保持不变，部分后续函数地址随布局移动。报告保留归一化反汇编和中间失败性能候选的证据。

| 指令 | libm 实例 | PNO ns/条 | iced ns/条 | PNO/iced |
|---|---:|---:|---:|---:|
| FSUBR m64fp | 1 | 17.01 | 5.82 | 2.92× |
| MOVUPD 加载 | 1 | 21.71 | 10.04 | 2.16× |
| VDIVSS | 1 | 10.27 | 7.70 | 1.33× |
| MOVUPD 存储（合成） | 0 | 20.10 | 9.11 | 2.21× |

正式性能测试固定 CPU8 串行运行：独立进程 7 轮交错、3 次预热、以 80ms 为目标（重复次数上限 1000）；异常用 9 轮同进程 before/after/control 复核。配对输出缓冲区偏移 0/8/32 均相对 64 字节对齐存储，输入位置不变，C5 回退测试的偏移也指输出。三个阶段分别保护 99/100/102 条既有流，最终相对原始基线保护 99 条。前缀精简的首轮探索使用 CPU0，正式接受依据为随后 CPU8 的重测和最终累计比较。 新指令正式计时各自重复 1 条实际 libm 实例；MOVUPD 实际只有加载，存储另用经 iced 核对的寄存器、SIB disp8/disp32、RIP disp32 四种合成形式单独计时。

首版 VDIVSS 阶段将 MOVUPD 前缀修正放进公共前缀准备，导致部分转换和 CET 分组约 3% 的退化。两个前置分支候选仍有可重复退化，均未接受；最终保留既有前缀准备，将 0F 10/11 的修正放到 map/标量优先级判断之后，legacy 入口函数相对原始基线只增长 72 B。

最终相对本轮原始基线完成 99 条独立进程保护流及 39 条同进程配对复核。最初超过 1% 的 FLDLG2、CVTPD2PS 第二次确认分别为 +0.01%、+0.79%；FCOMP m64 与 FDIVR m64 的独立计时异常在配对中收敛到 +0.11%、+0.22%。39 条最终配对中位比变化范围为 −1.03%～+0.79%，未发现可重复超过 1% 的退化。控制副本也有布局/测量波动，微小负变化不作为确定加速。

| 保护流 | 相对原始基线耗时变化 |
|---|---:|
| 普通整数 ALU | +0.20% |
| 整数混合 | -0.35% |
| SSE 寄存器 | -0.31% |
| C5 内存 | -0.54% |
| RIP 立即数 | -0.31% |
| VEX SIB disp32 | -0.19% |
| EVEX 内存 | -0.43% |
| 整数/SSE/VEX/EVEX 混合 | -0.55% |
| 旧 F3+W1 分组 | +0.53% |
| CVTTPD2DQ | +0.19% |
| CVTPD2PS | +0.79% |

新增三个 libm 实例的最终 PNO/iced 耗时比分别为 FSUBR m64fp 2.92×、MOVUPD 加载 2.16×、VDIVSS 1.33×；MOVUPD 合成存储为 2.21×。本轮补齐覆盖并守住已有路径，尚未消除新形式的性能差距。

三个指令阶段及前缀分支精简阶段分别通过 8/8 Release 测试和四份真实程序的严格 iced 差分。新增 77 个先经 iced probe 核对的有效 golden、245 个错误用例，其中组合前缀额外覆盖 32 个有效用例、80 个 LOCK 边界用例；删除 4 个已失效的“未支持”断言。覆盖缺少 ModRM/SIB/位移、15 字节 TOO_LONG/TRUNCATED 顺序、LOCK 先于寻址以及 cursor/完整输出失败回滚。

矩阵扩展 MOVUPD 两个方向的所有 ModRM/REX 组合，以及 VDIVSS 的 W/L/vvvv/ModRM 组合，并保留既有转换、浮点和 x87 覆盖。共 187,466 次查询、171,830 有效、15,636 INVALID；该广域矩阵允许尚未实现的其他有效形式，所有已覆盖形式严格差分为零；INVALID 行只统计，错误顺序由事务测试验证。

最终 ASan/UBSan 与 pattern 初始化各 8/8，生成器幂等，144 个语义篡改负向对照全部被拒绝。ASan 关闭当前环境不适用的 LeakSanitizer。

```text
[PASS] transaction_operands         (3155 cases)
[PASS] vector guarded boundaries: 37473 full/probe pairs
checked=171830  len_ok=148681  len_bad=0  shape_bad=0  reg_bad=0  disp_bad=0  imm_bad=0  unsup=23149  invalid=0  trunc=0  error=0
```


[完整报告](libm-subr-mov-div-coverage-2026-11-04.json)。

## 2026-11-04 Legacy F2 标量双精度回退

64 位完整解码器对规范的 F2 [REX] 0F 编码复用已识别的前缀。MOVSD 的两个方向、MULSD 和 ADDSD 在发射器完成全部可能失败的读取后直接写调用方输出。其他命中的 F2 向量形式仍暂存结果，未命中的编码回到通用解析。

完整 libm 共 143,370 条。固定 CPU8 的 18 轮交错计时中，原版 16.69、本版 16.31、iced 13.88 ns/条，差距从 2.81 减至 2.43 ns/条，缩小 13.3%。其中六组真实样本覆盖 12,404 条实例。MOVSD 两个方向的寄存器计时使用合成编码。

| 指令和操作数 | 复用前缀节省 ns/条 | 直接写输出节省 ns/条 | 最终 PNO / iced，ns/条 |
|---|---:|---:|---:|
| MOVSD 10 寄存器 | 1.09 | 2.69 | 10.53 / 9.79 |
| MOVSD 10 内存加载 | 1.53 | 4.14 | 14.49 / 11.57 |
| MOVSD 11 寄存器 | 1.25 | 2.83 | 10.35 / 9.94 |
| MOVSD 11 内存存储 | 0.46 | 4.88 | 13.68 / 10.36 |
| MULSD 寄存器 | 1.14 | 2.32 | 11.17 / 9.70 |
| MULSD 内存 | 1.34 | 3.96 | 13.86 / 10.54 |
| ADDSD 寄存器 | 0.97 | 2.36 | 11.00 / 9.59 |
| ADDSD 内存 | 0.81 | 4.07 | 13.62 / 10.51 |

前两列来自分步对照，表示整个路径的边际耗时，含编译布局影响。快速入口原本只检查 F2 的资格。前缀对照在同样的字节匹配后重新收集前缀，暂存对照仍复制 152 字节结果。最后一列是最终构建与 iced 的独立计时。

每个候选通过 Release 的 8 项测试及四份固定语料严格差分。最终扫描 103 条保护流，同进程复核使用相对 64 字节对齐输出缓冲区的 0、8、32 字节偏移。机器码增加 544 B，其中公共代码增加 112 B，扩展段增加 432 B。最终检查还覆盖所有 REX 和 ModRM 的四种目标编码、逐字节失败回滚及 ASan/UBSan。

[完整结果及复现实验](f2-scalar-fallback-2026-11-04.json)

## 2026-11-04 x87 单字节分派与提交

在已有 D8–DF 分组表上，解码器把选择表项时读到的 ModRM 交给发射器。缺少 selector 返回 TRUNCATED，存在但无对应表项时返回 UNSUPPORTED，已识别的 selector 再检查 15 字节上限。段前缀、寻址、寄存器顺序沿用已生成的发射器。FSTP ST(i) 和 FXCH 从分组行直接调用各自的寄存器发射器。公共入口继续暂存完整结果。直接提交的试验缩短了目标流，却在慢整数、C5 或其他保护流上出现可重复退化，因此保留原提交策略。

| 形式 | 重读 ModRM | 分组查表 | 发射器分派 | 暂存并复制 | 真实样本 PNO 原版 → 本版 | iced |
|---|---:|---:|---:|---:|---:|---:|
| FLD m80fp | +0.01 | 0.56 | 1.70 | 5.30 | 17.88 → 17.61 | 7.28 |
| FSTP ST(i) | +0.00 | 0.68 | 1.07 | 5.44 | 12.85 → 12.27 | 4.88 |
| FXCH | +0.17 | 0.73 | 1.21 | 5.26 | 13.18 → 12.53 | 5.18 |

单位均为 ns/条。前四列是分层微基准的边际差值。首版微基准中编译器合并了两次读取，表中改用反汇编确认的双加载对照。分组查表与直调发射器按不同层分别测量，直接调用项含编译器能消除的准备工作。后两列保留原始 libm 字节，分别有 2,287、2,285、1,454 个实例。

完整 libm 的 143,370 条指令在 CPU8 交错测量 18 轮。各自中位数为原版 16.44、本版 16.35、iced 13.86 ns/条。按这三个中位数计算，差距从 2.58 变为 2.50 ns/条。同轮原版减本版的中位数为 +0.024 ns/条。绝对计时受同机负载影响，应同时参考原始配对和另一物理核心的结果。

每一步都完成 Release 8 项测试、libc/bash/ls/libm 严格 iced 差分、目标流及完整 libm 的 iced 计时。最终扫描 111 条既有保护流（含 8 条 F2），对 34 条重点流和异常流做同进程复核，另测普通和 REP 字符串。复核使用 0/8/32 字节输出缓冲区偏移和相同基线副本对照。最终配对增幅最高 0.78%。另有 835,584 个边界与回滚输入、160 个严格 iced 目标编码和 ASan/UBSan 验证。

机器码合计变化 +876 B，分派表和发射器编号沿用基线。[完整报告](x87-group-performance-2026-11-04.json)


## 2026-11-05 x87 存储转发分析

本轮只增加诊断实验，上一轮接受的七份源码哈希全部保持一致，未接纳新的生产优化。固定 CPU11，真实流与 iced 交错测量五轮，同时读取用户态硬件计数器。每次约一千万条计时解码，计数器按包含预热和初始计数扫描的总条数归一化。

| 真实流 | PNO ns/条 | iced ns/条 | PNO 存储转发阻塞事件/条 | iced 事件/条 |
|---|---:|---:|---:|---:|
| FLD m80fp | 18.05 | 7.61 | 5.01 | 0.01 |
| FSTP ST(i) | 12.82 | 5.22 | 6.03 | 0.01 |
| FXCH | 12.81 | 5.28 | 7.00 | 0.01 |
| 完整 libm | 16.60 | 14.02 | 2.27 | 0.33 |

`ld_blocks.store_forward` 是受阻加载事件数，不是阻塞周期数。反汇编显示公共提交读取九个 16 字节块和一个 8 字节尾部，而前面的发射器零散写入头部、寄存器和空操作数标签。iced 的结果对象为 40 字节，直接填充输出，不承担 PNO 的失败时完整输出不变契约。

隔离实验调用已接受的单字节分派。FSTP/FXCH 直接写入时事件接近零，增加完整暂存复制后约为六次/七次。仅复制 24 字节头部仍有约两次。按字段进行普通 C 复制时，编译器仍合并头部读取；强制窄读取后寄存器事件降到接近零。该 volatile 对照只用于定位，不是生产实现方案。FLD SIB+disp8 在单字节入口内部约一次，加入完整暂存复制后约五次，内存暂存和外层提交需分别优化。

另一个仅测试“构造已解析结果并复制”的实验，保留 152 字节复制，按寄存器形状分别构造宽写入。FSTP 从 7.74 降到 3.67 ns，事件六次降到接近零；FXCH 从 7.98 降到 6.07 ns，仍有约一次。未分形状的通用宽写入版本使 FXCH 变慢至 10.10 ns，原因是编译器生成了栈上拼装再宽读取；分形状后消除了这次栈中转，但一个常量宽写入仍被拆成两个 8 字节存储。这些是写入微基准，不是完整解码收益。

下一步优先在现有 x87 分派内试验 FSTP 的成块写入，保留公共 ABI 和事务暂存，再单独处理 FXCH 的拆分存储，最后处理 FLD 内存暂存。必须核对实际机器码和常量表布局；当前 x87 段后距离只读数据边界仅余 84 字节，增加代码或常量可能移动其他保护路径。每个生产候选仍须通过正确性、iced 差分、完整 libm 和含 F2 的保护流门禁。

三项共 6,026 条，占完整 libm 的 4.20%。按本轮同类流差值加权，全部追平 iced 对应约 0.36 ns/条整流空间，约占当前整流差距的 14%；这只是优先级估算，不能代替混合流实测。本轮重新运行 Release 8/8 测试与四份严格 iced 差分，结果与已接受版本一致，libm 143,370 条全部匹配，ls 仍有原有三条未支持。

[原始计数器、对照源码、反汇编和结果](x87-store-forward-analysis-2026-11-05.json)


## 2026-11-05 FSTP / FXCH 结果合并写入

在现有 x87 分派内，FSTP ST(i) 与 FXCH 先完成分组选择、长度和寄存器形式检查，再把头部、寄存器值和操作数标签写成七个完整的 16 字节块。标量值选择发生在向量构造之前，避免 FXCH 的常量存储被拆开，也避免形状分支合并引起的向量栈中转。FSTP 的第二个操作数值虽然无效，也写入相同块，以保持这条路径的存储形状。仍使用原有 152 字节事务暂存和成功复制；公共入口、前缀解析和错误顺序保持原样。失败时完整输出、cursor 和 IP 不变。

| 路径 | 同进程配对耗时变化 | 阻塞事件/条，原版 → 本版 | 周期/条，原版 → 本版 / iced |
|---|---:|---:|---:|
| FSTP ST(i) | -14.09% | 6.037 → 0.004 | 57.61 → 49.90 / 23.62 |
| FXCH | -14.31% | 7.038 → 0.002 | 57.55 → 48.80 / 23.39 |

配对耗时与硬件事件来自各自独立的采样轮次，均固定 CPU8。硬件事件取三轮中位数，按包含预热与计数扫描的实际解码总数归一化。`ld_blocks.store_forward` 表示事件数，不是阻塞周期。目标流仍使用实际 libm 的 2,285 条 FSTP 和 1,454 条 FXCH。FSTP 单独合并写入曾获得约 17% 的配对收益，但比较混合流重复变慢 2.29%，没有接受。最终共同写回保留了两条目标流约 14% 的收益，并通过保护门禁。

完整 libm 的 143,370 条指令做了 18 轮 ABBA 计时，原版 16.836、本版 16.814、iced 14.226 ns/条；同轮配对节省中位数为 0.016 ns/条。随后 15 轮同进程复核为 +0.35%（同源控制副本 −0.19%）。整流尚未测得稳定收益，不能把目标流的加速直接外推为完整 libm 的差距缩小。后期绝对耗时随运行环境升高，原始周期计数与全部样本一并保留。

最终扫描 111 条保护流，含八条 F2 流，并对关键路径、异常流及字符串流做合计 50 条同进程配对复核。输出缓冲区偏移为相对 64 字节对齐存储的 0/8/32 字节，输入不变。最终增幅最高为 VMULSS 的 +0.86%。普通整数 −0.30%、整数混合 +0.36%、SSE 寄存器 +0.25%、C5 −0.13%、RIP −0.09%、SIB disp32 +0.09%，F2 八条流介于 −0.15% 与 +0.68%。此前异常的比较混合流最终复核为 +0.43%（控制副本 +0.12%），未发现可重复超过 1% 的退化。小幅变化不作为保护路径的优化收益。

保留版本的 x87 段从 876 B 减到 869 B，公共 `.text` 与包含 F2 的 `.pno_decode_ext` 逐字节相同。16 B 常量使用原有只读段对齐空隙，段长、所有既有表地址和分派单元不变；只读段仅空隙中的一个字节发生变化。x87 入口单独关闭跳转/标签对齐填充，以避免跨过后续只读数据页边界。初版冗余清零、向量分支合并、恢复默认填充及额外尾调用等候选已撤回，原因和全部结果保留在报告中。

每个代码候选都通过 Release 8 项测试、libc/bash/ls/libm 严格 iced 差分，并与 iced 比较目标流和完整 libm。最终新增 192 个先经 iced 确认的用例，覆盖全部 ST(i)、16/32/64 位模式、66/F2 前缀与 13 个段前缀形成的 15 字节指令。现有受保护边界测试复用这些用例检查逐字节截断、完整失败回滚及输出哨兵。最终 3,162 个原有事务用例、192 个新用例和 38,814 对 full/probe 边界检查通过；另有 835,584 个输入与冻结基线的语义/错误/回滚哈希一致，以及 160 个严格 iced 目标编码。ASan/UBSan 8/8 通过，最终重建代码与正式计时版本在相同地址逐字节一致。

[完整报告、候选源码、复现实验及原始样本](x87-register-write-2026-11-05.json)

## 2026-11-05 x87 混合流分派与布局复核

上一轮 FSTP/FXCH 合并写入消除了目标流的存储转发阻塞，但两种指令只有 3,739 条，占完整 libm 的 2.61%。本轮用相同原始字节对比交错顺序与按形式分组的顺序：合并写入相对此前版本，分组后的目标流快 14.55%，保留原相对顺序的提取流却慢 1.80%。提取流删除了其他指令，会改变分支历史，不能直接代表完整 libm。

固定 CPU 后启动 perf 的五轮复测显示，合并写入给每条目标指令增加约 15.61 条退休指令，给其他 x87 增加 3 条；按实际频率加权为完整 libm 每条约 0.61 条，与整流计数差一致。原入口分别判断 FSTP 和 FXCH，虽然两者进入同一写回块，交错流仍有每条约 0.362 次误预测。目标流的存储转发事件从约 8 次降到接近零后，这些分派与头部构造开销仍然存在。

最终版本在现有选择表行的空闲位中缓存“使用寄存器块写回”和“交换形式”，先区分 ModRM 的寄存器/内存形式，再检查提示位。内存形式继续走原发射器。编译期检查保证提示不占用原有标志位，而且只能出现在寄存器选择单元。原有选择表读取、错误顺序、152 字节事务暂存、成功复制及七个块存储全部保留。

| 路径 | 基线 ns/条 | 本版 ns/条 | iced ns/条 | 额外说明 |
|---|---:|---:|---:|---|
| 提取的 FSTP/FXCH 交错流 | 14.736 | 10.961 | 8.266 | 同批计数器：误预测 0.3615 → 0.0005 次/条 |
| 提取的全部 x87 | 18.849 | 17.199 | 9.483 | 同批计数器：84.46 → 77.08 周期/条 |
| 完整 libm，CPU8 | 16.825 | 16.770 | 14.179 | 18 轮配对变化中位数 −0.44% |
| 完整 libm，CPU11 | 16.533 | 16.420 | 13.933 | 18 轮配对变化中位数 −0.91% |

前两行来自最终 PMU 批次，后两行分别来自两颗物理核心的 ABBA 长测；不同批次的绝对耗时不混用。完整 libm 的同轮节省中位数分别为 0.074、0.151 ns/条，18 轮中分别有 13、18 轮更快。同位置正向/反向链接复核整流为 −0.67%/−0.50%。收益较小，完整 libm 仍明显慢于 iced。

本轮还修正了测量中的链接位置偏差。旧的同进程工具把候选放在第二个位置、同源控制放在第三个位置；三份都使用完全相同的基线时，第二份在比较混合流上仍慢约 2.3–2.5%，在 MOVSD 寄存器流上慢约 1.3%，第三份却接近持平。因此这两项原始候选增幅不能直接判为代码退化。新增相同位置的无改动对照、反向链接和独立生产布局 ABBA 后，比较混合流分别为 −0.15%、+0.54%、+0.45%；MOVSD 寄存器同位置/反向复核为 −0.71%/−0.45%。这些对照使用相对 64 字节对齐存储的 **0/8/32 字节输出缓冲区偏移**，输入没有偏移。

FSTP 首次同位置复核出现 +1.20%，延长后为 +0.49%，反向 +0.14%，独立 ABBA +0.11%，未复现初测异常。最终扫描 111 条保护流，含八条 F2，并对 41 条重点、异常及字符串流做同进程复核。普通整数、SSE、C5、RIP、SIB、混合流和原有 x87/F2 路径未发现稳定退化。全部原始结果与上述位置校正结果同时保留，未把小幅波动算作保护路径收益。

x87 段由 869 B 减为 832 B，公共 `.text` 和 F2 `.pno_decode_ext` 的地址及机器码逐字节相同。18 个现有数据表的地址、大小不变，只改了 48 个选择单元的高位提示；常量内容和布局不变。单纯布尔表达式改写没有改变机器码；把字符串判断移出分组路径和缩短长度变量的候选也完成了测试与 iced 对比，最终选择寄存器/内存优先的顺序。比较流的链接偏差与候选内部的分支布局影响在报告中分别记录。

每个候选均通过 Release 8/8 与 libc/bash/ls/libm 严格 iced 差分。最终 ASan/UBSan 8/8、835,584 个语义/错误/失败回滚输入、160 个严格 iced 目标编码通过；四份语料结果与基线一致，ls 仍只有原有三条未支持。重建后的代码和数据段与正式计时版本在相同地址逐字节一致。

[完整报告、源码差异、复现脚本、布局对照及原始样本](libm-x87-mixed-dispatch-2026-11-05.json)

## 2026-11-05 当前 libm 剩余性能差距

本轮只做分析，生产解码器保持上一节接受的版本。固定 CPU8，重新测试 139 条完整、分组和形状流，其中 114 种指令形式覆盖原始 libm 的 88.61%。七轮交错计时中，完整 libm 为 PNO 16.525、iced 14.053 ns/条，相差约 17.6%。另一批五轮硬件计数测量为 16.885/14.286 ns/条；各批次分别比较，不混用绝对时间。

完整流每条指令约退休 207.3/143.1 条指令、37.2/21.3 次分支；误预测为 1.154/1.072 次，存储转发阻塞为 2.118/0.330 次。现阶段差距更多体现为额外工作和结果构造，不能仅靠继续减少误预测解释或解决。阻塞事件是事件数，不是阻塞周期。

| 形式 | 实例数 | PNO ns/条 | iced ns/条 | PNO 存储转发阻塞事件/条 |
|---|---:|---:|---:|---:|
| MOVAPS 内存存储 | 2,557 | 18.64 | 8.76 | 6.47 |
| FLD m80fp | 2,287 | 18.53 | 7.85 | 5.02 |
| FSTP m80fp | 1,094 | 18.88 | 7.47 | 5.04 |
| MOVDQA 内存加载 | 7,367 | 14.35 | 10.84 | 2.01 |
| MOV r64, rm64（本语料均为内存） | 3,872 | 13.65 | 8.52 | 2.22 |
| LEA r64, m | 2,504 | 15.93 | 8.80 | 2.02 |
| MOVSS 加载（本语料均为内存） | 1,329 | 22.57 | 11.36 | 7.07 |

表中来自同一硬件计数批次。按原相对顺序提取的单形式流会改变分支历史，频率乘耗时差仅用于排列机会，不能相加后当成完整流的因果分解或预计收益。MOVDQA 寄存器形式已快于 iced：6.46/9.54 ns/条；MOVAPD 寄存器形式在七轮计时中也已快于 iced，6.97/9.86 ns/条。优化应明确限定内存形式。

单独的、**不参与计时**的路径计数构建通过完整 libm 严格 iced 差分，确认 47,112 条指令（32.86%）仍走完整结果暂存和复制：快速路径暂存 23,891 条，通用回退暂存 20,725 条，其他 F2 暂存 2,496 条。MOVAPS 存储全部走快速暂存；MOVSS、FLD m80fp、FSTP m80fp 全部走通用暂存。MOVDQA 全部直接提交，LEA 也直接提交；它们的内存问题来自局部操作数构造/写回，不能归因于外层 152 字节复制。

完整流周期采样中，`pno_dec_decode` 符号占 67.64%，但展开内联信息后，39.08% 属于快速解码主体，20.80% 属于外层 API 自身；两处完整结果复制语句分别占 5.57% 和 3.61%，暂存资格判断占 2.65%。因此不能把 67.64% 全部算成公共分派。采样定位到复制附近的约 9.17% 也不是直接删除复制就能全部回收的时间。普通整数内存操作数赋值和 SSE 内存操作数赋值同样出现在热点中。

建议下一轮按以下顺序做受控实验：

1. **MOVAPS/MOVUPS 内存存储的提交。** 先以本语料中的 MOVAPS 存储为目标，把地址解析可能失败之前的输出写入移到成功之后，再精确评估该形状直接提交；不能取消所有 `0F` 指令的暂存。
2. **FLD m80fp 与 FSTP m80fp。** 两者合计 3,381 条，仍有约五次转发阻塞；先分开量化内存操作数暂存与外层复制，保持现有 x87 分派和错误顺序。这与已经优化的 FSTP ST(i) 是不同路径。
3. **MOVDQA、MOV、LEA 的内存结果构造。** 优先限定单个传统快速路径，验证局部操作数暂存复制的收益，再考虑共享；保护已经领先的 SSE 寄存器形式。
4. **F3 MOVSS 回退。** 当前约 501 条退休指令、94 次分支，对比 iced 的约 194 条、31 次；评估已有 F2 前缀复用及“解析完成后写出”的方法。

FSTP ST(i)/FXCH 的转发阻塞已接近零，但仍约 281 条退休指令、40 次分支，对比 iced 的 112–114 条、16 次。若继续优化这两项，应改查通用回退、形状准备和头部构造，继续微调拆分存储的优先级已降低。

PNO 的结果对象为 152 字节，iced 为 40 字节，失败时输出不变的契约也不同；这些差异需要纳入实现取舍。本语料是 64 位 `.text` 线性解码，频率不是 libm 运行时执行热点；包含 7,604 条 VEX，没有 EVEX，不能据此评价 EVEX 的整体性能。本轮 Release 8/8、libc/bash/ls/libm 严格差分通过，所有生产源码哈希与接受版本保持一致。

[完整排名、路径计数、采样归属、源码依据及复现脚本](libm-remaining-gap-analysis-2026-11-05.json)


## 2026-11-05 MOVAPS 内存存储结果写入优化

最终保留原公共入口、前缀解析和 152 字节事务暂存/成功复制。在 MOVAPS 内存存储完成地址解析与 RIP 修正后，按字段组合寻址信息，以完整块写入结果，减少随后宽复制遇到的拆分存储。直接复制 16 字节内存元数据的候选会阻碍局部操作数的标量替换，并让普通整数每条多退休四条指令；显式组合命名字段后，整数恢复到与基线相同的约 133 条。

为保护相邻 MOVAPS 寄存器形式，也合并其头部和操作数内容的写入，但向量属性和第一个操作数标签保留普通字段存储。仅优化存储的候选使 MOVAPS 加载慢约 3%–6%；强制合并寄存器的所有元数据则使部分 F2/UNPCKHPD 链接布局敏感。最终选择上述较小范围的寄存器调整。三个改变公共暂存资格或重定向目标缓冲区的候选均因保护路径退化撤回。

| 路径 | 原版 ns/条 | 本版 ns/条 | iced ns/条 | 复核 |
|---|---:|---:|---:|---|
| MOVAPS 内存存储，2,557 条 | 18.646 | 9.514 | 8.995 | 独立中位数快 49.0%，同进程配对快 50.54% |
| MOVAPS 寄存器加载，1,046 条 | 9.834 | 9.595 | 8.961 | 同进程配对快 2.78% |
| MOVAPS 内存加载，35 条 | 18.570 | 15.905 | 9.470 | 同进程配对快 12.76% |
| 完整 libm，CPU8 | 17.356 | 17.331 | 14.960 | 18 轮 ABBA 同轮变化中位数 −0.287% |
| 完整 libm，CPU11 | 16.406 | 16.254 | 13.920 | 18 轮 ABBA 同轮变化中位数 −0.937% |

前三行是最终七轮交错计时，后两行分别是两颗物理核心的长测，各批次独立比较。完整流 18 轮中分别有 12、17 轮更快，同轮节省中位数为 0.051、0.154 ns/条。按各自耗时中位数计算，完整 libm 相对 iced 的差距从 16.02%/17.86% 缩至 15.85%/16.76%。目标形式仅占静态指令的 1.78%，提取也改变了分支历史，不能把目标流约 50% 的收益外推到整流。

固定 CPU 后启动 perf 的五轮计数中，MOVAPS 存储从 81.09 降到 39.23 周期/条，iced 为 37.21；存储转发阻塞从 6.482 降到约 0.000006 次/条，iced 为 1.057。退休指令数约 207.39 → 206.97，收益主要来自消除转发阻塞，仍有约 207 对 iced 145 条的工作量差距。普通整数为 20.17 → 20.21 周期，退休指令和分支数不变。这里报告事件次数，不将其解释为阻塞周期。

最终扫描 111 条保护流，并对 46 条重点/异常流做同进程配对，另做延长、无改动同位置、反向链接、MOVAPS 加载分形状和字符串复核。普通整数、SSE、C5、RIP、SIB、混合流、F2 与 x87 的生产布局复核未发现稳定退化。比较混合流的正向/反向位置校正为 −0.285%/+1.396%，独立生产布局 12 轮 ABBA 为 +0.189%；仍保留链接布局敏感性的限制，不宣称任意链接布局都无回归。所有配对中的 0/8/32 字节均指相对 64 字节对齐存储的**输出缓冲区偏移**，输入没有偏移。

最终 `.text` 增长 816 B，`.rodata` 增长 32 B；F2 扩展段和 x87 段大小不变。只读段跨到下一 4 KiB 页，既有表地址移动 4,096 或 4,128 B，不能称为布局不变。18 个命名数据表大小均不变，其中 17 个逐字节相同；另一个发射器指针表的 86 个目标函数保持一致，仅地址重定位。

新增 4,352 个先经 iced 确认的用例，覆盖 MOVAPS 两个方向、内存与寄存器、所有 REX 位、SIB、RIP、正负位移及前缀补齐至 15 字节的指令边界。最终受保护页测试共检查 90,094 对 full/probe 边界。Release 8/8、ASan/UBSan 8/8、四份固定 libc/bash/ls/libm 严格差分、11,968 个目标矩阵编码全部通过；ls 仍只有原有三条未支持。另有 27,029,376 个跨模式、前缀、相邻操作码和截断输入，与冻结基线的语义/错误/完整失败回滚哈希一致。最终重建代码与数据段在相同地址逐字节匹配正式计时版本。

[完整报告、所有候选、原始样本、源码差异与复现脚本](movaps-store-optimization-2026-11-05.json)

## 2026-11-05 FLD/FSTP m80fp 内存操作数写入优化

最终只替换 legacy `DB /5`、`DB /7` 两个选择表项的发射器，新增独立的
`dec_x87_mem.c`。它先完成共享寻址解析及 RIP/EIP 修正，再组合命名字段，
用宽存储写出内存操作数和尾部 NONE 标签。16/32/64 位模式共用此路径。
公共入口、原有 x87 分派、头部写入、152 字节事务暂存及成功复制均保持原样。
生成器在原发射器指针表末尾追加一项，编译期断言保护编号、选择项和结构布局。

分层实验中，原发射器相比只解析地址的包装多约 12 周期及一次存储转发阻塞；
此差值也包括校验和操作数构造，不能全部归于 24 字节复制。直接输出与事务复制
包装的差值为约 20–23 周期、四次转发阻塞；这些包装没有公共分派，不能与完整
解码周期简单相加。最终完整目标路径的转发阻塞从约 5.01/5.04 次降到 2.01 次。
这里统计事件次数，不将其解释为阻塞周期。

把头部也合并写出的候选曾将阻塞降到接近零，但公共入口的新分支和寄存器分配
影响了 FSTP ST(i)、FXCH 及其他 x87 混合流；合并提示位检查也没有完全消除影响，
因此撤回。最终选择通过已有间接分派调用专用操作数发射器，保留公共头部构造。
17 个实验阶段均完成 Release 测试、四份固定 iced 差分及目标流/iced 性能对比；
各阶段的接受或撤回理由保存在报告中。

| 路径 | P 核周期/条：原版 → 本版 | iced 周期/条 | E 核独立 ABBA 耗时变化 |
|---|---:|---:|---:|
| FLD m80fp，2,287 条 | 86.60 → 65.94 | 34.37 | −8.95% |
| FSTP m80fp，1,094 条 | 82.53 → 65.51 | 33.29 | −4.38% |

P 核为 CPU0 上五轮固定核心计数，E 核为没有 SMT 同胞的 CPU20 上九轮独立
生产布局 ABBA。两批实验不可混合比较；CPU20 的原版/本版/iced 耗时中位数
分别为 FLD 39.229/35.681/17.598 ns、FSTP 35.645/34.121/17.404 ns。
ABBA 百分比按同轮比值计算，不等于独立中位数之比。最终仍约有 iced 两倍的
目标路径成本：P 核退休指令约 353/354 条，对比 iced 的 137/138 条。

完整 libm 的 18 轮长测，CPU0 同轮耗时变化中位数 +0.415%，CPU7 为 −0.092%；
CPU20 九轮为 +0.080%，同进程配对为 −0.04%。本轮整流基本持平，未得到稳定的
完整 libm 收益。两项目标只占静态解码流的 2.36%，提取流也改变了分支历史，
不能把目标流收益直接外推到整流。

最终扫描 111 条保护流，对 51 条重点/异常流做同进程配对。普通整数 +0.01%、
整数混合 −0.13%、SSE 寄存器 −0.03%、C5 −0.01%、RIP +0.03%、SIB +0.02%、
EVEX 内存 +0.01%、整数/SSE/VEX/EVEX 混合 −0.38%；八类 F2 在 −0.10%～+0.10%。
MOVAPS 存储的独立 ABBA 为 +0.20%，寄存器/内存加载控制也保持基线。
EVEX mask、PEXTRW、VDIVSS 和普通字符串在部分复制链接布局中有正向波动；
无改动同位置、反向链接及生产布局复核均保留原始记录。最终生产布局复核变化
分别为 +0.34%、+0.18%、−1.14%、−1.47%，未确认超过 1% 的稳定退化。
主机负载和复制链接位置有明显波动，不宣称任意链接布局都无差异。
所有配对的 0/8/32 字节均为相对 64 字节对齐存储的**输出缓冲区偏移**，
包括 C5 回退检查；输入位置不变。

布局复核：125 个既有命名 `pno_` 函数的地址及机器码逐字节相同；旧 x87
入口和 F2 段也完全相同。新增 x87 辅助代码 1,105 B，`.rodata` 增加 32 B，
发射器指针表增加 8 B。18 张既有命名数据表地址不变，只有两个选择表项改变，
发射器指针表原有 86 项逐字节不变。`.text` 大小不变，其五字节差异位于
启动/析构代码的重定位，不在解码函数中；`.rodata` 起始地址保持不变。

新增 1,216 个先经 iced 确认的组合，最终共 101,380 对 full/probe 受保护页
边界检查。Release、ASan/UBSan 各 8/8，四份固定真实程序严格差分及 14,688 个
目标矩阵编码全部通过；ls 只有原有三条未支持。24,026,112 个输入的有效语义、
错误分类及完整失败回滚与冻结基线哈希相同。生成器幂等；最终重建的代码/数据
段在相同地址逐字节匹配正式计时版本。

[完整报告、候选、原始样本、源码差异及复现脚本](x87-m80-optimization-2026-11-05.json)

## 2026-11-05 MOVDQA / SSE 内存结果写入优化

本轮从 MOVDQA 内存形式入手，在既有 `66` 快速 SSE2 表分支中，用命名字段
组合寻址信息，再写标签、8 字节地址字段和 16 字节尾部，替代原来的 32 字节
整操作数赋值。该操作数包含 24 字节内存描述。普通前导 `66` 原本就直接输出，
本轮收益不能归因于删除外层 152 字节复制；附加前缀的事务规则保持原样。
解析、RIP 修正和所有可能失败的检查仍先于修改的结果写入。

先后比较了逐字段写入、对齐、寄存器分支提示、32 字节组合复制和两种分块写入。
对齐和分支提示会影响其他布局或前缀形式，均撤回。32 字节组合复制虽保持段地址，
仍使 MOVAPS 内存加载慢约 1%；两个分块候选也让该加载路径多退休一条指令。
最终进一步把相邻 MOVAPS 加载/MOVUPS 加载与存储的整操作数赋值改为命名字段
写入，消除这条旁路退化。原 MOVAPS 存储专用写回、公共入口和寄存器分支保留。
八个候选阶段均运行 Release 测试、四份固定 iced 差分和目标性能对比。

| 路径 | 基线 ns/条 | 本版 ns/条 | iced ns/条 |
|---|---:|---:|---:|
| MOVDQA 内存加载，7,367 条 | 13.949 | 9.372 | 10.602 |
| MOVAPD 内存加载，137 条 | 13.796 | 8.302 | 10.406 |
| MOVDQA 寄存器加载，1,549 条 | 6.381 | 6.261 | 9.282 |
| MOVAPS 内存加载，35 条 | 15.673 | 11.674 | 9.062 |
| MOVAPS 内存存储，2,557 条 | 8.951 | 8.847 | 8.520 |

表为 CPU7 的七轮交错计时。MOVDQA/MOVAPD 内存分别快约 32.8%/39.8%，
此次目标流已快于 iced；MOVAPS 内存加载快约 25.5%，仍慢于 iced。
MOVUPS 合成加载/存储的独立 ABBA 分别快 26.51%/24.95%。
提取流改变分支历史，不能按频率直接相加来预测完整 libm 收益。

固定 CPU 后启动 perf 的五轮计数中，MOVDQA 内存从 62.13 降至 41.43 周期，
iced 为 47.15；存储转发阻塞事件从 2.013 降至约 0.000002 次/条，退休指令
反而从 204.25 增至 209.26。MOVAPS 内存加载从 70.40 降至 51.71 周期，
退休指令减少两条，转发事件仍约七次。事件次数并不等于阻塞周期，不能据此
给每次事件分配固定成本。普通整数的周期约 20.15→20.13，退休指令数保持不变。

完整 libm 的 18 轮长测如下。百分比为同轮耗时比值的中位数，不等于独立中位数之比。

| 核心 | 基线 ns/条 | 本版 ns/条 | iced ns/条 | 同轮变化 | 更快轮数 |
|---|---:|---:|---:|---:|---:|
| CPU7 | 16.231 | 16.112 | 13.911 | −0.760% | 17/18 |
| CPU9 | 18.245 | 18.171 | 15.801 | +0.348% | 8/18 |

主核心有小幅收益，换核后未复现稳定整流收益。按各自耗时中位数计算，本版完整
libm 仍比 iced 慢约 15%–16%。本语料为 143,370 条静态线性解码指令，
不是 libm 运行时执行频率。

最终扫描 111 条保护流、配对 54 条重点/异常流，再复核独立生产布局和另一颗核心。
普通整数 −0.758%、SSE 寄存器 −0.869%、C5 −0.659%、RIP −0.073%、
SIB disp32 −0.240%、EVEX 内存 +0.124%、整数/SSE/向量混合 +0.465%；
FLD/FSTP m80 分别 −0.068%/−0.164%。MOVAPS 内存加载在另一颗核心仍快 25.11%。
FS 前缀初筛波动较大，后续生产布局为 +0.073%，另一颗核心为 −0.447%。
ADDSD 内存在短批次出现 +1.70% 波动，延长至每次约 2,400 万条、12 轮 ABBA
后，CPU7/CPU9 分别为 −0.036%/−0.670%，无改动/反向位置校正为
+0.290%/+0.423%，未复现对应退化。其余七类 F2 的生产布局复核为
−2.375%～−0.293%。
复制链接布局中，FS 前缀和标量/SIMD 混合的反向位置校正仍有约 +1.15%/+1.59%
波动，生产布局复核没有对应幅度；不宣称任意链接布局都无回归。
所有配对的 0/8/32 字节均为相对 64 字节对齐存储的**输出缓冲区偏移**，
包括 C5 回退；输入位置不变。

最终 `.text` 缩小 32 B，主解码函数缩小 26 B，栈帧仍为 520 B。
F2/x87 段大小不变、地址提前 32 B；只读段和数据表大小/地址不变。
17 张非指针命名表逐字节相同，发射器指针表目标函数相同，仅发生重定位。
因此控制住了代码体积，但没有声称所有代码地址不变。

新增 78,336 个 SSE2 和 4,352 个 MOVUPS iced 确认用例；严格目标差分全部通过。
最终共有 1,114,868 对受保护页边界检查，Release、ASan/UBSan 各 8/8。
四份固定真实程序严格差分保持基线，ls 只有原有三条未支持。
129,140,352 个跨模式/前缀/相邻操作码/截断输入的有效语义、错误分类和完整
失败回滚与冻结基线一致。最终重建的代码/数据段逐字节匹配正式计时版本。

[全部候选、原始样本、源码差异与复现脚本](movdqa-memory-optimization-2026-11-05.json)

## 2026-11-06 F3 / MOVSS 前缀复用与结果写入优化

最终保留公共 Decode/Probe 入口、暂存资格及 152 字节成功复制。在既有 F3
快速分派内，ENDBR64/MOVDQU 保持优先；其余规范 `F3 [REX] 0F` 形式交给一个
独立辅助函数。MOVSS 两个固定形式直接使用共享 ModRM/寻址/RIP 解析，完成
全部可失败读取后合并结果块写入；其他向量形式复用原选择器和已解析前缀。
标量或未知操作码继续通用回退。未增加指令形式，其他前缀顺序及 16/32 位
模式保留原处理方式。

同一实验二进制的分层包装中，MOVSS 加载跳过通用标量分派约省 13.6 周期，
复用前缀再省约 4.8 周期，直接输出相对暂存复制约省 18.8 周期。包装本身的
调用、栈帧和链接布局也参与差值，因此这些数字用于定位，不能相加当成生产
路径的精确归因。39,936 次语义核对确认包装在所测输入上与完整解码一致。

直接取消 F3 暂存以及两种延后处理的候选虽提高目标性能，却改变公共入口的
代码生成，出现整数、SSE 或 MOVAPD 回归，均未保留。最终恢复原入口，在
暂存内合并写入。仅处理 MOVSS 时，旧 F3+REX.W 分组出现约 4% 的可复现退化；
复用其他规范 F3 向量前缀后，该组从约 73.1 降至 58.3 周期，问题消除。

SSE 寄存器控制流还曾多退休一条指令。单步跟踪定位到 PSHUFD：145→148 条，
其中两条用于重复写 mask/zero，一条将 cursor 写回栈；PXOR 指令数保持不变。
删除公共成功头部必然覆盖的两处赋值后，PSHUFD 为 146 条，三指令控制流平均
只多约 0.33 条，周期恢复为 26.87→26.88。保留 cursor 写入，不改变内部游标语义。
七个改动候选及无改动构建均运行 Release 测试、固定 iced 差分和目标性能对比。

| 路径 | 基线 ns/条 | 本版 ns/条 | iced ns/条 |
|---|---:|---:|---:|
| MOVSS 内存加载，1,329 条 | 22.136 | 10.500 | 11.153 |
| MOVSS 内存存储，463 条 | 21.326 | 10.138 | 10.206 |
| MOVSS 寄存器加载，合成 4,096 条 | 15.695 | 9.285 | 9.642 |
| MOVSS 寄存器存储，合成 4,096 条 | 15.394 | 9.475 | 9.410 |

表为 CPU7 七轮交错计时；寄存器形式不在本 libm 语料中，单独使用重复合成流。
最初只有一条指令的寄存器流放大了双方初始化成本，其数据未用于最终结论。
另一颗核心的 12 轮生产布局 ABBA 中，加载/存储内存分别快 52.71%/52.56%，
寄存器分别快 43.76%/44.80%。目标内存形式已接近或略快于 iced。

五轮硬件计数中，加载为 96.80→47.01 周期，iced 为 49.95；存储为
95.07→44.58 周期，iced 为 45.50。对应退休指令从 500.53/479.55 降到
233.75/232.65；存储转发阻塞事件从约七次降至约一次。事件次数不是阻塞周期。
这里仍保留完整事务复制，收益来自减少分派/形状准备和改变结果写入方式。

完整 libm 的 18 轮长测如下。百分比按同轮耗时比值计算，不等于独立中位数之比。

| 核心 | 基线 ns/条 | 本版 ns/条 | iced ns/条 | 同轮变化 | 更快轮数 |
|---|---:|---:|---:|---:|---:|
| CPU7 | 17.247 | 17.046 | 15.210 | −1.226% | 17/18 |
| CPU9 | 19.115 | 18.975 | 16.765 | −1.160% | 16/18 |

两颗核心均复现小幅整流收益。按各自耗时中位数计算，同批次相对 iced 的差距
分别从 13.39%→12.07%、14.02%→13.19%。不跨批次比较历史绝对耗时。
语料共 143,370 条静态线性解码指令；提取流会改变分支历史，不能把目标收益
按频率直接相加来预测整流。

最终扫描 111 条保护流、配对 48 条重点/异常流，并对 31 条生产布局控制流做
12 轮 ABBA。普通整数 −0.686%、SSE 寄存器 +0.661%、C5 −0.635%、RIP +0.138%、
SIB disp32 −0.058%、整数/SSE/向量混合 +0.950%；旧 F3+REX.W 分组 −21.395%。
SSE 延长计时在 CPU7/CPU9 为 +0.333%/+0.410%；另一颗核心的混合流为 −0.115%。
MOVDQU 存储、MOVSD 加载/存储、FXCH 的短批次异常也经过两核延长复核：最大
正向变化约 +0.34%，未确认稳定退化。复制链接位置会产生不同幅度的波动，报告
保留 before/after/control 原始数据，不声称任意链接布局都性能相同。所有
0/8/32 字节偏移均指**输出缓冲区**相对 64 字节对齐存储的偏移，包括 C5，
输入位置不变。

最终 `.text` 增长 240 B，扩展段增长 1,104 B，合计 1,344 B；主解码函数增加
220 B，Probe 增加 10 B。公共入口源码逐字节不变，主栈帧仍为 520 B，但生成的
机器码布局发生变化。x87 段大小不变、地址后移 1,344 B；只读段大小/地址不变。
17 张非指针命名表逐字节相同，发射器指针表的 87 个目标函数相同，仅地址重定位。

新增 4,352 个 iced 确认用例；总计 1,168,324 对受保护页 full/probe 边界检查。
Release、ASan/UBSan 各 8/8；固定 libc/bash/ls/libm 差分保持基线，ls 仍只有
原有三条未支持。71,499,296 个输入的有效语义、错误分类及完整失败回滚与冻结
基线一致，6,528 个 MOVSS/PSHUFD 编码的严格 iced 差分无差异。最终重建代码与
数据段在相同地址逐字节匹配正式计时版本。

[全部候选、原始样本、单步跟踪、源码差异与复现脚本](movss-fallback-optimization-2026-11-06.json)

## 2026-11-06 MOV/LEA 直接提交与热路径布局

64 位 MOV 内存加载和 LEA 的候选在全部可失败的寻址解析完成后直接写输出，
省去 32 字节内存操作数复制。第一轮保留原有生产基线，因为候选在 SSE 或其他
保护流上出现退化。只写字段的候选在 CPU7/CPU9 的 SSE 内存混合流分别慢
6.95% 和 8.30%。

对同一静态库改变链接位置后，MOVAPD 内存加载分别从 39.58/37.77 降到
34.67/34.89 周期/条，前端未供给槽位约减半，退休指令、访存和分支误判计数
基本一致。SSE 内存混合流在相同直接提交机器码下，单核布局差值达
3.39 周期/条。只写字段的候选平均每条另多退休 0.67 条主机指令、
0.33 次加载和 0.33 次存储。

32 字节入口对齐版使 MOV 加载和 LEA r64 在两核均距 iced 约 1% 以内，
完整 libm 耗时减少 0.33%/1.22%，可执行代码段合计增加 1,328 B。
带立即数的 SIMD 混合流延长复测仍慢 1.92%/1.39%，因此恢复基线。
拆出 `66/CS` 快路径以及为 NOP 单独提交结果的候选也触发了保护流退化。

布局候选逐项通过 Release 8/8、固定语料 iced 严格差分和 75,072 条
目标编码差分。13,875,840 个输入的错误分类和失败回滚与冻结基线一致。
入口对齐版在两核各筛查 128 条保护流。恢复后重新构建的代码和数据段逐字节
匹配原基线，ASan/UBSan 8/8。

[直接提交实验](mov-lea-direct-commit-2026-11-06.json) ·
[两核布局实验与硬件计数](mov-lea-layout-isolation-2026-11-06.json)
