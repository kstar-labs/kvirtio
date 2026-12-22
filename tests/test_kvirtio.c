/* SPDX-License-Identifier: MIT */
#include "kvirtio.h"

#include <stdio.h>
#include <stdlib.h>

static int g_checks;
static int g_failures;

#define CHECK(cond) \
    do { \
        g_checks++; \
        if (!(cond)) { \
            g_failures++; \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

struct fake_transport {
    uint64_t features;
    uint64_t written_features;
    uint8_t status;
    unsigned set_status_calls;
    unsigned notify_calls;
    unsigned ack_calls;
    uint16_t queue_size;
    uint64_t queue_pa;
    uint32_t queue_align;
    bool queue_setup_ok;
    int config_base;
};

static struct fake_transport g_fake;

static void fake_reset(void)
{
    g_fake.features = KVIRTIO_F_ANY_LAYOUT;
    g_fake.written_features = 0U;
    g_fake.status = 0U;
    g_fake.set_status_calls = 0U;
    g_fake.notify_calls = 0U;
    g_fake.ack_calls = 0U;
    g_fake.queue_size = 0U;
    g_fake.queue_pa = 0U;
    g_fake.queue_align = 0U;
    g_fake.queue_setup_ok = true;
    g_fake.config_base = 0x10;
}

static uint64_t fake_get_features(void *ctx)
{
    return ((struct fake_transport *)ctx)->features;
}

static void fake_set_features(void *ctx, uint64_t features)
{
    ((struct fake_transport *)ctx)->written_features = features;
}

static uint8_t fake_get_status(void *ctx)
{
    return ((struct fake_transport *)ctx)->status;
}

static void fake_set_status(void *ctx, uint8_t status)
{
    struct fake_transport *fake = (struct fake_transport *)ctx;

    fake->status = status;
    fake->set_status_calls++;
}

static bool fake_setup_queue(void *ctx, uint16_t queue, uint16_t size,
                             uint64_t pa, uint32_t align)
{
    struct fake_transport *fake = (struct fake_transport *)ctx;

    if (queue != 0U || !fake->queue_setup_ok)
        return false;
    fake->queue_size = size;
    fake->queue_pa = pa;
    fake->queue_align = align;
    return true;
}

static void fake_notify(void *ctx, uint16_t queue)
{
    (void)queue;
    ((struct fake_transport *)ctx)->notify_calls++;
}

static void fake_ack(void *ctx)
{
    ((struct fake_transport *)ctx)->ack_calls++;
}

static uint8_t fake_read_config8(void *ctx, uint32_t offset)
{
    struct fake_transport *fake = (struct fake_transport *)ctx;

    return (uint8_t)(fake->config_base + (int)offset);
}

static struct kvirtio_transport_ops g_ops;

static void init_ops(void)
{
    g_ops.ctx = &g_fake;
    g_ops.get_features = fake_get_features;
    g_ops.set_features = fake_set_features;
    g_ops.get_status = fake_get_status;
    g_ops.set_status = fake_set_status;
    g_ops.setup_queue = fake_setup_queue;
    g_ops.notify = fake_notify;
    g_ops.ack_interrupt = fake_ack;
    g_ops.read_config8 = fake_read_config8;
    g_ops.read_config16 = NULL;
    g_ops.read_config32 = NULL;
    g_ops.read_config64 = NULL;
}

static void test_legacy_device(void)
{
    struct kvirtio_device dev;

    fake_reset();
    init_ops();
    CHECK(kvirtio_device_begin(&dev, &g_ops, KVIRTIO_DEVICE_ID_NET));
    CHECK(g_fake.set_status_calls == 3U);
    CHECK(g_fake.status == (KVIRTIO_STATUS_ACK | KVIRTIO_STATUS_DRIVER));
    CHECK(dev.device_id == KVIRTIO_DEVICE_ID_NET);
    CHECK(kvirtio_device_features(&dev) == KVIRTIO_F_ANY_LAYOUT);
    CHECK(kvirtio_device_driver_features(&dev) == 0U);

    CHECK(!kvirtio_device_negotiate(&dev, 1ULL << 40));
    CHECK(g_fake.written_features == 0U);
    CHECK(kvirtio_device_negotiate(&dev, KVIRTIO_F_ANY_LAYOUT));
    CHECK(g_fake.written_features == KVIRTIO_F_ANY_LAYOUT);
    CHECK(kvirtio_device_driver_features(&dev) == KVIRTIO_F_ANY_LAYOUT);
    CHECK(kvirtio_device_status(&dev) ==
          (KVIRTIO_STATUS_ACK | KVIRTIO_STATUS_DRIVER));

    CHECK(kvirtio_device_ready(&dev));
    CHECK(g_fake.status == (KVIRTIO_STATUS_ACK | KVIRTIO_STATUS_DRIVER |
                            KVIRTIO_STATUS_DRIVER_OK));
    kvirtio_device_ack_interrupt(&dev);
    CHECK(g_fake.ack_calls == 1U);

    kvirtio_device_reset(&dev);
    CHECK(g_fake.status == 0U);
    CHECK(kvirtio_device_status(&dev) == 0U);
}

static void test_modern_device(void)
{
    struct kvirtio_device dev;

    fake_reset();
    g_fake.features = KVIRTIO_F_ANY_LAYOUT | KVIRTIO_F_VERSION_1;
    init_ops();
    CHECK(kvirtio_device_begin(&dev, &g_ops, KVIRTIO_DEVICE_ID_NET));
    CHECK(kvirtio_device_negotiate(&dev,
                                   KVIRTIO_F_ANY_LAYOUT |
                                       KVIRTIO_F_VERSION_1));
    CHECK(g_fake.status == (KVIRTIO_STATUS_ACK | KVIRTIO_STATUS_DRIVER |
                            KVIRTIO_STATUS_FEATURES_OK));
    CHECK(kvirtio_device_status(&dev) == g_fake.status);
    CHECK(kvirtio_device_ready(&dev));
    CHECK(g_fake.status == (KVIRTIO_STATUS_ACK | KVIRTIO_STATUS_DRIVER |
                            KVIRTIO_STATUS_FEATURES_OK |
                            KVIRTIO_STATUS_DRIVER_OK));
}

static void test_config_fallback(void)
{
    struct kvirtio_device dev;

    fake_reset();
    init_ops();
    CHECK(kvirtio_device_begin(&dev, &g_ops, KVIRTIO_DEVICE_ID_NET));
    CHECK(kvirtio_config_read8(&dev, 1U) == 0x11U);
    CHECK(kvirtio_config_read16(&dev, 1U) == 0x1211U);
    CHECK(kvirtio_config_read32(&dev, 1U) == 0x14131211U);
    CHECK(kvirtio_config_read64(&dev, 1U) == 0x1817161514131211ULL);
}

static void test_queue(void)
{
    static _Alignas(KVIRTIO_QUEUE_ALIGN)
        uint8_t memory[KVIRTIO_QUEUE_MEMORY_SIZE(8U)];
    struct kvirtio_device dev;
    struct kvirtio_queue queue;
    struct kvirtio_used_elem used;
    int ids[8];

    fake_reset();
    init_ops();
    CHECK(kvirtio_device_begin(&dev, &g_ops, KVIRTIO_DEVICE_ID_NET));
    CHECK(kvirtio_queue_memory_size(8U) == sizeof(memory));
    for (size_t i = 0U; i < sizeof(memory); i++)
        memory[i] = 0xFFU;

    CHECK(kvirtio_queue_init(&queue, &dev, 0U, memory, 8U));
    CHECK(queue.desc == (struct kvirtio_desc *)memory);
    CHECK(queue.avail_idx == (volatile uint16_t *)(void *)(memory + 130U));
    CHECK(queue.avail_ring == (uint16_t *)(void *)(memory + 132U));
    CHECK(queue.used_idx == (volatile uint16_t *)(void *)(memory + 4098U));
    CHECK(queue.used_ring ==
          (struct kvirtio_used_elem *)(void *)(memory + 4100U));
    CHECK(*queue.avail_idx == 0U);
    CHECK(*queue.used_idx == 0U);
    CHECK(queue.free_head == 0U);

    CHECK(kvirtio_queue_setup(&queue, 0x12345000ULL));
    CHECK(g_fake.queue_size == 8U);
    CHECK(g_fake.queue_pa == 0x12345000ULL);
    CHECK(g_fake.queue_align == KVIRTIO_QUEUE_ALIGN);

    for (int i = 0; i < 8; i++) {
        ids[i] = kvirtio_queue_alloc_desc(&queue);
        CHECK(ids[i] == i);
    }
    CHECK(kvirtio_queue_alloc_desc(&queue) == -1);

    kvirtio_queue_free_desc(&queue, 3U);
    kvirtio_queue_free_desc(&queue, 4U);
    kvirtio_queue_free_desc(&queue, 5U);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 5);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 4);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 3);
    for (uint16_t i = 8U; i > 0U; i--)
        kvirtio_queue_free_desc(&queue, (uint16_t)(i - 1U));

    CHECK(kvirtio_queue_push(&queue, 0U));
    CHECK(*queue.avail_idx == 1U);
    CHECK(queue.avail_ring[0] == 0U);
    queue.used_ring[0].id = 0U;
    queue.used_ring[0].len = 42U;
    *queue.used_idx = 1U;
    CHECK(kvirtio_queue_pop_used(&queue, &used));
    CHECK(used.id == 0U);
    CHECK(used.len == 42U);
    CHECK(!kvirtio_queue_pop_used(&queue, &used));

    kvirtio_queue_notify(&queue);
    CHECK(g_fake.notify_calls == 1U);

    CHECK(kvirtio_queue_alloc_desc(&queue) == 0);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 1);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 2);
    queue.desc[0].flags = KVIRTIO_DESC_F_NEXT;
    queue.desc[0].next = 1U;
    queue.desc[1].flags = KVIRTIO_DESC_F_NEXT;
    queue.desc[1].next = 2U;
    queue.desc[2].flags = 0U;
    queue.desc[2].next = 0U;
    kvirtio_queue_free_chain(&queue, 0U);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 2);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 1);
    CHECK(kvirtio_queue_alloc_desc(&queue) == 0);
}

int main(void)
{
    test_legacy_device();
    test_modern_device();
    test_config_fallback();
    test_queue();

    if (g_failures != 0) {
        fprintf(stderr, "kvirtio: %d of %d checks failed\n", g_failures,
                g_checks);
        return 1;
    }
    printf("kvirtio: %d checks passed\n", g_checks);
    return 0;
}
