# Validate key=value lines

Read lines until end of input.
A valid line has a non-empty key, one or more equals signs, and a non-empty value.
Print `ok key value` for a valid line and `bad line` for a malformed one.

Input:

```text
name=dojo
missing
=empty
key=
a=b=c
```

Output:

```text
ok name dojo
bad missing
bad =empty
bad key=
ok a b=c
```

Submit the complete program.
