# Real QEMU scheduler benchmark

60 boots: five policies, four scenarios, three repeats. QEMU 4.1.1 virt, single hart, -icount shift=3; simulated time, not host wall time.
rdtime = 10 MHz; times below are milliseconds, decision cost is microseconds. CPU interval includes kernel services and dispatch-to-switch accounting.
Fairness is weighted Jain of CPU intervals from creation through the first worker completion, before any worker has left the comparison.
Decision cost includes lightweight observer bookkeeping; excludes switch.S, satp/TLB work and printed diagnostics.

|Policy|Scenario|Wait ms|Response ms|Turnaround ms|Weighted Jain|Decision us|
|---|---|---:|---:|---:|---:|---:|
|rr|cpu_equal|460.201|71.550|614.560|1.000|10.230|
|rr|different_lengths|178.172|71.549|284.478|0.915|9.567|
|rr|weighted|1827.688|71.550|2443.385|0.654|11.389|
|rr|mixed_yield|430.074|53.913|622.929|0.901|10.968|
|stride|cpu_equal|460.232|71.551|614.591|1.000|10.952|
|stride|different_lengths|178.196|71.549|284.502|0.915|10.132|
|stride|weighted|1309.195|71.550|1924.891|0.991|12.036|
|stride|mixed_yield|430.115|53.914|622.972|0.901|11.690|
|fifo|cpu_equal|234.918|234.918|389.239|0.250|7.537|
|fifo|different_lengths|234.917|234.917|341.196|0.250|7.537|
|fifo|weighted|926.757|926.757|1542.303|0.250|7.537|
|fifo|mixed_yield|581.584|89.257|774.398|0.736|10.475|
|sjf|cpu_equal|234.920|234.920|389.242|0.250|7.575|
|sjf|different_lengths|234.918|234.918|341.198|0.250|7.600|
|sjf|weighted|926.762|926.762|1542.311|0.250|7.575|
|sjf|mixed_yield|312.285|118.764|505.098|0.500|10.469|
|cfs|cpu_equal|454.579|26.532|609.006|0.998|11.095|
|cfs|different_lengths|145.702|26.531|252.018|0.967|9.800|
|cfs|weighted|1250.274|44.039|1866.107|0.999|11.758|
|cfs|mixed_yield|339.292|23.902|532.175|0.995|11.175|

CSV files contain per-process observations and sample standard deviations; no missing run is imputed.
priority.csv uses normal QEMU time (no -icount); the official program checks time only once per 4000 loop batches, so finite-run ratios have sampling/startup bias.
mixed_yield is voluntary yielding between CPU bursts, not actual disk/network I/O. SJF learns bursts; it does not know future job lengths.
