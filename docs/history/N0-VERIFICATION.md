# N0 verification · November 27, 2026

This is the historical report for commit `c669a99`. N1 replaced the temporary Linux tool environment and changed the Windows verification policy. Use the [current build instructions](../../foundry/GUIDE.md) for development.

| Check | Observed in N0 |
|---|---|
| Host | Ubuntu 22.04.2 LTS, Linux x86_64, CMake and CTest 3.22.1, GCC/G++ 11.4.0, Git 2.34.1. |
| Initial tools | CMake, G++, Make, Git, objdump and file were available. Ninja, x64 MinGW-w64 C++ and Wine were absent. Standard include directories and installed packages did not contain SDL3, Dear ImGui or Box2D 3.x development files. |
| Provisioning | Ubuntu Jammy packages supplied Ninja 1.10.1, MinGW-w64 GCC 10-posix (20220113), target headers, binutils and Wine64 6.0.3. Tools were extracted locally under a temporary directory. System packages were untouched. |
| Linux Debug | Ninja linked the shared-code static archive and two ELF x86-64 executables. CTest 2/2. Direct launches printed `foundry 0.1.0 (N0)` and `riot-roots 0.1.0 (N0)`. |
| Windows cross-build | Both artifacts were PE32+ Windows CUI x86-64. objdump reported KERNEL32.dll and msvcrt.dll imports. |
| Windows execution | Direct Wine64 launches printed the expected versions. Emulator-backed CTest 2/2. Physical Windows execution and GPU drivers were unverified. |

Four independent reference runs passed on the original Foundry revision `11a1acf` using VS Code's embedded Node 24.22.1. The system Node was 12.22.9.

| Original script | Evidence |
|---|---|
| `izvor/check.cjs` | Delivered HTML and headless modules, legacy imports, metric collision data, camera and texture invariance, playtest, space analysis, historic architecture, nine building cases and reconstruction. |
| `provjere/organika-4-2.cjs` | 91 scale/seed configurations plus edge cases. All 27 approved hashes, roots, clearances, positive-area joins, rings, repeated results and an isolated distant assembly. |
| `provjere/integracija-4-6.cjs` | Both depth layers, socket transforms, reservations, local regeneration and preservation of old locked overrides. |
| `provjere/organizacija-4-6-1.cjs` | Ten room configurations × three seeds, additional variants, JSON round trips, mounts, traversability and matching physics against industry 1.2. |

The separate pinned export tool also passed A–I at seeds 7, 37 and 144. Example Z returned exit code 2. The legacy main branch retained 27 commits and its pre-existing untracked archives and working views. N0 verified the console entry points and build chain. Historic browser screenshots and timing records came from the original project. [Reference procedure](MIGRATION.md)
