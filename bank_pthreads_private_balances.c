#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <time.h>

#define MAX_AMOUNT_CENTS 1000000
#define MAX_THREADS 256
#define RUNS 5
#define BALANCE_ALIGNMENT 64

struct transaction {
    int account;
    char type;
    int amount;
};

static int read_number(const char *text, int minimum, int maximum, int *value)
{
    char *end;
    errno = 0;
    long number = strtol(text, &end, 10);

    if (errno || end == text || *end != '\0' ||
        number < minimum || number > maximum) {
        return 0;
    }
    *value = (int)number;
    return 1;
}

static struct transaction *read_transactions(FILE *file, int *accounts, int *count)
{
    char line[128], first[32], second[32], third[32], extra;

    if (!fgets(line, sizeof line, file) || !strchr(line, '\n') ||
        sscanf(line, "%31s %31s %c", first, second, &extra) != 2 ||
        !read_number(first, 1, INT_MAX, accounts) ||
        !read_number(second, 1, INT_MAX, count)) {
        fprintf(stderr, "Invalid transaction file header.\n");
        return NULL;
    }

    if ((size_t)*count > (size_t)-1 / sizeof(struct transaction)) {
        fprintf(stderr, "Too many transactions.\n");
        return NULL;
    }
    struct transaction *transactions = malloc((size_t)*count * sizeof *transactions);
    if (!transactions) {
        fprintf(stderr, "Could not allocate transaction array.\n");
        return NULL;
    }

    //AI-Assisted Reads each transaction into memory before the timer starts
    for (int i = 0; i < *count; i++) {
        if (!fgets(line, sizeof line, file) || (!strchr(line, '\n') && !feof(file)) ||
            sscanf(line, "%31s %31s %31s %c", first, second, third, &extra) != 3 ||
            !read_number(first, 0, *accounts - 1, &transactions[i].account) ||
            (strcmp(second, "C") != 0 && strcmp(second, "D") != 0) ||
            !read_number(third, 1, MAX_AMOUNT_CENTS, &transactions[i].amount)) {
            fprintf(stderr, "Invalid transaction on line %lld.\n", (long long)i + 2);
            free(transactions);
            return NULL;
        }
        transactions[i].type = second[0];
    }

    if (fscanf(file, " %c", &extra) == 1 || ferror(file)) {
        fprintf(stderr, "Unexpected data after transactions or file read error.\n");
        free(transactions);
        return NULL;
    }
    return transactions;
}

static void apply_transaction(struct transaction transaction, long long balances[])
{
    if (transaction.type == 'C') {
        balances[transaction.account] += transaction.amount;
    } else {
        balances[transaction.account] -= transaction.amount;
    }
}

static void process_sequential(const struct transaction transactions[], int count,
                               long long balances[])
{
    for (int i = 0; i < count; i++) {
        apply_transaction(transactions[i], balances);
    }
}

static double wall_time(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return now.tv_sec + now.tv_nsec / 1e9;
}

static void check_thread(int error, const char *operation)
{
    if (error != 0) {
        fprintf(stderr, "%s: %s\n", operation, strerror(error));
        exit(EXIT_FAILURE);
    }
}

struct job {
    const struct transaction *transactions;
    long long *balances;
    int count;
};

static void *worker(void *arg)
{
    const struct job *job = arg;
    process_sequential(job->transactions, job->count, job->balances);
    return NULL;
}

static long long *worker_balances(void *storage, size_t stride, int worker_id)
{
    return (long long *)((unsigned char *)storage + stride * (size_t)worker_id);
}

static void process_posix(const struct transaction transactions[], int count,
                          long long balances[], int accounts, int workers,
                          void *local_balances, size_t stride)
{
    pthread_t threads[MAX_THREADS];
    struct job jobs[MAX_THREADS];
    int chunk_size = count / workers;
    int remainder = count % workers;
    int offset = 0;

    memset(local_balances, 0, stride * (size_t)workers);
    for (int i = 0; i < workers; ++i) {
        int chunk_count = chunk_size + (i < remainder);
        jobs[i] = (struct job){
            transactions + offset, worker_balances(local_balances, stride, i), chunk_count
        };
        check_thread(pthread_create(&threads[i], NULL, worker, &jobs[i]), "pthread_create");
        offset += chunk_count;
    }

    for (int i = 0; i < workers; ++i) {
        check_thread(pthread_join(threads[i], NULL), "pthread_join");
    }
    for (int i = 0; i < workers; ++i) {
        const long long *partial = worker_balances(local_balances, stride, i);
        for (int account = 0; account < accounts; ++account) {
            balances[account] += partial[account];
        }
    }
}

int main(int argc, char *argv[])
{
    int accounts, count, threads;
    if (argc < 2) {
        fprintf(stderr, "Usage: %s transactions.txt [thread_count ...]\n", argv[0]);
        return EXIT_FAILURE;
    }

    for (int i = 2; i < argc; i++) {
        if (!read_number(argv[i], 1, MAX_THREADS, &threads)) {
            fprintf(stderr, "Thread counts must be between 1 and %d.\n", MAX_THREADS);
            return EXIT_FAILURE;
        }
    }

    FILE *file = fopen(argv[1], "r");
    if (!file) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }
    struct transaction *transactions = read_transactions(file, &accounts, &count);
    fclose(file);
    if (!transactions) {
        return EXIT_FAILURE;
    }

    long long *expected = calloc((size_t)accounts, sizeof *expected);
    long long *balances = calloc((size_t)accounts, sizeof *balances);
    if (!expected || !balances) {
        fprintf(stderr, "Could not allocate balance arrays.\n");
        free(transactions);
        free(expected);
        free(balances);
        return EXIT_FAILURE;
    }

    double sequential_total = 0.0;
    size_t balance_bytes = (size_t)accounts * sizeof *balances;

    if (balance_bytes > SIZE_MAX - (BALANCE_ALIGNMENT - 1)) {
        fprintf(stderr, "Too many accounts for private balance arrays.\n");
        free(transactions);
        free(expected);
        free(balances);
        return EXIT_FAILURE;
    }
    size_t stride = (balance_bytes + BALANCE_ALIGNMENT - 1) & ~(size_t)(BALANCE_ALIGNMENT - 1);

    for (int run = 0; run < RUNS; run++) {
        memset(expected, 0, balance_bytes);
        double start = wall_time();
        process_sequential(transactions, count, expected);
        sequential_total += wall_time() - start;
    }

    printf("%d accounts, %d transactions, %d timed runs per configuration\n",
           accounts, count, RUNS);
    printf("Sequential mean: %.9f seconds\n", sequential_total / RUNS);
    printf("Requested  Actual  Mean seconds    Speedup   Correctness\n");

    int default_threads[] = {1, 2, 4, 8};
    int configurations = argc > 2 ? argc - 2 : 4;
    int status = EXIT_SUCCESS;

    for (int i = 0; i < configurations; i++) {
        threads = argc > 2 ? atoi(argv[i + 2]) : default_threads[i];
        if (stride > SIZE_MAX / (size_t)threads) {
            fprintf(stderr, "Too many accounts or workers for private balance arrays.\n");
            status = EXIT_FAILURE;
            break;
        }
        void *local_balances;
        int allocation_error = posix_memalign(&local_balances, BALANCE_ALIGNMENT,
                                              stride * (size_t)threads);
        if (allocation_error != 0) {
            fprintf(stderr, "Allocate private balances: %s\n", strerror(allocation_error));
            status = EXIT_FAILURE;
            break;
        }
        double parallel_total = 0.0;
        int actual_threads = 0;
        int correct = 1;

        for (int run = 0; run < RUNS; run++) {
            memset(balances, 0, balance_bytes);
            double start = wall_time();
            process_posix(transactions, count, balances, accounts, threads,
                          local_balances, stride);
            actual_threads = threads;
            parallel_total += wall_time() - start;

            for (int account = 0; account < accounts; account++) {
                if (balances[account] != expected[account]) {
                    fprintf(stderr, "Account %d: expected %lld cents, got %lld cents.\n",
                            account, expected[account], balances[account]);
                    correct = 0;
                    break;
                }
            }
            if (!correct) {
                status = EXIT_FAILURE;
                break;
            }
        }

        free(local_balances);

        if (correct && parallel_total > 0.0 && sequential_total > 0.0) {
            printf("%9d %7d %13.9f %10.3fx   PASS\n", threads, actual_threads,
                   parallel_total / RUNS, sequential_total / parallel_total);
        } else {
            printf("%9d %7d %13s %11s   %s\n", threads, actual_threads,
                   "n/a", "n/a", correct ? "PASS" : "FAIL");
        }
    }

    free(transactions);
    free(expected);
    free(balances);
    return status;
}
