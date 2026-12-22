# kvirtio agent notes

- `kvirtio` depends only on `ktypes`. Do not add `km`, `kt`, `kproc`, `ks`,
  `klwip`, `klwext4`, or any architecture-specific code.
- Keep `include/kvirtio.h` freestanding. The implementation is part of the
  single public header behind `KVIRTIO_IMPLEMENTATION`; it must not call libc.
- No allocation, locking, blocking, polling or worker threads. The host owns
  queue memory, buffers, IRQ routing and synchronization.
- The host provides transport ops. PCI I/O, MMIO, GIC/IOAPIC and device
  discovery stay in the host/transport layer, not here.
- Descriptor chains are interpreted by the host. `kvirtio_queue_free_chain()`
  only follows `KVIRTIO_DESC_F_NEXT` and returns descriptors to the free list.
- `kvirtio_queue_init()` requires 4096-aligned memory and a nonzero power-of-two
  queue size. The used ring must start at a 4096-byte boundary; do not change
  the layout macros without updating the tests.
- The host transport must match the queue size to the actual device. Legacy
  virtio-pci exposes a read-only, device-defined queue size, so a driver cannot
  silently shrink it; reject mismatches in `setup_queue` or query the size before
  allocating queue memory.
- Keep the seq-cst fences in push/pop; they are the only synchronization
  between the driver and the device.
- Hot path queue operations are static inline in the public header. Do not
  move them back out-of-line without measuring the per-packet call overhead.
- Add tests for every status, feature, queue-wrap or free-list change. Run
  `make check` before committing.
