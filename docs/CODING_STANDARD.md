# Ouroboros coding standard

Applies to `include/ouroboros/`, `tests/`, `examples/`, `qualification/`, and `tools/`. Legacy headers in `inc/` keep their existing camelCase method names so published callers keep compiling. New code does not copy that exception.

`./tools/build.sh format` runs clang-format and rejects `..` includes and `(void)` casts in the new tree. `tools/check_no_alloc.py` rejects heap, exception, and RTTI symbols in a freestanding instantiation.

## Language

- New public headers are C++20. The installed interface target still advertises C++17 so a translation unit that includes only `inc/` is not forced onto C++20.
- The core does not allocate, throw, or use RTTI. Do not add `std::vector`, `std::string`, `std::function`, or allocating `new` to a header that embedded code instantiates.
- No mandatory operating system, RTOS, or other Elysium-ecosystem library.
- Status-returning functions are `[[nodiscard]]`. Return the status. Do not discard it with `(void)` or by suppressing a warning.
- `k_device_owned` means the caller must not reuse the memory until a quiesced completion or recovery returns `k_ok`.

## Names and layout

| Element | Style | Example |
|---|---|---|
| Files and directories | `snake_case` | `spsc_queue.hpp` |
| Namespaces, types, functions | `snake_case` | `ouroboros::spsc_inline` |
| Members | `m_` prefix | `m_published` |
| Constants | `k_` prefix | `k_full` |
| Template parameters | PascalCase | `Element`, `Capacity` |

Allman braces, four-space indentation, 100-column limit, pointer and reference qualifiers bound to the type (`std::uint8_t* data`). Public headers carry Doxygen `@file`, `@brief`, `@param`, and `@return`. Comments explain ownership, ordering, or a progress limit. They do not restate the next statement.

## Architecture

- Depend on injected sync and cache policies. The queue does not mask interrupts, program DMA, or execute cache instructions itself.
- An `irq_mask` policy is a single-core critical section. Do not describe it as multicore synchronisation.
- Lock-free atomics do not make an algorithm lock-free. Document the actual progress of each variant.
- Ordinary FIFOs preserve unread data when full. Circular history is a separate type and may overwrite unpinned history.
- One SPSC writer reservation and one reader reservation. Cancellation of an external reservation must not recycle the memory.

## Git and release

Commit subjects use `feat(scope):`, `fix(scope):`, `docs(scope):`, `test(scope):`, `build(scope):`, `ci(scope):`, or `chore(scope):`. Do not add agent signatures.

`./tools/build.sh` and `./tools/release.sh` are the routine entry points. `./tools/release.sh package` writes a local archive and does not publish. A GitHub release requires `OUROBOROS_RELEASE_PUBLISH=1` on `./tools/release.sh trigger` after owner approval.

Resume notes for an interrupted session live in `docs/ENGINEERING_JOURNAL.md`.
