CC      := gcc
# -frounding-math: the F extension changes the host rounding mode at run
# time, so the compiler must not fold or reorder floating-point operations.
# -Wno-missing-field-initializers: registry tables leave optional trailing
# fields of InstructionHandler zero on purpose.
CFLAGS  := -std=c11 -Wall -Wextra -Wno-missing-field-initializers -O2 -g \
           -frounding-math -I. -Icore -Iisa -Iassembler -Iui -Ipipeline
LDLIBS  := -lm

BIN := rvsim

SRCS := \
	core/cpu_state.c \
	core/memory.c \
	core/isa_registry.c \
	core/decoder.c \
	core/exec.c \
	core/executor.c \
	core/csr.c \
	core/disasm.c \
	core/float_text.c \
	isa/rv32i_base.c \
	isa/rv32m.c \
	isa/rv32f.c \
	isa/zicsr.c \
	isa/syscalls.c \
	assembler/assembler.c \
	assembler/asm_lex.c \
	assembler/asm_instr.c \
	pipeline/pipeline_state.c \
	pipeline/pipeline_stages.c \
	pipeline/pipeline_diagram.c \
	pipeline/functional_units.c \
	pipeline/hazard_common.c \
	pipeline/hazard_none.c \
	pipeline/hazard_naive.c \
	pipeline/hazard_forwarding.c \
	pipeline/branch_predictor.c \
	pipeline/branch_predictor_static.c \
	pipeline/branch_predictor_1bit.c \
	pipeline/branch_predictor_2bit.c \
	pipeline/branch_predictor_gshare.c \
	ui/cli_display.c \
	machine.c \
	main.c

OBJS := $(SRCS:.c=.o)
DEPS := $(OBJS:.o=.d)
HDRS := $(wildcard *.h */*.h)

.PHONY: all clean run memcheck test check fuzz format format-check dist

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)

# -MMD -MP: also write a .d file listing the headers each object depends on
%.o: %.c
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

-include $(DEPS)

# Example: make run PROG=tests/sample1_sum_loop.s
run: $(BIN)
	./$(BIN) $(PROG) --batch

# Requires valgrind installed. Example: make memcheck PROG=tests/sample1_sum_loop.s
memcheck: $(BIN)
	valgrind --error-exitcode=1 --leak-check=full ./$(BIN) $(PROG) --batch

# Runs every .s file directly under tests/ in batch mode (smoke test), then
# compares any of them that have "# RUN:" lines with their goldens in
# tests/expected/ (the course's install recipe for its sample tests).
test: $(BIN)
	@for f in tests/*.s; do \
		echo "=== $$f ==="; \
		./$(BIN) "$$f" --batch </dev/null || exit 1; \
		echo; \
	done
	@if [ -d tests/expected ]; then python3 tests/check_reference.py --dir tests; fi

# The full regression suite: every program under tests/programs/, checked
# against its expected results under every execution model, debugger
# breakpoints, which must stop every model in the same state, command-line
# behaviour, and the course's sample tests against the reference
# implementation's goldens (tests/reference/).
check: $(BIN)
	python3 tests/run_tests.py
	python3 tests/check_repl.py
	python3 tests/check_cli.py
	python3 tests/check_reference.py

# Random programs, compared across all models (and against RARS if present).
fuzz: $(BIN)
	python3 tests/fuzz.py --count 200

format:
	clang-format -i $(SRCS) $(HDRS)
	ruff format tests

format-check:
	clang-format --dry-run --Werror $(SRCS) $(HDRS)
	ruff format --check tests

# Submission tarball: every file tracked by git at HEAD (sources, tests,
# docs), without build outputs.
dist:
	git archive --format=tar.gz --prefix=risc-v-simulator/ \
	    -o risc-v-simulator.tar.gz HEAD

clean:
	rm -f $(OBJS) $(DEPS) $(BIN)
