#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <errno.h>

#define MAX_GENERATED_CENTS 10000

static int read_number(const char *text, long minimum, long maximum, int *value)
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

int main(int argc, char *argv[])
{
    int accounts, count, seed;

    if (argc != 4 ||
        !read_number(argv[1], 1, RAND_MAX, &accounts) ||
        !read_number(argv[2], 1, INT_MAX, &count) ||
        !read_number(argv[3], 0, INT_MAX, &seed)) {
        fprintf(stderr, "Usage: %s accounts transaction_count seed\n", argv[0]);
        fprintf(stderr, "Accounts: 1 to %d. Count: 1 to %d. Seed: 0 to %d.\n",
                RAND_MAX, INT_MAX, INT_MAX);
        return EXIT_FAILURE;
    }

    srand((unsigned int)seed);
    printf("%d %d\n", accounts, count);

    for (int i = 0; i < count; i++) {
        int account = rand() % accounts;
        char type = rand() % 2 == 0 ? 'C' : 'D';
        int amount = rand() % MAX_GENERATED_CENTS + 1;

        if (printf("%d %c %d\n", account, type, amount) < 0) {
            fprintf(stderr, "Could not write transactions.\n");
            return EXIT_FAILURE;
        }
    }

    if (fflush(stdout) == EOF) {
        fprintf(stderr, "Could not finish writing transactions.\n");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
