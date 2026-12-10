# Free the buffer on every exit

Repair the program so the allocation is released when `Buffer` is destroyed.
The expected output is:

```text
value 7
early
free
```

Submit the complete program.
