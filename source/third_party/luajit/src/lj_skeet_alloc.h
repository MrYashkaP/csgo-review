#ifndef LJ_SKEET_ALLOC_H
#define LJ_SKEET_ALLOC_H
#include <stddef.h>
#include <stdint.h>
static int lj_skeet_legacy_overlap(uintptr_t first, size_t length)
{
  const uintptr_t begin = 0x43310000u, end = 0x4360c000u;
  if (!length) return 0;
  if (length-1 > UINTPTR_MAX-first) return 1;
  return first < end && first+length-1 >= begin;
}
#endif
