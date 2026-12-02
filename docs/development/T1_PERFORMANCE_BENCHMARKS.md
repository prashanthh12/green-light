# T1 — Performance Benchmark Report

## Overview

Project: The Greenlight

Phase: T1 — Performance Benchmark Prototype

Status: In Progress

## Hardware Configuration

| Component | Specification |
|---|---|
| CPU | Intel Core i5-11400F |
| GPU | NVIDIA GTX 1650 |
| RAM | Verify installed capacity |
| Storage | SSD |
| Operating System | Windows |
| Architecture | x86_64 |

## Software Configuration

| Tool | Version |
|---|---|
| MSVC | TODO |
| SCons | TODO |
| C++ Standard | C++20 |
| Optimization | /O2 |

## T1.1 — Baseline C++ Benchmark

### Objective

Establish a reusable native benchmark runner and measure a synthetic revenue calculation workload.

### Benchmark Configuration

| Parameter | Value |
|---|---|
| Benchmark version | 0.1.0 |
| Benchmark date | December 2, 2026 |
| Workload | Synthetic revenue calculation |
| Timer | std::chrono::steady_clock |
| Warm-up executions | 3 |
| Measured samples | 11 per dataset |
| Input generation | Excluded from timing |
| Input type | uint32_t |
| Revenue accumulator | uint64_t |
| Time complexity | O(n) |
| Auxiliary space complexity | O(1) |

### Results

| Records | Min (µs) | Median (µs) | Max (µs) | Records/sec | Correctness |
|---:|---:|---:|---:|---:|---|
| 1,000 | 0.397 | 0.397 | 0.514 | 2520161290.323 | PASS |
| 10,000 | 3.912 | 4.610 | 6.560 | 2169197396.963 | PASS |
| 100,000 | 38.570 | 38.580 | 38.820 | 2592016588.906 | PASS |
| 1,000,000 | 385.600 | 385.700 | 610.400 | 2592688618.097 | PASS |

### Median Execution Time in Milliseconds

| Records | Median (ms) |
|---:|---:|
| 1,000 | 0.000397 |
| 10,000 | 0.004610 |
| 100,000 | 0.038580 |
| 1,000,000 | 0.385700 |

### Correctness Verification

| Records | Expected checksum | Result |
|---:|---:|---|
| 1,000 | 125125000 | PASS |
| 10,000 | 1251250000 | PASS |
| 100,000 | 12512500000 | PASS |
| 1,000,000 | 125125000000 | PASS |

Total workloads passed: 4/4

Correctness success rate: 100%

### Observations

#### Execution Time

The benchmark processed one million synthetic ticket sales records in a median execution time of 0.3857 milliseconds.

All four workloads completed successfully and returned their expected revenue checksums.

#### Scalability

The measured execution time increases approximately linearly with the number of records.

Increasing the dataset from 100,000 to 1,000,000 records increased median execution time by approximately 9.997 times.

The observed behaviour is consistent with O(n) time complexity.

#### Throughput

The benchmark achieved median throughputs ranging from approximately 2.16 billion to 2.60 billion records per second.

The highest measured median throughput was approximately 2.593 billion records per second for the one-million-record dataset.

#### Performance Stability

The 100,000-record workload demonstrated the lowest observed timing variation.

The one-million-record workload recorded a minimum execution time of 385.600 microseconds and a maximum execution time of 610.400 microseconds.

Further repeated executions and profiling are required to determine the causes of timing variation.

#### Performance Bottlenecks

No specific performance bottleneck has been established in the current synthetic workload.

Potential factors affecting future performance include:

- CPU cache capacity
- Memory bandwidth
- Dynamic memory allocation
- Complex entity relationships
- Database I/O
- NPC decision-making
- Godot and GDExtension communication overhead

#### Memory

The one-million-record dataset requires approximately 4 MB of raw input storage.

Actual process memory usage has not been measured.

### Limitations

- This benchmark measures synthetic arithmetic operations only.
- Full cinema simulation performance has not been established.
- SQLite operations are excluded.
- Godot rendering and UI overhead are excluded.
- Android performance has not been measured.
- Peak memory consumption has not been measured.
- Independent benchmark runs are required to verify reproducibility.

### Conclusion

The initial C++ benchmark infrastructure successfully executed all four workloads with correct results.

The measured performance establishes a preliminary Windows baseline for simple revenue calculation workloads.

The results support proceeding with more complex procedural entity generation benchmarks, but do not yet validate the performance of the complete simulation architecture.

### Acceptance Criteria

- [x] Benchmark executable compiles independently.
- [x] All four workloads execute successfully.
- [x] All correctness checks pass.
- [x] Minimum, median and maximum times are recorded.
- [x] Throughput is recorded.
- [ ] Hardware and compiler information is fully documented.
- [ ] Results are reproducible within reasonable variation across independent runs.

### T1.1 Status

Implementation: Completed

Correctness verification: Passed

Performance baseline: Recorded

Final reproducibility verification: Pending

## Upcoming Benchmarks

- [ ] T1.2 — Procedural entity generation
- [ ] T1.3 — Autonomous studio simulation
- [ ] T1.4 — SQLite insertion and queries
- [ ] T1.5 — SQLite transactions
- [ ] T1.6 — Ticket booking simulation
- [ ] T1.7 — Box office calculation
- [ ] T1.8 — Godot dashboard performance
- [ ] T1.9 — Windows vs Android performance
- [ ] T1.10 — Optimization and final report