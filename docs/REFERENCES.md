# References and how they inform the implementation

The design uses general software-engineering principles alongside Linux and GNU libc technical contracts. These references are not a claim that the allocator implements a design taken directly from a book. Historical benchmark results and local tests are the evidence for project-specific choices.

## Software design

1. Robert C. Martin, *Clean Code: A Handbook of Agile Software Craftsmanship*, Prentice Hall, 2008. [Book contents](https://www.oreilly.com/library/view/clean-code-a/9780136083238/toc.xhtml); [Chapter 12: Emergence](https://www.oreilly.com/library/view/clean-code-a/9780136083238/chapter12.xhtml). Chapters 2 (meaningful names), 3 (functions), and 12 (simple design) guide naming, focused functions, avoiding duplication, and retaining test coverage. Examples here are `requiredPayloadSize`, `canSplitBlock`, `finishAllocation` and `roundHeapGrowth`. The aim is clarity, not a fixed line-count target. C allocation APIs require error returns; language-specific advice is adapted rather than applied mechanically.
2. Eric Freeman and Elisabeth Robson, *Head First Design Patterns*, 2nd ed., O'Reilly Media, 2020. [Chapter 1: Introduction to Design Patterns](https://www.oreilly.com/library/view/head-first-design/9781492077992/ch01.html). Separating changing policies from stable behavior informs the separation of the libc adapter, heap backend, validation and optional diagnostics. No claim is made that a formal GoF pattern was implemented. There is no runtime Strategy abstraction because policy switching is not required.

The accessible book chapter listings and explanatory material informed this review; it was not an exhaustive page-by-page review of either book.

## Allocator design and systems interfaces

3. Doug Lea, [*A Memory Allocator*](https://www.cs.princeton.edu/courses/archive/fall19/cos217/asgts/06heapmgr/LeaMalloc.html). Background on allocator design goals, boundary metadata, coalescing and performance/space trade-offs. HMM uses its own compact header, explicit previous physical pointer and First Fit list rather than reproducing dlmalloc.
4. GNU C Library, [Replacing `malloc`](https://sourceware.org/glibc/manual/2.43/html_node/Replacing-malloc.html). Establishes replacement interface requirements and the importance of `free` preserving `errno`. Guides `heapWrappers.c`, symbol interposition and libc verification. Versioned documentation is a technical reference; the tested host's actual libc version should be recorded in the qualification log.
5. Linux man-pages, [`malloc(3)`](https://man7.org/linux/man-pages/man3/malloc.3.html). Allocation, zero-size cases, overflow, alignment, realloc failure and libc-specific behavior. Used for wrapper semantics and failure checks.
6. Linux man-pages, [`brk(2)` / `sbrk()`](https://man7.org/linux/man-pages/man2/brk.2.html). Defines break growth, shrinkage, failure sentinel and legacy status. Used by `heap.c`; real `sbrk` is a project constraint rather than a recommendation for general application development.
7. Linux man-pages, [`mmap(2)` / `munmap()`](https://man7.org/linux/man-pages/man2/mmap.2.html). Guides the independent anonymous bitmap mapping and its lifetime in `blockIndex.c`.
8. POSIX, [`pthread_mutex_lock(3p)`](https://man7.org/linux/man-pages/man3/pthread_mutex_lock.3p.html). Mutex acquisition, release and error handling; basis of the public locking boundary in `allocatorApi.c`.
9. Linux man-pages, [`fork(2)`](https://man7.org/linux/man-pages/man2/fork.2.html). Multithreaded child restrictions and inherited synchronization state; informs the documented fork limitation.
10. Linux man-pages, [`ld.so(8)`](https://man7.org/linux/man-pages/man8/ld.so.8.html). ELF preloading behavior and restrictions; basis of command-scoped `LD_PRELOAD` tests.

## Project evidence

- [Testing guide](TESTING.md): objectives, scenarios, expected behavior, reproduction and scope of coverage.
- [Benchmark index](https://github.com/adn-dodo/custom-HMM/blob/hmm-v2-full-validation/benchmarks/README.md): measured metadata reduction, strategy selection, realloc, debug-poison optimization and native-libc comparisons.
- [Design decisions](DESIGN_DECISIONS.md): links each major choice to requirements, reasoning, experiments and limitations.

The 4096-byte growth unit, 8192-byte trimming threshold and global mutex are engineering choices, not constants prescribed by the books or proved globally optimal by the measurements.
