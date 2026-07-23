# VMAtrix

VMAtrix is a Linux kernel project focused on understanding how processes use memory under the hood. It explores memory behavior at a low level, including copy-on-write handling, virtual address-space layout, and the way processes trigger memory-related operations like mmap, munmap, mprotect, and brk.

The project is built around kernel-side instrumentation and custom syscall support, giving it a more direct view into memory management than typical user-space tools. That makes it useful for debugging, memory analysis, and getting a better sense of how the kernel tracks and updates process memory state.

## What it includes

- COW analysis for shared and duplicated memory pages
- Address-space profiling for VMAs, resident pages, and stack/heap layout
- Per-task accounting for key memory operations
- Kernel-level hooks and syscall integration for observability

## Tech stack

- C
- Linux kernel internals
- System call development
- Procfs-based reporting

## Why it matters

This project sits at the intersection of systems programming and kernel debugging. It’s a practical way to dig into Linux memory management and build a stronger understanding of how the operating system handles process memory in real time.
