#include "tdmm.h"

#include <inttypes.h>
#include <stdio.h>
#include <time.h>

static inline uint64_t now_nanos(void)
{
    struct timespec timestamp;
    clock_gettime(CLOCK_MONOTONIC, &timestamp);
    return (uint64_t)timestamp.tv_sec * 1000000000ull + (uint64_t)timestamp.tv_nsec;
}

static uint32_t next_random_u32(uint32_t *state)
{
    uint32_t value = *state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    *state = value;
    return value;
}

static const char *strategy_label(alloc_strat_e strategy)
{
    if (strategy == FIRST_FIT)
    {
        return "first_fit";
    }
    else if (strategy == BEST_FIT)
    {
        return "best_fit";
    }
    else if (strategy == WORST_FIT)
    {
        return "worst_fit";
    }
    else
    {
        return "unknown";
    }
}

static void run_benchmark(alloc_strat_e strategy)
{
    enum
    {
        request_count = 5000
    };

    static void *allocated_ptrs[request_count];
    static uint32_t requested_sizes[request_count];

    for (int index = 0; index < request_count; index++)
    {
        allocated_ptrs[index] = NULL;
        requested_sizes[index] = 0;
    }

    t_init(strategy);

    char output_name[64];
    snprintf(output_name, sizeof(output_name), "util_%s.csv", strategy_label(strategy));

    FILE *csv_file = fopen(output_name, "w");
    if (csv_file != NULL)
    {
        fprintf(csv_file, "event,action,req_bytes,aligned_in_use,bytes_from_os,utilization\n");
    }

    uint32_t rng_state = 0xC0FFEEu;
    uint64_t start_time = now_nanos();

    for (int index = 0; index < request_count; index++)
    {
        uint32_t random_value = next_random_u32(&rng_state);
        uint32_t req_bytes = (random_value % 4096u) + 1u;

        requested_sizes[index] = req_bytes;
        allocated_ptrs[index] = t_malloc((size_t)req_bytes);

        if (csv_file != NULL)
        {
            size_t bytes_from_os = tdmm_bytes_from_os();
            size_t bytes_in_use = tdmm_bytes_in_use();
            double utilization = 0.0;

            if (bytes_from_os != 0)
            {
                utilization = (double)bytes_in_use / (double)bytes_from_os;
            }

            fprintf(csv_file, "%d,alloc,%" PRIu32 ",%zu,%zu,%.6f\n",
                    index, req_bytes, bytes_in_use, bytes_from_os, utilization);
        }
    }

    for (int index = 0; index < request_count; index += 2)
    {
        t_free(allocated_ptrs[index]);
        allocated_ptrs[index] = NULL;

        if (csv_file != NULL)
        {
            size_t bytes_from_os = tdmm_bytes_from_os();
            size_t bytes_in_use = tdmm_bytes_in_use();
            double utilization = 0.0;

            if (bytes_from_os != 0)
            {
                utilization = (double)bytes_in_use / (double)bytes_from_os;
            }

            fprintf(csv_file, "%d,free,%" PRIu32 ",%zu,%zu,%.6f\n",
                    request_count + index, requested_sizes[index],
                    bytes_in_use, bytes_from_os, utilization);
        }
    }

    for (int index = 0; index < request_count; index += 2)
    {
        uint32_t random_value = next_random_u32(&rng_state);
        uint32_t req_bytes = (random_value % 8192u) + 1u;

        requested_sizes[index] = req_bytes;
        allocated_ptrs[index] = t_malloc((size_t)req_bytes);

        if (csv_file != NULL)
        {
            size_t bytes_from_os = tdmm_bytes_from_os();
            size_t bytes_in_use = tdmm_bytes_in_use();
            double utilization = 0.0;

            if (bytes_from_os != 0)
            {
                utilization = (double)bytes_in_use / (double)bytes_from_os;
            }

            fprintf(csv_file, "%d,alloc2,%" PRIu32 ",%zu,%zu,%.6f\n",
                    (2 * request_count) + index, req_bytes,
                    bytes_in_use, bytes_from_os, utilization);
        }
    }

    for (int index = 0; index < request_count; index++)
    {
        t_free(allocated_ptrs[index]);
        allocated_ptrs[index] = NULL;

        if (csv_file != NULL)
        {
            size_t bytes_from_os = tdmm_bytes_from_os();
            size_t bytes_in_use = tdmm_bytes_in_use();
            double utilization = 0.0;

            if (bytes_from_os != 0)
            {
                utilization = (double)bytes_in_use / (double)bytes_from_os;
            }

            fprintf(csv_file, "%d,free_all,%" PRIu32 ",%zu,%zu,%.6f\n",
                    (3 * request_count) + index, requested_sizes[index],
                    bytes_in_use, bytes_from_os, utilization);
        }
    }

    uint64_t end_time = now_nanos();

    if (csv_file != NULL)
    {
        fclose(csv_file);
    }

    double elapsed_seconds = (double)(end_time - start_time) / 1e9;

    printf("Strategy: %s\n", strategy_label(strategy));
    printf("  Total time: %.3f s\n", elapsed_seconds);
    printf("  Bytes from OS: %zu\n", tdmm_bytes_from_os());
    printf("  Peak bytes in use: %zu\n", tdmm_peak_bytes_in_use());

    if (tdmm_bytes_from_os() != 0)
    {
        printf("  Peak utilization: %.4f\n\n",
               (double)tdmm_peak_bytes_in_use() / (double)tdmm_bytes_from_os());
    }
    else
    {
        printf("\n");
    }
}

int main(void)
{
    run_benchmark(FIRST_FIT);
    run_benchmark(BEST_FIT);
    run_benchmark(WORST_FIT);
    return 0;
}