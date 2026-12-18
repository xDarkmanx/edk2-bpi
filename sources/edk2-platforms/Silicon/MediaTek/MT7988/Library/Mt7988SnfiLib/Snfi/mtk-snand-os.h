/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * EDK2 adaptation of the OS glue of the MTK SPI-NAND driver
 * (TF-A: plat/mediatek/apsoc_common/drivers/snfi/mtk-snand-os.h).
 *
 * Copyright (C) 2020 MediaTek Inc. All Rights Reserved.
 * Author: Weijie Gao <weijie.gao@mediatek.com>
 *
 * The driver core (mtk-snand.c, -ecc.c, -ids.c) is used unmodified and
 * expects this header to provide register access, polling timeouts, memory
 * allocation with DMA visibility, and a few bit helpers.
 */

#ifndef _MTK_SNAND_OS_H_
#define _MTK_SNAND_OS_H_

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct mtk_snand_plat_dev {
  unsigned long  unused;
};

/* Linux errno values: the driver core only compares them against zero */
#define EINVAL          22
#define ENOMEM          12
#define EIO             5
#define EBUSY           16
#define EBADMSG         74
#define ENOTSUPP        524
#define ETIMEDOUT       110

#define __iomem
#define DIV_ROUND_UP(n, d)           (((n) + (d) - 1) / (d))
#define unlikely(x)                  (x)
#define BITS_PER_BYTE                8
#define SZ_512                       0x00000200
#define SZ_2K                        0x00000800
#define SZ_4K                        0x00001000
#define SZ_8K                        0x00002000
#define SZ_16K                       0x00004000

// EDK2 has BIT0..BIT31 but no BIT(n) function-like macro
#define BIT(n)                       (1U << (n))
#define GENMASK(h, l)                (((~0U) << (l)) & (~0U >> (31 - (h))))

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(a)                (sizeof (a) / sizeof ((a)[0]))
#endif

STATIC inline UINT32 readl (const void *reg)
{
  return MmioRead32 ((UINTN)reg);
}

STATIC inline VOID writel (UINT32 val, void *reg)
{
  MmioWrite32 ((UINTN)reg, val);
}

STATIC inline UINT16 readw (const void *reg)
{
  return MmioRead16 ((UINTN)reg);
}

STATIC inline VOID writew (UINT16 val, void *reg)
{
  MmioWrite16 ((UINTN)reg, val);
}

STATIC inline UINT64 timer_get_ticks (VOID)
{
  UINT64  val;

  __asm__ volatile ("mrs %0, cntpct_el0" : "=r" (val));
  return val;
}

STATIC inline UINT64 timer_freq (VOID)
{
  UINT64  val;

  __asm__ volatile ("mrs %0, cntfrq_el0" : "=r" (val));
  return val;
}

typedef UINT64 mtk_snand_time_t;

STATIC inline mtk_snand_time_t timer_time_to_tick (UINT32 timeout_us)
{
  return ((UINT64)timeout_us * timer_freq ()) / 1000000ULL;
}

STATIC inline bool timer_is_timeout (mtk_snand_time_t start_tick, mtk_snand_time_t timeout_tick)
{
  return timer_get_ticks () > start_tick + timeout_tick;
}

STATIC inline VOID mtk_snand_udelay (UINT32 us)
{
  mtk_snand_time_t  Start = timer_get_ticks ();
  mtk_snand_time_t  Ticks = ((UINT64)us * timer_freq ()) / 1000000ULL;

  while (timer_get_ticks () < Start + Ticks) {
    }
}

#define readx_poll_timeout(op, addr, val, cond, timeout_us)                      \
  ({                                                                             \
    mtk_snand_time_t  tmo_ = timer_time_to_tick (timeout_us);                    \
    mtk_snand_time_t  start_ = timer_get_ticks ();                               \
    for (;;) {                                                                   \
      (val) = op (addr);                                                         \
      if (cond)                                                                  \
        break;                                                                   \
      if ((timeout_us) && timer_is_timeout (start_, tmo_)) {                     \
        (val) = op (addr);                                                       \
        break;                                                                   \
      }                                                                          \
    }                                                                            \
    (cond) ? 0 : -ETIMEDOUT;                                                     \
  })

#define read16_poll_timeout(addr, val, cond, sleep_us, timeout_us) \
  readx_poll_timeout (readw, (addr), (val), (cond), (timeout_us))
#define read32_poll_timeout(addr, val, cond, sleep_us, timeout_us) \
  readx_poll_timeout (readl, (addr), (val), (cond), (timeout_us))

/* Implemented in Mt7988SnfiLib.c; mtk_snand_log is declared in
   mtk-snand-def.h, after its enum mtk_snand_log_category. All memory is
   runtime memory: the driver keeps working after ExitBootServices. */
void      *mtk_snand_mem_alloc (size_t size);
void       mtk_snand_mem_free (void *ptr);
void      *mtk_snand_dma_alloc (size_t size);
void       mtk_snand_dma_free (void *ptr);
uintptr_t  mtk_snand_dma_phys (void *vaddr);

STATIC inline VOID *generic_mem_alloc (struct mtk_snand_plat_dev *pdev, size_t size)
{
  return mtk_snand_mem_alloc (size);
}

STATIC inline VOID generic_mem_free (struct mtk_snand_plat_dev *pdev, VOID *ptr)
{
  mtk_snand_mem_free (ptr);
}

/*
 * The page cache is the DMA target of the SNFI/NFI engines: whole pages, so
 * the invalidation after a transfer never touches unrelated data, and the
 * physical address of the buffer is remembered for the DMA address, which
 * stops being the virtual one once the OS sets its virtual memory map.
 */
STATIC inline VOID *dma_mem_alloc (struct mtk_snand_plat_dev *pdev, size_t size)
{
  return mtk_snand_dma_alloc (size);
}

STATIC inline VOID dma_mem_free (struct mtk_snand_plat_dev *pdev, VOID *ptr)
{
  mtk_snand_dma_free (ptr);
}

STATIC inline int dma_mem_map (struct mtk_snand_plat_dev *pdev, VOID *vaddr,
                               uintptr_t *dma_addr, size_t size, bool to_device)
{
  *dma_addr = mtk_snand_dma_phys (vaddr);

  // For a transfer to the device this hands the CPU's data to the DMA. For
  // a transfer from the device it drops what the previous page left in the
  // cache (the bit margin swaps and the FDM write dirty lines of the buffer
  // after every read): written back later, during the DMA, such a line would
  // overwrite the fresh data in memory. The DMA overwrites the buffer anyway.
  WriteBackInvalidateDataCacheRange (vaddr, size);

  return 0;
}

STATIC inline VOID dma_mem_unmap (struct mtk_snand_plat_dev *pdev,
                                  uintptr_t dma_addr, size_t size, bool to_device)
{
  if (!to_device) {
    InvalidateDataCacheRange ((VOID *)(UINTN)dma_addr, size);
  }
}

/* Polled completion only: the controller interrupt is never taken in UEFI */
STATIC inline VOID irq_completion_done (struct mtk_snand_plat_dev *pdev)
{
}

STATIC inline VOID irq_completion_init (struct mtk_snand_plat_dev *pdev)
{
}

STATIC inline int irq_completion_wait (struct mtk_snand_plat_dev *pdev,
                                       VOID *reg, UINT32 bit, UINT32 timeout_us)
{
  UINT32  val;

  return read32_poll_timeout (reg, val, val & bit, 0, timeout_us);
}

/* C library names the driver core uses; EDK2 has them under other names */
STATIC inline VOID *memcpy (VOID *dst, const VOID *src, size_t n)
{
  CopyMem (dst, src, n);
  return dst;
}

STATIC inline VOID *memset (VOID *s, int c, size_t n)
{
  SetMem (s, n, (UINT8)c);
  return s;
}

STATIC inline int memcmp (const VOID *a, const VOID *b, size_t n)
{
  return (int)CompareMem (a, b, n);
}

STATIC inline int ffs (int x)
{
  int r = 1;

  if (!x) {
    return 0;
  }

  if (!(x & 0xffff)) {
    x >>= 16;
    r += 16;
  }

  if (!(x & 0xff)) {
    x >>= 8;
    r += 8;
  }

  if (!(x & 0xf)) {
    x >>= 4;
    r += 4;
  }

  if (!(x & 0x3)) {
    x >>= 2;
    r += 2;
  }

  if (!(x & 0x1)) {
    x >>= 1;
    r += 1;
  }

  return r;
}

STATIC inline int fls (int x)
{
  int r = 32;

  if (!x) {
    return 0;
  }

  if (!(x & 0xffff0000u)) {
    x <<= 16;
    r -= 16;
  }

  if (!(x & 0xff000000u)) {
    x <<= 8;
    r -= 8;
  }

  if (!(x & 0xf0000000u)) {
    x <<= 4;
    r -= 4;
  }

  if (!(x & 0xc0000000u)) {
    x <<= 2;
    r -= 2;
  }

  if (!(x & 0x80000000u)) {
    x <<= 1;
    r -= 1;
  }

  return r;
}

STATIC inline unsigned int hweight8 (unsigned int w)
{
  unsigned int res = (w & 0x55) + ((w >> 1) & 0x55);

  res = (res & 0x33) + ((res >> 2) & 0x33);
  return (res & 0x0f) + ((res >> 4) & 0x0f);
}

STATIC inline unsigned int hweight32 (unsigned int w)
{
  unsigned int res = (w & 0x55555555) + ((w >> 1) & 0x55555555);

  res = (res & 0x33333333) + ((res >> 2) & 0x33333333);
  res = (res & 0x0f0f0f0f) + ((res >> 4) & 0x0f0f0f0f);
  res = (res & 0x00ff00ff) + ((res >> 8) & 0x00ff00ff);
  return (res & 0x0000ffff) + ((res >> 16) & 0x0000ffff);
}

#endif /* _MTK_SNAND_OS_H_ */
