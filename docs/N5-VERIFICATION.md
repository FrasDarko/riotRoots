# N5 · Functional industrial architecture

## 1–3. Reference revision and architectural recovery

Kovnica main ends at `11a1acfaef16ef4816ae8a87f8e79a50e2df77b1`, the revision locked in MIGRATION. The baseline is space 3.2, structure 4.2 and architectural generator `industrija-1.3` (Phase 4.6.1). Earlier industrial generators produced a separate facade per annotation. The historic before/after gallery shows why the distinction matters. The improved hall retains multiple playable galleries behind a single envelope. A nested workshop borrows its parent's frame, neighboring workshops and stores hang one dividing boundary and a partially overlapping pair gets two recorded conflicts. Atrium wings frame a real sky opening. The bed or confirmed deck determines whether the proposed roof can exist.

| Reference source | Recovered responsibility |
| --- | --- |
| `izvor/organic-level.js`, `spatial-design.js`, `spatial-volumes.js` | Metric region fitting, intent inheritance, layer, confirmed bearings, empty-space constraints |
| `eksperiment/interaktivno/cjeline.js` | Primary island membership, build status, anchors and deterministic seeds |
| `eksperiment/organika/organization.js` | Same-plane containment, shared volumes, functional candidate ranking, partitions and sightlines |
| `eksperiment/organika/buildings.js` | Local receiving decks, load-tested roof sections, window profile and seat, field corrections |
| `building-paint.js`, `hall.js`, `hall-materials.js`, `asset-library.js` | Depth projection and order, painterly material registration, reveals and transmission |
| `provjere/prostori-4-6-1.cjs`, `organizacija-4-6-1.cjs` | Ten original documents, decisions and visual regression scenarios |

The immutable gallery and R01–R08 were inspected alongside source. Only primary organic structure has the user's final 10/10 approval. Architectural composition and material art remain subject to review.

## Reproducing the comparison

Run `node tools/architecture-reference.cjs /tmp/n5-reference` with Node 24 beside the locked Kovnica checkout. The oracle reads committed Git objects, substitutes only the final unused contour-flattening output, and records actual roof, floor, bearing IDs, outlines, rim samples, field ownership, purpose, target, mount, dividers and decision multiplicity. Primary contour fingerprints are verified separately by the original organic tests. Native builds and runtime do not need Node or the legacy repository. The committed JSON contains ten original shapes at three seeds, 24 deterministic irregular neighboring layouts and five additional use/depth/constraint cases. The reference timing reported by the original 4.6.1 measurements was 267.2 ms median and 347.4 ms p95 for its twelve Release runs; the browser pipeline and workload differ from native measurements.

