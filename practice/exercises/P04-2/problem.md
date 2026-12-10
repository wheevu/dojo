# Feed a line buffer in chunks

Implement `LineBuffer::feed` so a line can arrive in several chunks.
Return every complete line and keep the unfinished tail.
`flush` returns the remaining tail.
The main harness is fixed. Submit the complete program.
