# CSCI 4060 Performance Report

The bank transaction simulator benchmarks one sequential implementation and three implementations that use POSIX threads. On 100 million transactions, private balance arrays with eight workers averaged **26.98 ms**, a **2.73× speedup** over the standalone sequential baseline of **73.74 ms**. 

## Implementations

| Implementation | How balances are updated |
| --- | --- |
| [Sequential](bank_sequential.c) | One thread applies every credit and debit in input order. |
| [Private balance arrays](bank_pthreads_private_balances.c) | Each worker processes a contiguous chunk of transactions into its own balance array. The main thread adds the arrays together after joining the workers. |
| [Per-account spinlocks](bank_pthreads_spinlock.c) | Each worker repeatedly tries to acquire the lock for the account it is updating. |
| [Per-account mutexes](bank_pthreads_mutex.c) | Each worker acquires and releases a POSIX mutex for the account it is updating. |

## Benchmark setup

All four programs ran in one session on the same Windows PC using Ubuntu under WSL. The input contained 100 million transactions across 1,000 accounts, generated with seed `42`. Each transaction was a credit or debit of 1 to 10,000 cents. Every transaction was applied, so balances could go negative.

Each result is the mean of five runs. Timings exclude file loading. It counts thread creation, joining, and the final merge where applicable.

## Results

The standalone sequential baseline averaged **73.74 ms**. Threaded runtimes are shown in milliseconds.

| Workers | Private balance arrays | Per-account spinlocks | Per-account mutexes |
| ---: |-----------------------:| ---: | ---: |
| 1 |                  74.79 | 229.34 | 582.53 |
| 2 |                  41.03 | 795.36 | 848.67 |
| 4 |                  29.19 | 933.94 | 647.80 |
| 8 |                  26.98 | 1,363.01 | 905.87 |
| 16 |                  27.23 | 1,156.20 | 655.05 |

### Correctness

Every threaded run matched its sequential reference for all 1,000 accounts. The standalone sequential output also matched the saved reference balances from the benchmark. The final bank total was **64,142,108 cents ($641,421.08)**.

### Analysis

Both per-account locking approaches let workers update different accounts concurrently, but both acquire a lock for every transaction. Spinlocks were faster than mutexes with one and two workers. Mutexes were faster at four, eight, and sixteen workers.

Private arrays remove locking from the transaction loop. The workers update their own balances and merge once at the end. This implementation beat sequential with two or more workers. Eight workers gave the best measured result, and sixteen did not improve on it.

## Reproduce the benchmark

Build the programs with GCC.

```sh
gcc -O2 bank_sequential.c -o bank_sequential
gcc -O2 -pthread bank_pthreads_spinlock.c -o bank_pthreads_spinlock
gcc -O2 -pthread bank_pthreads_mutex.c -o bank_pthreads_mutex
gcc -O2 -pthread bank_pthreads_private_balances.c -o bank_pthreads_private_balances
```

Generate `transactions.txt`

```sh
./generate_txn 1000 100000000 42 > transactions.txt
```

Run the four implementations on the same input.

```sh
./bank_sequential transactions.txt
./bank_pthreads_spinlock transactions.txt 1 2 4 8 16
./bank_pthreads_mutex transactions.txt 1 2 4 8 16
./bank_pthreads_private_balances transactions.txt 1 2 4 8 16
```
