#include <stdlib.h>
#include <string.h>

#include "disasm.h"
#include "pipeline_state.h"

/*
 * The textbook pipeline diagram: one row per instruction (in fetch order),
 * one column per clock cycle, each cell naming the stage the instruction
 * was in. A stall shows up as the same stage repeated (ID ID EX ...), a
 * multi-cycle unit as EX repeated, and wrong-path instructions are marked
 * "squashed" at the end of their row.
 */

static const char* stage_label[NUM_STAGES] = {"IF", "ID", "EX", "MEM", "WB"};

void pipeline_enable_diagram(Pipeline* p) {
    if (!p->diagram) p->diagram = calloc(1, sizeof(*p->diagram));
}

void diagram_record(Pipeline* p, uint64_t seq, uint32_t pc, uint32_t raw,
                    StageId stage) {
    PipelineDiagram* d = p->diagram;
    if (!d || seq == 0 || seq > DIAGRAM_ROWS || p->cycle > DIAGRAM_CYCLES) {
        return;
    }
    int row = (int)seq - 1;
    if (row >= d->rows) d->rows = row + 1;
    d->pc[row] = pc;
    d->raw[row] = raw;
    d->stage[row][p->cycle - 1] = (uint8_t)(stage + 1);
}

void diagram_squash(Pipeline* p, uint64_t seq) {
    PipelineDiagram* d = p->diagram;
    if (d && seq >= 1 && seq <= DIAGRAM_ROWS) d->squashed[seq - 1] = true;
}

/* Prints a line without its trailing spaces. */
static void print_trimmed(FILE* out, char* line) {
    size_t len = strlen(line);
    while (len > 0 && line[len - 1] == ' ') line[--len] = '\0';
    fprintf(out, "%s\n", line);
}

void pipeline_print_diagram(const Pipeline* p, FILE* out) {
    const PipelineDiagram* d = p->diagram;
    if (!d || d->rows == 0) return;

    int last = 0; /* last cycle with anything to show */
    for (int r = 0; r < d->rows; r++) {
        for (int c = 0; c < DIAGRAM_CYCLES; c++) {
            if (d->stage[r][c] && c + 1 > last) last = c + 1;
        }
    }
    fprintf(
        out,
        "------------------------- pipeline diagram ------------------------"
        "\n");
    fprintf(out, "first %d instructions in fetch order, cycles 1-%d\n", d->rows,
            last);
    char line[34 + 4 * DIAGRAM_CYCLES + 16];
    int pos = snprintf(line, sizeof(line), "%-34s", "");
    for (int c = 1; c <= last; c++) {
        pos += snprintf(line + pos, sizeof(line) - pos, "%-4d", c);
    }
    print_trimmed(out, line);

    for (int r = 0; r < d->rows; r++) {
        char text[64];
        disasm_word(d->raw[r], d->pc[r], text, sizeof(text));
        pos = snprintf(line, sizeof(line), "%04x %-28.28s ", d->pc[r] & 0xFFFF,
                       text);
        for (int c = 0; c < last; c++) {
            uint8_t s = d->stage[r][c];
            pos += snprintf(line + pos, sizeof(line) - pos, "%-4s",
                            s ? stage_label[s - 1] : "");
        }
        if (d->squashed[r]) {
            /* drop the padding so the marker follows the last stage */
            while (pos > 0 && line[pos - 1] == ' ') line[--pos] = '\0';
            snprintf(line + pos, sizeof(line) - pos, "  squashed");
        }
        print_trimmed(out, line);
    }
}
