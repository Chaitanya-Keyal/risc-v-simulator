# Goldens for the course's test recipe

The course's sample tests are installed into a lab folder by copying the
programs into `tests/` and their goldens (the reference simulator's output
for each run, `<program>.<run>.out`) into this folder:

```bash
cp sample_tests/lab3_hazards/*.s         tests/
cp sample_tests/lab3_hazards/expected/*  tests/expected/
make && make test
```

`make test` then runs every `tests/*.s` and checks each program's `# RUN:`
lines against the goldens here (`tests/check_reference.py --dir tests`).
The course's own samples, for all five labs, are already in
`tests/reference/` and checked by `make check`.
