#ifndef MURM386_EZ_FLASH_H
#define MURM386_EZ_FLASH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct ez_flash_span {
    struct ez_flash_span *next;
    uintptr_t start;
    size_t size;
} ez_flash_span;

void ez_flash_set_jedec_capacity(uint8_t capacity);
bool ez_flash_reserve(ez_flash_span *span, size_t bytes);
void ez_flash_release(ez_flash_span *span);
bool ez_flash_store_sector(const ez_flash_span *span, size_t offset,
                           const uint8_t *data);

#endif
