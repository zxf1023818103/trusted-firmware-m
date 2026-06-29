/*
 * Copyright (c) 2017-2021, Arm Limited. All rights reserved.
 * Copyright (c) 2023 Cypress Semiconductor Corporation (an Infineon company)
 * or an affiliate of Cypress Semiconductor Corporation. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-3-Clause
 *
 */

/* This file provides implementation of TF-M NS os wrapper functions for the
 * RTOS use case. This implementation provides multithread safety, so it
 * can be used in RTOS environment.
 */

#include <stdint.h>

#include "os_wrapper/mutex.h"

#include "tfm_ns_interface.h"

/**
 * \brief the ns_lock ID
 */
static void *ns_lock_handle = NULL;

/* at-project: when non-zero, mask ALL NS interrupts (PRIMASK) across the secure veneer call below.
 * Set by tfm_storage_lock.c only for the AWS private-key ITS write (one-time provisioning, device
 * idle): a SysTick (or other NS IRQ) preempting the SPE while it programs SPI flash intermittently
 * corrupts the write (a >1 KB key lands truncated, e.g. 96 B -> mbedtls -0x3D00). The secure-side
 * FAULTMASK guard (Driver_Flash.c) covers the program window itself; masking the whole veneer call
 * here closes the residual race around the marshaling / SG transition. Scoped to that one write so
 * normal traffic (TLS handshake entropy ITS writes, etc.) is never masked. */
volatile uint32_t g_tfm_ns_mask_irq = 0;

int32_t tfm_ns_interface_dispatch(veneer_fn fn,
                                  uint32_t arg0, uint32_t arg1,
                                  uint32_t arg2, uint32_t arg3)
{
    int32_t result;

    /* TFM request protected by NS lock */
    while (os_wrapper_mutex_acquire(ns_lock_handle, OS_WRAPPER_WAIT_FOREVER)
            != OS_WRAPPER_SUCCESS) {
    }

    if (g_tfm_ns_mask_irq) {
        uint32_t primask;
        __asm volatile ("mrs %0, primask" : "=r" (primask));
        __asm volatile ("cpsid i" ::: "memory");
        result = fn(arg0, arg1, arg2, arg3);
        __asm volatile ("msr primask, %0" :: "r" (primask) : "memory");
    } else {
        result = fn(arg0, arg1, arg2, arg3);
    }

    while (os_wrapper_mutex_release(ns_lock_handle) != OS_WRAPPER_SUCCESS) {
    }

    return result;
}

uint32_t tfm_ns_interface_init(void)
{
    void *handle;

    handle = os_wrapper_mutex_create();
    if (!handle) {
        return OS_WRAPPER_ERROR;
    }

    ns_lock_handle = handle;
    return OS_WRAPPER_SUCCESS;
}
