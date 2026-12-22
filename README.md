# kvirtio

`kvirtio` 是 k* 生态中的 virtio 设备/队列库：提供设备状态机、feature 协商、
split virtqueue、descriptor/avail/used ring，以及一个基于 `kd` 的 legacy
virtio bus。它不包含 net/block 请求格式，也不实现 lwIP、块层或文件系统。

当前版本 **0.2.0**，contract 为 `kvirtio-host-2`，依赖 `ktypes` 和 `kd`。

## 分层

```text
virtio-net / virtio-blk driver packages
            |
        kvirtio  (protocol + legacy bus)
            |
           kd    (device/driver/bus + runtime)
```

`kvirtio` 的协议/queue 部分仍是纯实现；新增的 bus 部分用 `kd` 的
`kd_bus`、`kd_device`、`kd_irq` 把 legacy virtio 设备注册给驱动包。

## 库负责

- 设备 reset / ACK / DRIVER / FEATURES_OK / DRIVER_OK 状态流程；
- 32/64-bit feature word 协商；
- split virtqueue 的内存布局、descriptor 空闲链表；
- avail push、used pop、内存屏障、queue notify；
- 设备配置空间读取（8/16/32/64-bit，支持窄访问回退）；
- 扫描 x86 legacy virtio-pci（PCI config + I/O BAR）或 AArch64
  virtio-mmio（宿主提供已映射的 slot），创建 `kd_device` 并绑定 `kd_driver`。

## 宿主负责

- `kd_host_ops`：内存、时间、DMA、event/mutex、worker、class 注册；
- `kvirtio_host_ops`：平台 IRQ 工厂；AArch64 还需要提供 virtio-mmio slot
  枚举/映射；x86 的 legacy PCI config/I/O 在 `kvirtio` 内实现；
- 中断控制器、IRQ handler 和 EOI；
- queue 内存、descriptor buffer 和 DMA 生命周期（驱动通过 `kd` 完成）；
- net/block 请求格式。

当前 bus 是 legacy-only：x86 使用 legacy PCI config/IO BAR，AArch64 使用
virtio-mmio v1。现代 virtio（modern PCI、MMIO v2、VIRTIO_F_VERSION_1 queue
布局）还没有接入。

## API 摘要

协议/队列 API：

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

bus API：

```c
struct kvirtio_host_ops {
    void *ctx;
    bool (*mmio_probe)(void *ctx, uint32_t index, uintptr_t *va,
                       uint32_t *irq);
    struct kd_irq *(*irq_create)(void *ctx, uint32_t device_id,
                                 uint32_t irq);
};

bool kvirtio_bus_init(struct kd_host *host,
                      const struct kvirtio_host_ops *host_ops);
bool kvirtio_bus_register_driver(struct kd_driver *driver);
bool kvirtio_bus_probe(void);

struct kvirtio_device *kvirtio_device_from_kd(struct kd_device *dev);
```

驱动包流程：

```c
kvirtio_bus_init(kd_host, &platform_ops);
virtio_net_init();
virtio_blk_init();
kvirtio_bus_probe();
```

驱动包的 `match` 通过 `kvirtio_device_from_kd(dev)->device_id` 判断设备类型。

队列流程仍与以前一致：驱动调用 `kvirtio_queue_init/setup`，从 `kd_dma_map`
或 `kd_dma_alloc` 取得 DMA 地址，提交 descriptor chain 并 notify。

## 宿主 transport 约束

- legacy virtio-pci 的 queue size 是设备定义的只读寄存器，驱动的 queue
  内存必须按实际大小分配；`setup_queue` 会拒绝不匹配；
- `kvirtio_queue_setup()` 需要 queue 内存和 DMA 地址都按
  `KVIRTIO_QUEUE_ALIGN`（4096 字节）对齐；
- 设备 interrupt handler 负责 ack 设备并 signal driver 的 `kd_event`；
- 驱动不编码 vector/SPI；`kvirtio` bus 通过 `kd_device.irq` 提供 IRQ 对象。

## 目录

```text
include/kvirtio.h       公共 API + 可选实现（含 legacy bus）
kpm/kvirtio_impl.c      KPM package build source
kpackage.toml           k* 包清单
tests/test_kvirtio.c    宿主状态机、feature、queue、used ring 测试
tests/freestanding.c    -nostdinc 编译检查
Makefile                本地构建、测试和单头检查
```

## 本地测试

```sh
make check
```

`make test` 使用 fake transport 验证状态流程、feature 协商、配置读取回退、
descriptor 空闲链表、avail/used ring 和 notify。

## 约束

- 不包含 libc 依赖；
- 协议/queue 代码不直接做锁、阻塞、线程或设备类型协议解析；
- bus 只使用 `kd` 的 device/bus/IRQ 抽象，不访问 host-private API；
- 不要在库内做 net/block 请求格式或协议栈；
- 所有 queue index 操作按 16 位回绕，descriptor 链表只由宿主解释。
