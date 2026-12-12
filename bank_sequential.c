#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <time.h>

#define MAX_AMOUNT_CENTS 1000000
#define RUNS 5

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

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s transactions.txt\n", argv[0]);
        return EXIT_FAILURE;
    }

    FILE *file = fopen(argv[1], "r");
    if (!file) {
        perror(argv[1]);
        return EXIT_FAILURE;
    }

    int accounts, count;
    struct transaction *transactions = read_transactions(file, &accounts, &count);
    fclose(file);
    if (!transactions) {
        return EXIT_FAILURE;
    }

    long long *balances = calloc((size_t)accounts, sizeof *balances);
    if (!balances) {
        perror("allocate account balances");
        free(transactions);
        return EXIT_FAILURE;
    }

    double total_seconds = 0.0;
    for (int run = 0; run < RUNS; ++run) {
        memset(balances, 0, (size_t)accounts * sizeof *balances);
        double start = wall_time();
        process_sequential(transactions, count, balances);
        total_seconds += wall_time() - start;
    }

    long long total_cents = 0;
    printf("Account ID   Final balance (cents)\n");
    for (int account = 0; account < accounts; ++account) {
        printf("%10d   %21lld\n", account, balances[account]);
        total_cents += balances[account];
    }

    free(balances);
    free(transactions);
    if (fflush(stdout) == EOF || ferror(stdout)) {
        fprintf(stderr, "Could not write final balances.\n");
        return EXIT_FAILURE;
    }

    fprintf(stderr, "%d accounts, %d transactions, %d timed runs\n",
            accounts, count, RUNS);
    fprintf(stderr, "Sequential mean: %.9f seconds\n", total_seconds / RUNS);
    fprintf(stderr, "Final total: %lld cents\n", total_cents);
    return EXIT_SUCCESS;
}
