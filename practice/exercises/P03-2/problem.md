# Drop the oldest on overflow

`push` always succeeds while the capacity is positive.
When the queue is full, evict the oldest value and increment `dropped()`.
The main harness is fixed. Submit the complete program.
