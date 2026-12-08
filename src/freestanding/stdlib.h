#ifndef VIEWER_FREESTANDING_STDLIB_H
#define VIEWER_FREESTANDING_STDLIB_H

#include <stddef.h>

void *malloc(size_t size);
void *calloc(size_t count, size_t size);
void *realloc(void *memory, size_t size);
void free(void *memory);
int abs(int value);

#endif
