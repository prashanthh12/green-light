# T1 — Performance Benchmark Report

## Overview

Project: The Greenlight

Phase: T1 — Performance Benchmark Prototype

Status: In Progress

## Hardware Configuration

| Component        | Specification             |
| ---------------- | ------------------------- |
| CPU              | Intel Core i5-11400F      |
| GPU              | NVIDIA GTX 1650           |
| RAM              | Verify installed capacity |
| Storage          | SSD                       |
| Operating System | Windows                   |
| Architecture     | x86_64                    |

## Software Configuration

| Tool         | Version |
| ------------ | ------- |
| MSVC         | TODO    |
| SCons        | TODO    |
| C++ Standard | C++20   |
| Optimization | /O2     |

## T1.1 — Baseline C++ Benchmark

### Objective

Establish a reusable native benchmark runner and measure a synthetic revenue calculation workload.

### Results

|   Records |   Min (ms) | Median (ms) |   Max (ms) |    Records/sec | Correctness |
| --------: | ---------: | ----------: | ---------: | -------------: | ----------- |
|     1,000 |   0.397 us |    0.397 us |   0.514 us | 2520161290.323 | PASS        |
|    10,000 |   3.912 us |    4.610 us |   6.560 us | 2169197396.963 | PASS        |
|   100,000 |  38.570 us |   38.580 us |  38.820 us | 2592016588.906 | PASS        |
| 1,000,000 | 385.600 us |  385.700 us | 610.400 us | 2592688618.097 | PASS        |

### Observations

- Execution time: Pending
- Scalability: Pending
- Throughput: Pending
- Performance bottlenecks: Pending

### Acceptance Criteria

- [ ] Benchmark executable compiles independently.
- [ ] All four workloads execute successfully.
- [ ] All correctness checks pass.
- [ ] Minimum, median and maximum times are recorded.
- [ ] Throughput is recorded.
- [ ] Hardware and compiler information is documented.
- [ ] Results are reproducible within reasonable variation.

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
