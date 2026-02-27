#include "tdmm.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef struct heap_block
{
    uint32_t magic;
    uint32_t payload_bytes;
    uint8_t free_flag;
    uint8_t padding[3];
    struct heap_block *prev;
    struct heap_block *next;
} heap_block_t;

static const size_t alignment_bytes = 4u;
static const uint32_t header_magic = 0x54444D4Du;

static alloc_strat_e active_strategy = FIRST_FIT;
static heap_block_t *block_list_head = NULL;
static size_t os_page_bytes = 4096;

static size_t bytes_from_os = 0;
static size_t bytes_in_use = 0;
static size_t peak_bytes_in_use = 0;

size_t tdmm_bytes_free_payload(void)
{
    size_t total;
    heap_block_t *cursor;

    total = 0;
    cursor = block_list_head;

    while (cursor != NULL)
    {
        if (cursor->free_flag != 0)
        {
            total += (size_t)cursor->payload_bytes;
        }
        cursor = cursor->next;
    }

    return total;
}
static size_t round_up(size_t value, size_t multiple)
{
    size_t remainder;

    if (multiple == 0)
    {
        return value;
    }

    remainder = value % multiple;
    if (remainder != 0)
    {
        return value + (multiple - remainder);
    }

    return value;
}

static size_t header_bytes(void)
{
    return round_up(sizeof(heap_block_t), alignment_bytes);
}

static void fatal_with_errno(const char *message)
{
    int errnum;

    errnum = errno;
    fprintf(stderr, "tdmm error: %s: %s\n", message, strerror(errnum));
    _exit(1);
}

static void insert_block_sorted(heap_block_t *block)
{
    heap_block_t *cursor;
    heap_block_t *tail;

    if (block_list_head == NULL)
    {
        block_list_head = block;
        block->prev = NULL;
        block->next = NULL;
        return;
    }

    cursor = block_list_head;
    while (cursor != NULL && (uintptr_t)cursor < (uintptr_t)block)
    {
        cursor = cursor->next;
    }

    if (cursor == NULL)
    {
        tail = block_list_head;
        while (tail->next != NULL)
        {
            tail = tail->next;
        }

        tail->next = block;
        block->prev = tail;
        block->next = NULL;
        return;
    }

    block->next = cursor;
    block->prev = cursor->prev;

    if (cursor->prev != NULL)
    {
        cursor->prev->next = block;
    }
    else
    {
        block_list_head = block;
    }

    cursor->prev = block;
}

static void detach_block(heap_block_t *block)
{
    if (block->prev != NULL)
    {
        block->prev->next = block->next;
    }
    else
    {
        block_list_head = block->next;
    }

    if (block->next != NULL)
    {
        block->next->prev = block->prev;
    }

    block->prev = NULL;
    block->next = NULL;
}

static bool touches_right_after(heap_block_t *left, heap_block_t *right)
{
    char *left_end;

    if (left == NULL)
    {
        return false;
    }
    if (right == NULL)
    {
        return false;
    }

    left_end = (char *)left + header_bytes() + (size_t)left->payload_bytes;
    if (left_end == (char *)right)
    {
        return true;
    }

    return false;
}

static void merge_neighbors(heap_block_t *block)
{
    heap_block_t *next_block;
    heap_block_t *prev_block;

    if (block == NULL)
    {
        return;
    }

    next_block = block->next;
    if (next_block != NULL)
    {
        if (block->free_flag != 0 && next_block->free_flag != 0 && touches_right_after(block, next_block))
        {
            block->payload_bytes = (uint32_t)((size_t)block->payload_bytes + header_bytes() + (size_t)next_block->payload_bytes);
            detach_block(next_block);
            merge_neighbors(block);
            return;
        }
    }

    prev_block = block->prev;
    if (prev_block != NULL)
    {
        if (prev_block->free_flag != 0 && block->free_flag != 0 && touches_right_after(prev_block, block))
        {
            prev_block->payload_bytes = (uint32_t)((size_t)prev_block->payload_bytes + header_bytes() + (size_t)block->payload_bytes);
            detach_block(block);
            merge_neighbors(prev_block);
            return;
        }
    }
}

static heap_block_t *request_more_memory(size_t min_payload_bytes)
{
    size_t total_needed;
    size_t map_bytes;
    void *region_start;
    heap_block_t *block;

    total_needed = header_bytes() + min_payload_bytes;
    map_bytes = round_up(total_needed, os_page_bytes);

    region_start = mmap(NULL, map_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (region_start == MAP_FAILED)
    {
        fatal_with_errno("mmap failed");
    }

    bytes_from_os += map_bytes;

    block = (heap_block_t *)region_start;
    block->magic = header_magic;
    block->payload_bytes = (uint32_t)(map_bytes - header_bytes());
    block->free_flag = 1;
    block->prev = NULL;
    block->next = NULL;

    insert_block_sorted(block);
    return block;
}

static heap_block_t *pick_block(size_t needed_bytes)
{
    heap_block_t *cursor;
    heap_block_t *chosen;

    chosen = NULL;
    cursor = block_list_head;

    while (cursor != NULL)
    {
        if (cursor->free_flag != 0)
        {
            if ((size_t)cursor->payload_bytes >= needed_bytes)
            {
                if (active_strategy == FIRST_FIT)
                {
                    return cursor;
                }

                if (chosen == NULL)
                {
                    chosen = cursor;
                }
                else
                {
                    if (active_strategy == BEST_FIT)
                    {
                        if ((size_t)cursor->payload_bytes < (size_t)chosen->payload_bytes)
                        {
                            chosen = cursor;
                        }
                    }
                    else
                    {
                        if (active_strategy == WORST_FIT)
                        {
                            if ((size_t)cursor->payload_bytes > (size_t)chosen->payload_bytes)
                            {
                                chosen = cursor;
                            }
                        }
                    }
                }
            }
        }

        cursor = cursor->next;
    }

    return chosen;
}

static void split_if_useful(heap_block_t *block, size_t needed_bytes)
{
    size_t header_size;
    size_t remaining_bytes;
    char *payload_start;
    heap_block_t *new_block;

    header_size = header_bytes();

    if ((size_t)block->payload_bytes < needed_bytes)
    {
        return;
    }

    remaining_bytes = (size_t)block->payload_bytes - needed_bytes;
    if (remaining_bytes < header_size + alignment_bytes)
    {
        return;
    }

    payload_start = (char *)block + header_size;
    new_block = (heap_block_t *)(payload_start + needed_bytes);

    new_block->magic = header_magic;
    new_block->payload_bytes = (uint32_t)(remaining_bytes - header_size);
    new_block->free_flag = 1;

    new_block->prev = block;
    new_block->next = block->next;

    if (block->next != NULL)
    {
        block->next->prev = new_block;
    }

    block->next = new_block;
    block->payload_bytes = (uint32_t)needed_bytes;
}

void t_init(alloc_strat_e strat)
{
    long page_size;

    active_strategy = strat;
    block_list_head = NULL;

    bytes_from_os = 0;
    bytes_in_use = 0;
    peak_bytes_in_use = 0;

    page_size = sysconf(_SC_PAGESIZE);
    if (page_size > 0)
    {
        os_page_bytes = (size_t)page_size;
    }
    else
    {
        os_page_bytes = 4096;
    }
}

void *t_malloc(size_t size)
{
    size_t needed_bytes;
    heap_block_t *block;

    if (size == 0)
    {
        return NULL;
    }

    needed_bytes = round_up(size, alignment_bytes);
    block = pick_block(needed_bytes);

    if (block == NULL)
    {
        request_more_memory(needed_bytes);
        block = pick_block(needed_bytes);

        if (block == NULL)
        {
            return NULL;
        }
    }

    split_if_useful(block, needed_bytes);
    block->free_flag = 0;

    bytes_in_use += (size_t)block->payload_bytes;
    if (bytes_in_use > peak_bytes_in_use)
    {
        peak_bytes_in_use = bytes_in_use;
    }

    return (char *)block + header_bytes();
}

void t_free(void *ptr)
{
    heap_block_t *block;

    if (ptr == NULL)
    {
        return;
    }

    block = (heap_block_t *)((char *)ptr - header_bytes());

    if (block->magic != header_magic)
    {
        fprintf(stderr, "tdmm warning: invalid pointer passed to t_free(%p)\n", ptr);
        return;
    }

    if (block->free_flag != 0)
    {
        return;
    }

    block->free_flag = 1;

    if (bytes_in_use >= (size_t)block->payload_bytes)
    {
        bytes_in_use -= (size_t)block->payload_bytes;
    }
    else
    {
        bytes_in_use = 0;
    }

    merge_neighbors(block);
}

size_t tdmm_bytes_from_os(void)
{
    return bytes_from_os;
}

size_t tdmm_bytes_in_use(void)
{
    return bytes_in_use;
}

size_t tdmm_peak_bytes_in_use(void)
{
    return peak_bytes_in_use;
}