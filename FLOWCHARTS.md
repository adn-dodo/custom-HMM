# Allocator flowcharts

These diagrams describe the simplified source. They omit low-level metadata assignments but retain the important decisions, failure paths and optional checks. Public operations acquire the allocator mutex once and invoke unlocked internal functions; normal exits release the mutex. A fatal protection diagnostic terminates the process rather than returning from the operation. `NULL` free is a no-op before locking. See the [README](README.md#architecture) for internal preconditions.

## Allocation (`allocUnlocked`)

```mermaid
flowchart TD
    A([Request]) --> B["requiredPayloadSize: guard, alignment, minimum"]
    B --> C{Nonzero representable size?}
    C -- No --> N([Return NULL])
    C -- Yes --> D[Find First Fit]
    D --> E{Found?}
    E -- No --> F[Grow heap or extend free tail]
    F --> G{Succeeded?}
    G -- No --> N
    G -- Yes --> H[Validate and unlink selected free block]
    E -- Yes --> H
    H --> I{Valid split remainder?}
    I -- Yes --> J[Split, register and insert remainder]
    I -- No --> K[Mark allocated in bitmap and header]
    J --> K
    K --> L[Write optional allocation guard]
    L --> M([Return payload])

    %% Semantic color palette
    classDef entry fill:#DBEAFE,stroke:#2563EB,color:#1E3A8A,stroke-width:2px;
    classDef decision fill:#FEF3C7,stroke:#D97706,color:#78350F,stroke-width:2px;
    classDef operation fill:#EDE9FE,stroke:#7C3AED,color:#4C1D95,stroke-width:2px;
    classDef heap fill:#CCFBF1,stroke:#0F766E,color:#134E4A,stroke-width:2px;
    classDef protection fill:#FCE7F3,stroke:#DB2777,color:#831843,stroke-width:2px;
    classDef recovery fill:#FFEDD5,stroke:#EA580C,color:#7C2D12,stroke-width:2px;
    classDef success fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:2px;
    classDef failure fill:#FEE2E2,stroke:#DC2626,color:#7F1D1D,stroke-width:2px;

    class A entry;
    class C,E,G,I decision;
    class D,J operation;
    class F heap;
    class B,H,K,L protection;
    class M success;
    class N failure;
```

Higher alignment follows the conservative aligned search, optionally splitting a leading free prefix before the same finalization path. Invalid list/index checks may abort rather than return null.

## Deallocation (`freeUnlocked`)

```mermaid
flowchart TD
    A([Free pointer]) --> B{NULL?}
    B -- Yes --> Z([Return])
    B -- No --> C[Validate indexed pointer, allocated state and optional guard]
    C --> D{Valid?}
    D -- No --> X([Diagnostic and abort])
    D -- Yes --> E[Mark free in bitmap and header]
    E --> F{Next physical block free?}
    F -- Yes --> G[Validate and unlink next, merge and unregister it]
    F -- No --> H{Previous physical block free?}
    G --> H
    H -- Yes --> I[Validate and unlink previous, merge and unregister absorbed block]
    H -- No --> J[Insert resulting free block, optionally poison]
    I --> J
    J --> K[Consider trimming]
    K --> Z

    %% Semantic color palette
    classDef entry fill:#DBEAFE,stroke:#2563EB,color:#1E3A8A,stroke-width:2px;
    classDef decision fill:#FEF3C7,stroke:#D97706,color:#78350F,stroke-width:2px;
    classDef operation fill:#EDE9FE,stroke:#7C3AED,color:#4C1D95,stroke-width:2px;
    classDef heap fill:#CCFBF1,stroke:#0F766E,color:#134E4A,stroke-width:2px;
    classDef protection fill:#FCE7F3,stroke:#DB2777,color:#831843,stroke-width:2px;
    classDef recovery fill:#FFEDD5,stroke:#EA580C,color:#7C2D12,stroke-width:2px;
    classDef success fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:2px;
    classDef failure fill:#FEE2E2,stroke:#DC2626,color:#7F1D1D,stroke-width:2px;

    class A entry;
    class B,D,F,H decision;
    class K heap;
    class C,E,G,I,J protection;
    class Z success;
    class X failure;
```

A double free is not a successful no-op; if detected, it aborts. Free-list and poison validation can also terminate the operation. The public `HmmFree` preserves `errno` on normal return.

## Reallocation (`reallocUnlocked`)

```mermaid
flowchart TD
    A([Resize]) --> B{Pointer NULL?}
    B -- Yes --> C([Allocate requested size])
    B -- No --> D{Size zero?}
    D -- Yes --> E([Free and return NULL])
    D -- No --> F[Validate live block and guard]
    F --> G{Valid?}
    G -- No --> X([Diagnostic and abort])
    G -- Yes --> H{Request fits existing user capacity?}
    H -- Yes --> I{Can split a valid remainder?}
    I -- No --> J[Rewrite guard]
    I -- Yes --> K[Absorb free successor if present, split, rewrite guard, trim]
    J --> L([Return original pointer])
    K --> L
    H -- No --> M{Can expand into free successor or trailing break?}
    M -- Yes --> N[Expand, split remainder if possible, rewrite guard]
    N --> L
    M -- No --> O[Allocate new block]
    O --> P{Succeeded?}
    P -- No --> Q([Return NULL; original remains live])
    P -- Yes --> R[Copy retained data, free original]
    R --> S([Return new pointer])

    %% Semantic color palette
    classDef entry fill:#DBEAFE,stroke:#2563EB,color:#1E3A8A,stroke-width:2px;
    classDef decision fill:#FEF3C7,stroke:#D97706,color:#78350F,stroke-width:2px;
    classDef operation fill:#EDE9FE,stroke:#7C3AED,color:#4C1D95,stroke-width:2px;
    classDef heap fill:#CCFBF1,stroke:#0F766E,color:#134E4A,stroke-width:2px;
    classDef protection fill:#FCE7F3,stroke:#DB2777,color:#831843,stroke-width:2px;
    classDef recovery fill:#FFEDD5,stroke:#EA580C,color:#7C2D12,stroke-width:2px;
    classDef success fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:2px;
    classDef failure fill:#FEE2E2,stroke:#DC2626,color:#7F1D1D,stroke-width:2px;

    class A entry;
    class B,D,G,H,I,M,P decision;
    class O,R operation;
    class F,J,K,N protection;
    class C,L,S success;
    class E,X,Q failure;
```

The libc adapter handles glibc-oriented zero-size and error semantics before calling these operations. `callocUnlocked` checks multiplication overflow, allocates the product and initializes exactly that requested byte count to zero.

## Heap trimming (`trimHeap`)

```mermaid
flowchart TD
    A([Trim]) --> B[Validate tail]
    B --> C{Free tail exists?}
    C -- No --> Z([Return])
    C -- Yes --> D[Check optional poison and real break]
    D --> E{Real break matches?}
    E -- No --> Z
    E -- Yes --> F{Only block is free?}
    F -- Yes --> G[Validate full release size and unlink tail]
    G --> H{Negative sbrk succeeds?}
    H -- No --> I[Restore free-list entry]
    I --> Z
    H -- Yes --> J{Release bitmap succeeds?}
    J -- No --> X([Diagnostic and abort])
    J -- Yes --> K[Clear heap state]
    K --> Z
    F -- No --> L[Calculate whole chunks; retain valid remainder if needed]
    L --> M{Release at least 8192 B and representable?}
    M -- No --> Z
    M -- Yes --> N[If removing full tail, unlink and unregister it]
    N --> O{Negative sbrk succeeds?}
    O -- No --> P[Restore removed entry and free-list links if needed]
    P --> Z
    O -- Yes --> Q[Update surviving tail size or tail pointer and tracked break]
    Q --> Z

    %% Semantic color palette
    classDef entry fill:#DBEAFE,stroke:#2563EB,color:#1E3A8A,stroke-width:2px;
    classDef decision fill:#FEF3C7,stroke:#D97706,color:#78350F,stroke-width:2px;
    classDef operation fill:#EDE9FE,stroke:#7C3AED,color:#4C1D95,stroke-width:2px;
    classDef heap fill:#CCFBF1,stroke:#0F766E,color:#134E4A,stroke-width:2px;
    classDef protection fill:#FCE7F3,stroke:#DB2777,color:#831843,stroke-width:2px;
    classDef recovery fill:#FFEDD5,stroke:#EA580C,color:#7C2D12,stroke-width:2px;
    classDef success fill:#DCFCE7,stroke:#16A34A,color:#166534,stroke-width:2px;
    classDef failure fill:#FEE2E2,stroke:#DC2626,color:#7F1D1D,stroke-width:2px;

    class A entry;
    class C,E,F,H,J,M,O decision;
    class L,N operation;
    class K,Q heap;
    class B,D,G protection;
    class I,P recovery;
    class Z success;
    class X failure;
```

Full arena release includes initial alignment padding and bypasses the partial-release threshold. The full-release size must fit the signed `sbrk` argument; if not, trimming returns without releasing it. Growth and trimming validate metadata before trusting it; failure to grow leaves existing allocations live.
