CC      := gcc
# -frounding-math: the F extension changes the FPU rounding mode at run
# time (fesetround); this stops the compiler assuming round-to-nearest.
CFLAGS  := -std=c11 -Wall -Wextra -g -O0 -MMD -MP -frounding-math \
           -Icore -Iisa -Iassembler -Iui -Ipipeline
LDFLAGS := -lm

BIN := rvsim

SRCS := \
	core/cpu_state.c \
	core/memory.c \
	core/isa_registry.c \
	core/decoder.c \
	core/executor.c \
	core/sim_engine.c \
	pipeline/control.c \
	pipeline/pipeline.c \
	pipeline/hazard.c \
	pipeline/hazard_none.c \
	pipeline/hazard_stall.c \
	pipeline/hazard_forward.c \
	pipeline/branch_predictor.c \
	pipeline/bp_static.c \
	pipeline/bp_dynamic.c \
	isa/rv32i_base.c \
	isa/rv32m.c \
	isa/rv32f.c \
	isa/zicsr.c \
	assembler/assembler.c \
	ui/cli_display.c \
	main.c

OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)

.PHONY: all clean run memcheck

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

# Example: make run PROG=../sample.s
run: $(BIN)
	./$(BIN) $(PROG) --batch

# Requires valgrind installed. Example: make memcheck PROG=../sample.s
memcheck: $(BIN)
	valgrind --error-exitcode=1 --leak-check=full ./$(BIN) $(PROG) --batch

clean:
	rm -f $(OBJS) $(DEPS) $(BIN)

# ---------------------------------------------------------------------
# Checks and packaging (not needed to build; see RUNNING.md)
# ---------------------------------------------------------------------

.PHONY: check fuzz submission

# Everything that must pass before a submission (under half a minute).
check: $(BIN)
	python3 tests/run_tests.py
	python3 tests/check_fp.py
	python3 tests/check_reference.py
	python3 tests/check_evaluator.py

# Random programs under every model. Example: make fuzz COUNT=2000 SEED=7
COUNT ?= 500
SEED  ?= 1
fuzz: $(BIN)
	python3 tests/fuzz.py --count $(COUNT) --seed $(SEED)

# The zip to submit: Final_<ID1>_<ID2>.zip, holding one folder of that name
# with this Makefile at its top. It is made from the last commit (commit
# first), without the course's own files, and then graded by the course's
# evaluator exactly as the final evaluation does it.
# Example: make submission ID1=<student id 1> ID2=<student id 2>
SUBMISSION = Final_$(ID1)_$(ID2)
submission:
	@test -n "$(ID1)" -a -n "$(ID2)" || \
	    { echo "usage: make submission ID1=<student id 1> ID2=<student id 2>"; exit 1; }
	@test -z "$$(git status --porcelain)" || \
	    { echo "error: the zip is made from the last commit, and these changes are not in it:"; \
	      git status --short; echo "commit them (or remove them) first"; exit 1; }
	rm -f $(SUBMISSION).zip
	git archive --format=zip --prefix=$(SUBMISSION)/ -o $(SUBMISSION).zip HEAD -- . \
	    ':(exclude)tests/evaluator' ':(exclude)docs/handout'
	@out=$$(cd tests/evaluator && \
	    python3 evaluate.py ../../$(SUBMISSION).zip sample.s sample.txt --verbose); \
	    echo "$$out"; \
	    echo "$$out" | grep -q "register state match= 100% ,counter match = 100%" || \
	    { echo "error: $(SUBMISSION).zip does not get full marks on the sample"; exit 1; }
	@echo "$(SUBMISSION).zip is ready to submit"

-include $(DEPS)
