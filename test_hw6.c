#include "libtdmm/tdmm.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

static uint64_t now_nanos(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint32_t next_random(uint32_t *state)
{
    uint32_t x;

    x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;

    return x;
}

static const char *strategy_name(alloc_strat_e strategy)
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

    return "unknown";
}

static int is_aligned_4(const void *p)
{
    uintptr_t v;

    v = (uintptr_t)p;
    if ((v % 4u) == 0u)
    {
        return 1;
    }
    return 0;
}

static int unit_tests(void)
{
    int ok;
    void *p1;
    void *p2;
    void *p3;

    ok = 1;

    t_init(FIRST_FIT);

    p1 = t_malloc(1);
    if (p1 == NULL)
    {
        printf("[unit] FAIL: malloc(1) returned NULL\n");
        ok = 0;
    }
    else
    {
        if (!is_aligned_4(p1))
        {
            printf("[unit] FAIL: pointer not 4-byte aligned\n");
            ok = 0;
        }
    }

    p2 = t_malloc(7);
    if (p2 == NULL)
    {
        printf("[unit] FAIL: malloc(7) returned NULL\n");
        ok = 0;
    }
    else
    {
        if (!is_aligned_4(p2))
        {
            printf("[unit] FAIL: pointer not 4-byte aligned (p2)\n");
            ok = 0;
        }
    }

    t_free(NULL);

    t_free(p1);
    t_free(p1);

    p3 = (void *)((uintptr_t)p2 + 4u);
    t_free(p3);

    t_free(p2);

    if (tdmm_bytes_in_use() != 0)
    {
        printf("[unit] FAIL: bytes_in_use not 0 after freeing\n");
        ok = 0;
    }

    if (ok)
    {
        printf("[unit] PASS\n");
        return 0;
    }

    return 1;
}

static void write_utilization_csv(alloc_strat_e strategy)
{
    enum
    {
        n = 5000
    };

    static void *ptrs[n];
    static uint32_t req_sizes[n];

    uint32_t rng;
    FILE *csv;
    char path[128];

    int i;

    for (i = 0; i < n; i++)
    {
        ptrs[i] = NULL;
        req_sizes[i] = 0;
    }

    t_init(strategy);

    snprintf(path, sizeof(path), "util_%s.csv", strategy_name(strategy));
    csv = fopen(path, "w");
    if (csv == NULL)
    {
        printf("[util] could not open %s\n", path);
        return;
    }

    fprintf(csv, "event,action,req_bytes,aligned_in_use,bytes_from_os,utilization,free_payload,overhead_est\n");

    rng = 0xC0FFEEu;

    for (i = 0; i < n; i++)
    {
        uint32_t r;
        uint32_t req;
        size_t os_bytes;
        size_t use_bytes;
        size_t free_bytes;
        size_t overhead;
        double util;

        r = next_random(&rng);
        req = (r % 4096u) + 1u;

        req_sizes[i] = req;
        ptrs[i] = t_malloc((size_t)req);

        os_bytes = tdmm_bytes_from_os();
        use_bytes = tdmm_bytes_in_use();
        free_bytes = tdmm_bytes_free_payload();

        overhead = 0;
        if (os_bytes >= use_bytes + free_bytes)
        {
            overhead = os_bytes - use_bytes - free_bytes;
        }

        util = 0.0;
        if (os_bytes != 0)
        {
            util = (double)use_bytes / (double)os_bytes;
        }

        fprintf(csv, "%d,alloc,%" PRIu32 ",%zu,%zu,%.6f,%zu,%zu\n",
                i, req, use_bytes, os_bytes, util, free_bytes, overhead);
    }

    for (i = 0; i < n; i += 2)
    {
        size_t os_bytes;
        size_t use_bytes;
        size_t free_bytes;
        size_t overhead;
        double util;

        t_free(ptrs[i]);
        ptrs[i] = NULL;

        os_bytes = tdmm_bytes_from_os();
        use_bytes = tdmm_bytes_in_use();
        free_bytes = tdmm_bytes_free_payload();

        overhead = 0;
        if (os_bytes >= use_bytes + free_bytes)
        {
            overhead = os_bytes - use_bytes - free_bytes;
        }

        util = 0.0;
        if (os_bytes != 0)
        {
            util = (double)use_bytes / (double)os_bytes;
        }

        fprintf(csv, "%d,free,%" PRIu32 ",%zu,%zu,%.6f,%zu,%zu\n",
                n + i, req_sizes[i], use_bytes, os_bytes, util, free_bytes, overhead);
    }

    for (i = 0; i < n; i += 2)
    {
        uint32_t r;
        uint32_t req;
        size_t os_bytes;
        size_t use_bytes;
        size_t free_bytes;
        size_t overhead;
        double util;

        r = next_random(&rng);
        req = (r % 8192u) + 1u;

        req_sizes[i] = req;
        ptrs[i] = t_malloc((size_t)req);

        os_bytes = tdmm_bytes_from_os();
        use_bytes = tdmm_bytes_in_use();
        free_bytes = tdmm_bytes_free_payload();

        overhead = 0;
        if (os_bytes >= use_bytes + free_bytes)
        {
            overhead = os_bytes - use_bytes - free_bytes;
        }

        util = 0.0;
        if (os_bytes != 0)
        {
            util = (double)use_bytes / (double)os_bytes;
        }

        fprintf(csv, "%d,alloc2,%" PRIu32 ",%zu,%zu,%.6f,%zu,%zu\n",
                (2 * n) + i, req, use_bytes, os_bytes, util, free_bytes, overhead);
    }

    for (i = 0; i < n; i++)
    {
        size_t os_bytes;
        size_t use_bytes;
        size_t free_bytes;
        size_t overhead;
        double util;

        t_free(ptrs[i]);
        ptrs[i] = NULL;

        os_bytes = tdmm_bytes_from_os();
        use_bytes = tdmm_bytes_in_use();
        free_bytes = tdmm_bytes_free_payload();

        overhead = 0;
        if (os_bytes >= use_bytes + free_bytes)
        {
            overhead = os_bytes - use_bytes - free_bytes;
        }

        util = 0.0;
        if (os_bytes != 0)
        {
            util = (double)use_bytes / (double)os_bytes;
        }

        fprintf(csv, "%d,free_all,%" PRIu32 ",%zu,%zu,%.6f,%zu,%zu\n",
                (3 * n) + i, req_sizes[i], use_bytes, os_bytes, util, free_bytes, overhead);
    }

    fclose(csv);

    printf("[util] wrote %s\n", path);
}

static void write_speed_csv(alloc_strat_e strategy)
{
    FILE *csv;
    char path[128];

    size_t size;
    int reps;

    t_init(strategy);

    snprintf(path, sizeof(path), "speed_%s.csv", strategy_name(strategy));
    csv = fopen(path, "w");
    if (csv == NULL)
    {
        printf("[speed] could not open %s\n", path);
        return;
    }

    fprintf(csv, "size_bytes,reps,avg_malloc_ns,avg_free_ns\n");

    size = 1;
    while (size <= (8u * 1024u * 1024u))
    {
        uint64_t t0;
        uint64_t t1;
        uint64_t t2;

        double avg_malloc;
        double avg_free;

        void **ptrs;
        int i;

        reps = 2000;
        if (size >= 1024u)
        {
            reps = 1000;
        }
        if (size >= (64u * 1024u))
        {
            reps = 300;
        }
        if (size >= (1024u * 1024u))
        {
            reps = 80;
        }
        if (size >= (4u * 1024u * 1024u))
        {
            reps = 30;
        }

        ptrs = (void **)t_malloc((size_t)reps * sizeof(void *));
        if (ptrs == NULL)
        {
            printf("[speed] internal ptr array alloc failed\n");
            fclose(csv);
            return;
        }

        t0 = now_nanos();
        for (i = 0; i < reps; i++)
        {
            ptrs[i] = t_malloc(size);
        }
        t1 = now_nanos();

        for (i = 0; i < reps; i++)
        {
            t_free(ptrs[i]);
        }
        t2 = now_nanos();

        avg_malloc = (double)(t1 - t0) / (double)reps;
        avg_free = (double)(t2 - t1) / (double)reps;

        fprintf(csv, "%zu,%d,%.2f,%.2f\n", size, reps, avg_malloc, avg_free);

        t_free(ptrs);

        size = size * 2u;
    }

    fclose(csv);
    printf("[speed] wrote %s\n", path);
}

static void run_all_metrics_for(alloc_strat_e strategy)
{
    uint64_t start;
    uint64_t end;

    start = now_nanos();

    write_utilization_csv(strategy);
    write_speed_csv(strategy);

    end = now_nanos();

    printf("[summary] %s\n", strategy_name(strategy));
    printf("  total_time_s: %.3f\n", (double)(end - start) / 1e9);
    printf("  bytes_from_os: %zu\n", tdmm_bytes_from_os());
    printf("  peak_in_use:   %zu\n", tdmm_peak_bytes_in_use());

    if (tdmm_bytes_from_os() != 0)
    {
        printf("  peak_util:     %.4f\n", (double)tdmm_peak_bytes_in_use() / (double)tdmm_bytes_from_os());
    }

    printf("\n");
}

int main(void)
{
    int unit_fail;

    unit_fail = unit_tests();

    run_all_metrics_for(FIRST_FIT);
    run_all_metrics_for(BEST_FIT);
    run_all_metrics_for(WORST_FIT);

    if (unit_fail != 0)
    {
        return 1;
    }

    return 0;
}