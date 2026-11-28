# Native project instructions

## Permanent project rules

- Communicate with the user in Croatian. Write all project content in English. This applies to code, namespaces, identifiers, filenames, directory names, comments, documentation, ADRs, roadmaps, agent and build instructions, configuration, tests, diagnostics, logs, UI, tooltips, help, metadata, reports and Git commits.
- Preserve immutable legacy paths, asset references, serialized data, exact Unicode fixtures and historical commits where interoperability requires the original spelling. Explain those exceptions in English. Never modify the JavaScript Foundry repository during native migration.
- The active priority is Foundry. Keep the existing game executable minimal until the existing engine source can be reviewed. Share implementations wherever functionality overlaps: geometry, industrial architecture, natural terrain, floating islands, vegetation, world data, materials, rendering, lighting, animation and physics.
- Defer engine, animation and physics integration to engine review. The game has multiple independently progressing time systems. Make no assumptions about clocks, rates, direction, synchronization, fixed steps, seasons or day/night. Only use technical monotonic time for editor work. Static generation depends exclusively on input, algorithm version and seed.
- Preserve metric units, resolution independence, high-resolution source art, physical registration, declarative JSON, stable IDs, local regeneration and explicit version upgrades. Expose unresolved local edits. Vegetation is an independent procedural system. The gameplay runtime owns seasonal state.
- Preserve canon, the protected 10/10 organic structure and all 27 approved results. Materials, backgrounds and architectural art await separate approval. Construction requires a valid support chain. Active hovering requires a canonically justified blue energy system.
- Prioritize an intuitive Foundry: a large canvas, gameplay-first routes, automatic generation and optional local changes. Every control and each selectable option needs accurate contextual help accessible by pointer and keyboard. Explain unavailable actions. Update help whenever behavior changes. The Why? inspector must cite actual procedural decisions and owners.
- Use one CMake project and the shared core. C++20, CMake, Ninja and Linux are the active baseline. Use targeted Linux Debug tests during development, check formatting and run full Linux Debug and Release regressions at integration checkpoints. Maintain the Windows x64 configuration and [pending checks](docs/WINDOWS-VERIFICATION.md). Run Windows builds, Wine or Windows tests **only upon explicit request**.
- Pin dependencies, record their licenses and keep third-party binaries, local SDKs and build products outside Git. Obtain approval before changing system packages. Stop at the requested phase.

- Keep authored v3 JSON and editor history independent of derived geometry. Preserve unimplemented source fields on their original owners. Gate document or island changes with the saved-level and integrated oracle tests.

## Lean development workflow

Keep instructions, reports and the root STATUS.md concise. Update STATUS.md at handover with the current checkpoint, verification evidence, next decision and how to reproduce it. Inspect modules and dependencies relevant to the change. Reuse existing scripts, tests and gallery tools. Start visual work with four to six representative examples and investigate another algorithm only when the leading approach proves insufficient.

## Coding standards

- Readability, indentation and maintainability are acceptance criteria for humans and future agents. Use four spaces, explicit braces, one statement per line and a target of 110 columns. Apply the checked-in clang-format style to first-party C++ headers and sources. Keep generated fixtures, third-party and immutable reference sources out of formatting.
- Use descriptive English lowerCamelCase for functions, methods, parameters, variables, members and constants. Use UpperCamelCase for types, aliases, concepts, enumerations and enumerators. Namespaces are lowercase or lowerCamelCase. Avoid Hungarian notation. Preserve external API, language and serialized spellings. Units belong in types or names such as WorldPoint, PixelPoint and rotationRad.
- Document header modules and public contracts with Doxygen. Use @brief, @details, @param, @return, @note, @warning, @pre, @post and @see as applicable. Explain units, coordinate frame, assumptions, ownership, invariants and side effects so callers need not inspect the implementation.
- In implementation files explain the stages of complex algorithms, mathematical decisions, tolerances, optimizations and edge cases where they occur. Update comments with behavior. Review naming, indentation, header coverage and readability before closing a phase. Undocumented complex algorithms are incomplete. Use clang-format and EditorConfig for layout and the clang-tidy naming/braces policy for static analysis.
- Prefer small, coherent public interfaces, const-correct inputs, explicit ownership and RAII. Return owned results or clearly document borrowed spans and views. Keep algorithms testable without a window, renderer, controller or game clock. Separate authoritative geometry, camera and display data.
- Document assumptions, units, edge cases, input and output contracts, numerical tolerances, invariants, ownership and determinism. Explain non-obvious decisions. Use whitespace to separate logical sections. Keep coherent algorithms together without arbitrary function-length limits.
- Use a class where it expresses an actual responsibility. Avoid speculative modules, inheritance hierarchies, universal solvers/frameworks, unnecessary templates or macros, duplicate systems and obsolete code. History belongs in Git.
- Enable first-party compiler warnings privately on our targets. Investigate findings. Review the final diff for clarity and run the formatting target in the [build instructions](README.md). Keep unrelated reformatting out of functional changes.

## Architectural and review obligations

Follow the [permanent coding standards](docs/CODING-STANDARDS.md) across all first-party code, including previously accepted modules. Use pragmatic object-oriented C++20, explicit dependencies, compositional resource owners and small public contracts for stateful systems. Use pure functions for stateless math and seeds. Keep common functionality authoritative in the shared core. Prefer value semantics and document ownership, thread safety and invariants. Use lowerCamelCase first-party C++ filenames where practical. Never alter generated files, third-party sources or immutable reference data during a retrospective. Record compatibility exceptions.

Before closing each phase, review architecture, encapsulation, ownership, naming, indentation, Doxygen, implementation commentary, readability, complexity and functional evidence. Update comments alongside code and record deferred defects. Use a separate English commit for substantial retrospective improvements.

## Production graphics and editor UI

SDL3 GPU is the shared production graphics foundation. Linux Vulkan is the verified backend. Keep OpenGL confined to the development benchmark. Foundry uses the pinned Dear ImGui SDL3 and SDL_Renderer3 backends with the shared scene compositor. Preserve UI-only canvas reuse, keyboard-accessible help and per-option descriptions. Verify changes to draw ordering or culling with source-order pixel comparisons on the same device.

## Permanent performance requirements

- Treat performance, responsiveness, scalability and resource use as design constraints in each phase. Preserve correctness, approved geometry and visual quality, and readable implementation. Investigate regressions with representative data and correct repeated work at its source.
- Use the CPU for authoring, procedural generation, world and spatial management, structural validation, gameplay, physics, visibility and render-data preparation. Use the GPU for real-time per-pixel materials, normal/height sampling, lights, shadows, alpha composition, post-processing, emission and large sprite batches. Evaluate GPU skeletal deformation and vegetation instancing when applicable. Cache and measure any infrequently computed CPU light or ambient field. The production frame path performs no synchronous GPU readback.
- Track actual dependencies. Reuse geometry, UVs, textures, spatial indices, static lighting and procedural results. Scope local invalidation to affected assemblies. Cache contracts identify the owner, invalidation triggers and memory limits. Separate static, occasional and continuously changing data. Restrict light, shadow and geometry work using visibility and spatial influence.
- Prefer contiguous batches, predictable RAII ownership, reused allocations and small interfaces. Choose batching, instancing, texture arrays or atlases, mipmaps and buffer updates according to workload, filtering and registration. Minimize state switches, transfers, synchronization and invisible work. Measure before introducing pools, arenas, an ECS or job infrastructure. Move demonstrated stalls off the interaction thread, keep jobs coarse and prevent stale publication.
- Measure representative scenes, frame-time distributions and committed edit latency. Separate CPU submission, GPU completion and physical presentation. Record median, p95, p99 with enough samples, maximum, visible work, draw calls, uploads, allocation and CPU/GPU memory metrics where applicable. Preserve reproducible benchmarks and update them with material changes to performance. Provisional objectives are 60 FPS on the eventual minimum hardware and 120 FPS where feasible, responsive navigation, stable pacing, minimal edit latency and zero redundant generation or uploads. Minimum hardware remains to be defined.

## Modularity and feature parity

- Check real editor workflows and individual option help against the current reference, in addition to generator oracles. Record intentional replacements, unresolved differences and their evidence.
- Trace ownership, dependencies and existing callers before extracting code. Consolidate demonstrated duplication at the narrowest shared boundary. Keep domain-specific procedural rules and their tests with the domain.
- Separate pure geometry operations from support validation, state publication, caches and presentation. Do not generalize for hypothetical callers or create empty subsystems.
- Recheck existing industrial and geological fingerprints, interactive entry points and cache costs after consolidation.

## Natural terrain art direction

The user rejected the appearance of N7A–D and the Wind-carved revision. Preserve them as comparisons. Use actual N01–N04 contours for artistic development, keep authored walking geometry exact and pause composition studies for visual review before full integration or materials. RIOT Engine is the shared engine, Foundry its authoring tool and RIOT ROOTS the game. [Reference atlas and measurements](docs/G1-REFERENCE-GEOMETRY.md)
