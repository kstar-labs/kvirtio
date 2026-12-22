# kvirtio agent notes

- `kvirtio` depends on `ktypes` and `kd` (for the legacy bus). Do not add `km`,
  `kt`, `kproc`, `ks`, `kb`, `klwip`, `klwext4` or host-private headers.
- Keep `include/kvirtio.h` freestanding. The implementation is part of the
  single public header behind `KVIRTIO_IMPLEMENTATION`; it must not call libc.
- Protocol/queue code must not allocate, lock, block, poll or create workers.
  Bus code may call `kd_bus`/`kd_irq` but must not access host-private APIs.
- The host supplies `kvirtio_host_ops`: an IRQ factory and AArch64 MMIO slot
  enumeration. x86 legacy PCI config/IO access is part of the kvirtio bus.
- `kvirtio` providers must register `kd_device` objects with `kd_bus`, set
  `dev->irq`, and expose the associated `kvirtio_device` through `bus_data`.
- Drivers must not encode x86 vectors or AArch64 SPIs. Acquire the IRQ through
  `kd_device.irq` and use `kd_irq_request`.
- Descriptor chains are interpreted by the host. `kvirtio_queue_free_chain()`
  only follows `KVIRTIO_DESC_F_NEXT` and returns descriptors to the free list.
- `kvirtio_queue_init()` requires 4096-aligned memory and a nonzero power-of-two
  queue size. Do not change the layout macros without updating the tests.
- The host transport must match the queue size to the actual device. Legacy
  virtio-pci exposes a read-only, device-defined queue size; `setup_queue` rejects
  mismatches.
- Keep the seq-cst fences in push/pop; they are the only synchronization
  between the driver and the device.
- Hot path queue operations are static inline in the public header. Do not
  move them back out-of-line without measuring the per-packet call overhead.
- Add tests for every status, feature, queue-wrap or free-list change. Run
  `make check` before committing.
