/* SPDX-License-Identifier: MIT */
/*
 * Freestanding compile check for the single-header implementation.
 * This file intentionally includes no libc headers.
 */
#define KVIRTIO_IMPLEMENTATION
#include "kvirtio.h"

static uint8_t g_status;

static uint64_t probe_features(void *ctx)
{
    (void)ctx;
    return KVIRTIO_F_ANY_LAYOUT;
}

static void probe_set_features(void *ctx, uint64_t features)
{
    (void)ctx;
    (void)features;
}

static uint8_t probe_get_status(void *ctx)
{
    (void)ctx;
    return g_status;
}

static void probe_set_status(void *ctx, uint8_t status)
{
    (void)ctx;
    g_status = status;
}

static bool probe_setup_queue(void *ctx, uint16_t queue, uint16_t size,
                              uint64_t pa, uint32_t align)
{
    (void)ctx;
    (void)queue;
    (void)size;
    (void)pa;
    (void)align;
    return true;
}

static void probe_notify(void *ctx, uint16_t queue)
{
    (void)ctx;
    (void)queue;
}

static void probe_ack(void *ctx)
{
    (void)ctx;
}

static const struct kvirtio_transport_ops g_probe_ops = {
    .ctx = NULL,
    .get_features = probe_features,
    .set_features = probe_set_features,
    .get_status = probe_get_status,
    .set_status = probe_set_status,
    .setup_queue = probe_setup_queue,
    .notify = probe_notify,
    .ack_interrupt = probe_ack,
    .read_config8 = NULL,
    .read_config16 = NULL,
    .read_config32 = NULL,
    .read_config64 = NULL,
};

static _Alignas(KVIRTIO_QUEUE_ALIGN)
    uint8_t g_queue_memory[KVIRTIO_QUEUE_MEMORY_SIZE(16U)];

int kvirtio_freestanding_probe(void)
{
    struct kvirtio_device dev;
    struct kvirtio_queue queue;

    (void)kvirtio_device_begin(&dev, &g_probe_ops, KVIRTIO_DEVICE_ID_NET);
    (void)kvirtio_device_negotiate(&dev, KVIRTIO_F_ANY_LAYOUT);
    (void)kvirtio_queue_init(&queue, &dev, 0U, g_queue_memory, 16U);
    (void)kvirtio_queue_alloc_desc(&queue);
    kvirtio_queue_notify(&queue);
    return 0;
}
