# Both resources close when the constructor throws

Repair `Pair` so both resources are released when its constructor throws.
The expected output is:

```text
open A
open B
close B
close A
caught
```

Submit the complete program.
