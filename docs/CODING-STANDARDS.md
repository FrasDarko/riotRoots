# Native architecture and coding standards

These requirements apply to every first-party native module, including tests, across all phases. Write project content and Git history in English. Communicate directly with the user in Croatian. Record exceptions for exact identifiers in historical data, external APIs and immutable fixtures.

## Responsibilities and ownership

Use pragmatic object-oriented C++20. Put one cohesive responsibility behind each stateful interface. Constructors establish invariants. Expose operations the caller needs and keep mutable implementation details private. Use explicit dependencies, const-correct borrowing and composition. Use inheritance when a derived value genuinely substitutes for its base. Introduce an interface, pattern or abstraction only for a concrete requirement. Apply SOLID, DRY, KISS and YAGNI when they simplify actual code.

Prefer value ownership and RAII. Use a unique pointer for exclusive dynamic ownership. Shared ownership requires multiple genuine owners. Document the lifetime of every non-obvious borrowed handle, pointer, span or view, as well as synchronization requirements. Choose contiguous storage and batched processing for measured or algorithmically justified work. Mathematical functions, projections and deterministic seed transforms can remain pure free functions. Keep authoritative generation in the shared core, independent of SDL, UI and application time.

## Names and layout

Use descriptive lowerCamelCase for functions, parameters, variables, members, constants and first-party C++ filenames. Use UpperCamelCase for classes, structs, enums, enumerators, concepts and type aliases. Namespaces use lowercase or lowerCamelCase. Preserve contractual names at the boundary. Use standard mathematical coordinates where the formula makes their meaning clear. Avoid Hungarian notation and cryptic abbreviations. State physical units in the name, type or contract.

Use four spaces, explicit control-flow braces, one statement per line and whitespace between logical stages. Aim for 110 columns. Break expressions and argument lists at meaningful boundaries. Apply the project's clang-format and EditorConfig. VS Code uses the workspace C++ formatter, four-space indentation and a 110-column ruler. The optional CMake check-style target applies the checked-in clang-tidy naming and braces policy when the analyzer is available.

## Documentation and phase review

Each important header documents its module, types, public operations, nontrivial fields and aliases using Doxygen. Use @brief, @details, @param, @return, @note, @warning, @pre, @post and @see where applicable. Describe units, coordinate axes, admissible ranges, tolerances, compatibility and determinism. State ownership, side effects, thread safety and failures where callers depend on them.

Place English explanations beside nontrivial implementation stages. Describe how the math works, why a tolerance or decision exists, when cached data changes and what happens at boundaries. Document resource and synchronization behavior at the operation which enforces it. Update comments and contracts with behavior. Stale documentation is a defect. Undocumented complex algorithms are incomplete.

Review all affected responsibilities, encapsulation, composition, lifetimes, naming, formatting, documentation and complexity before closing each phase. Inspect the actual diff and run Linux Debug, Release, regressions, formatting, warnings and appropriate sanitizers. Keep accepted snapshots fixed. Record compatibility exceptions, deferred work and verification scope. Keep substantial retrospective work in its own commit. The first retrospective inventory is in the [code quality review](history/CODE-QUALITY-REVIEW.md).

## Performance-sensitive implementation and phase review

Identify hot paths, data sizes, update frequencies and ownership before choosing an algorithm. Avoid unnecessary computation, copying, allocation, texture decoding, transfers, resource recreation and synchronization. Preserve approved results and readability. Use contiguous structures, cache-friendly iteration, reusable buffers, batching, visibility culling, depth ordering, instancing and texture reuse where their workload warrants them. A tree can own compact arrays of leaves, branches, poses and draw data. Introducing individually allocated polymorphic leaves, mandatory ECS, custom pools, arenas or fragmented jobs requires evidence.

Document each cache's dependencies, lifetime, invalidation, memory ceiling and behavior under pressure. Record how static, occasional and per-frame updates differ. Retain spatial indices and static lighting while their inputs match. Spatially bound light and shadow work. Camera/zoom/resize, lighting and selection must leave authoritative generation untouched. Preserve concurrency correctness with immutable job inputs, bounded work and an explicit publication check. Keep interaction responsive while measured expensive jobs run. For static CPU lighting explain its measured cost and reuse.

Benchmark the normal entry point and representative scene sizes. Record CPU generation and preparation, visible objects, draw calls, uploads, allocations, CPU/GPU memory and complete edit/frame latencies when relevant. Label estimates and profiling fences. Separate CPU submission from completed GPU work, presentation and scanout. Report median, p95, p99 with sufficient samples, and maximum. Retain scenarios and compare across phases with equivalent boundaries. Average FPS alone cannot establish responsiveness. Investigate significant regressions before acceptance and update evidence when functionality changes the cost.

Every phase reviews existing first-party paths touched by its dependencies. Record fixes, remaining bottlenecks and the measurements needed to evaluate them. Apply naming, formatting, Doxygen, algorithm commentary and regression gates to optimized paths as well.

Verify changes to draw ordering and spatial rejection against source-order pixels on the same hardware and shader pipeline. Include clipped structures, transparent overlaps, holes, plane order and lighting. Record CPU preparation once per changed mesh, full and partial visibility, draw counts, submitted vertices and completion boundaries. Preserve a reproducible source-order verification path when evaluating disposable render layouts.

Keep the native workspace's controls and their help in the same implementation. Review disabled reasons, keyboard focus, individual options, loss of focus and popup hit testing when changing a control. Document DPI in both logical and drawable units. Separate transient UI state from serialized edits. Verify pure UI activity using the scene repaint counter, then inspect warm idle and first-use material behavior separately.
