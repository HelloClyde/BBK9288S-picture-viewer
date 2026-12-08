#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void *malloc(size_t size)
{
    return bb9288_malloc(size);
}

void *calloc(size_t count, size_t size)
{
    return tpDL_CRTLTable->CRTL_calloc(count, size);
}

void *realloc(void *memory, size_t size)
{
    return tpDL_CRTLTable->CRTL_realloc(memory, size);
}

void free(void *memory)
{
    if (memory)
        bb9288_free(memory);
}

int abs(int value)
{
    return value < 0 ? -value : value;
}

void *memcpy(void *destination, const void *source, size_t size)
{
    uint8_t *out = destination;
    const uint8_t *in = source;
    while (size--)
        *out++ = *in++;
    return destination;
}

void *memmove(void *destination, const void *source, size_t size)
{
    uint8_t *out = destination;
    const uint8_t *in = source;
    if ((uintptr_t)out <= (uintptr_t)in)
        return memcpy(destination, source, size);
    while (size) {
        --size;
        out[size] = in[size];
    }
    return destination;
}

void *memset(void *destination, int value, size_t size)
{
    uint8_t *out = destination;
    while (size--)
        *out++ = (uint8_t)value;
    return destination;
}

int memcmp(const void *left, const void *right, size_t size)
{
    const uint8_t *a = left;
    const uint8_t *b = right;
    while (size--) {
        if (*a != *b)
            return (int)*a - *b;
        ++a;
        ++b;
    }
    return 0;
}

int strcmp(const char *left, const char *right)
{
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return (unsigned char)*left - (unsigned char)*right;
}

/* Compiler helpers for the native ABI, which has no integer divide instruction. */
static uint32_t divide_unsigned(uint32_t numerator, uint32_t denominator, uint32_t *remainder)
{
    uint32_t bit = 1;
    uint32_t quotient = 0;
    if (!denominator) {
        *remainder = numerator;
        return 0;
    }
    while (denominator < numerator && !(denominator & 0x80000000u)) {
        denominator <<= 1;
        bit <<= 1;
    }
    while (bit) {
        if (numerator >= denominator) {
            numerator -= denominator;
            quotient |= bit;
        }
        denominator >>= 1;
        bit >>= 1;
    }
    *remainder = numerator;
    return quotient;
}

uint32_t __udivsi3(uint32_t numerator, uint32_t denominator)
{
    uint32_t remainder;
    return divide_unsigned(numerator, denominator, &remainder);
}

uint32_t __umodsi3(uint32_t numerator, uint32_t denominator)
{
    uint32_t remainder;
    divide_unsigned(numerator, denominator, &remainder);
    return remainder;
}

static uint32_t unsigned_magnitude(int32_t value)
{
    return value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
}

int32_t __divsi3(int32_t numerator, int32_t denominator)
{
    uint32_t remainder;
    uint32_t quotient = divide_unsigned(unsigned_magnitude(numerator),
                                       unsigned_magnitude(denominator), &remainder);
    return (int32_t)(((numerator < 0) != (denominator < 0)) ? 0u - quotient : quotient);
}

int32_t __modsi3(int32_t numerator, int32_t denominator)
{
    uint32_t remainder;
    divide_unsigned(unsigned_magnitude(numerator), unsigned_magnitude(denominator), &remainder);
    return (int32_t)(numerator < 0 ? 0u - remainder : remainder);
}
