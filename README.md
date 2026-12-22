# kvirtio

`kvirtio` 是 k* 生态中的 virtio 通用核心库：提供设备状态机、feature
协商、split virtqueue 和 descriptor/avail/used ring 操作。它不包含任何
PCI、MMIO、GIC、IOAPIC、IRQ 或设备类型（net/block）逻辑。

当前版本 **0.1.0**，contract 为 `kvirtio-host-1`，只依赖 `ktypes`。

## 边界

库负责：

- 设备 reset / ACK / DRIVER / FEATURES_OK / DRIVER_OK 状态流程；
- 32/64-bit feature word 的协商；
- split virtqueue 的内存布局、descriptor 空闲链表；
- avail push、used pop、内存屏障、queue notify；
- 设备配置空间读取（8/16/32/64-bit，支持窄访问回退）。

热路径上的 descriptor alloc/free、avail push、used pop、notify 和 IRQ ack
以 `static inline` 形式放在公共头文件里，避免每个 packet 跨翻译单元调用；
状态机和 queue init/setup 仍在 KPM 实现对象中。

宿主负责：

- transport 实现：x86 legacy virtio-pci I/O BAR、AArch64 legacy virtio-mmio；
- 设备发现、queue 物理地址、IOMMU（当前没有）；
- 中断控制器和 IRQ handler；
- 线程、worker、锁和等待队列；
- descriptor 上的 buffer 所有权和 DMA 生命周期；
- net/block 等设备类型的请求格式。

当前 mykernel 的 transport 是 legacy-only 的；库的 API 使用 64-bit feature
word，为后续现代 virtio 留出接口，但不内置现代 transport。

## API 摘要

```c
struct kvirtio_transport_ops {
    void *ctx;
    uint64_t (*get_features)(void *ctx);
    void (*set_features)(void *ctx, uint64_t features);
    uint8_t (*get_status)(void *ctx);
    void (*set_status)(void *ctx, uint8_t status);
    bool (*setup_queue)(void *ctx, uint16_t queue, uint16_t size,
                        uint64_t pa, uint32_t align);
    void (*notify)(void *ctx, uint16_t queue);
    void (*ack_interrupt)(void *ctx);
    uint8_t (*read_config8)(void *ctx, uint32_t offset);
    uint16_t (*read_config16)(void *ctx, uint32_t offset);
    uint32_t (*read_config32)(void *ctx, uint32_t offset);
    uint64_t (*read_config64)(void *ctx, uint32_t offset);
};
```

设备流程：

```c
kvirtio_device_begin(&dev, &transport.ops, KVIRTIO_DEVICE_ID_NET);
features = kvirtio_device_features(&dev);
kvirtio_device_negotiate(&dev, wanted_features);
kvirtio_queue_setup(&queue, physical_address);
kvirtio_device_ready(&dev);
```

队列流程：

```c
static _Alignas(4096)
uint8_t memory[KVIRTIO_QUEUE_MEMORY_SIZE(256)];

kvirtio_queue_init(&queue, &dev, 0, memory, 256);
id = kvirtio_queue_alloc_desc(&queue);
queue.desc[id].addr = buffer_pa;
queue.desc[id].len = length;
queue.desc[id].flags = KVIRTIO_DESC_F_WRITE;
kvirtio_queue_push(&queue, (uint16_t)id);
```

`kvirtio_queue_setup()` 需要 queue 内存和物理地址都按
`KVIRTIO_QUEUE_ALIGN`（4096 字节）对齐。`memory` 必须至少为
`KVIRTIO_QUEUE_MEMORY_SIZE(size)` 字节；`size` 必须是非零 2 的幂。

宿主 transport 必须保证实际设备 queue 大小与传给 `kvirtio_queue_init()` 的
`size` 一致。legacy virtio-pci 的 queue size 是设备定义的只读寄存器，不能由
驱动改小；宿主应在分配 queue 内存前读取实际大小。`setup_queue` 可以拒绝不匹配
的大小。库本身不查询 queue size。

IRQ handler 由宿主实现：

```c
kvirtio_device_ack_interrupt(&device);
/* wake the host worker */
```

## 目录

```text
include/kvirtio.h       公共 API + 可选实现
kpm/kvirtio_impl.c      KPM package build source
kpackage.toml           k* 包清单
tests/test_kvirtio.c    宿主状态机、feature、queue、used ring 测试
tests/freestanding.c    -nostdinc 编译检查
Makefile                本地构建、测试和单头检查
```

## 本地测试

```sh
make test
make check-freestanding
```

`make test` 使用 fake transport 验证状态流程、feature 协商、配置读取回退、
descriptor 空闲链表、avail/used ring 和 notify。

## 约束

- 不分配内存，不创建线程，不加锁，不轮询设备；
- 不包含 libc 依赖；
- 队列内存、descriptor buffer 和 IRQ handler 全部由宿主管理；
- 所有 queue index 操作按 16 位回绕，descriptor 链表只由宿主解释；
- 不要在库内做设备类型相关的协议解析。
