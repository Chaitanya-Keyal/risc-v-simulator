#include "functional_units.h"

#include <stdlib.h>
#include <string.h>

/* Lab sheet 5's pipeline: every instruction, FP and M included, spends one
 * cycle in EX. */
void functional_units_default(FuncUnitConfig units[NUM_UNITS]) {
    units[UNIT_INT] = (FuncUnitConfig){"int", 1, true};
    units[UNIT_FP_ADD] = (FuncUnitConfig){"fpadd", 1, true};
    units[UNIT_MUL] = (FuncUnitConfig){"mul", 1, true};
    units[UNIT_DIV] = (FuncUnitConfig){"div", 1, false};
}

/* Hennessy & Patterson, Appendix C: FP add 4 cycles, multiply 7, both
 * pipelined; divide 25, not pipelined. */
static void functional_units_hp(FuncUnitConfig units[NUM_UNITS]) {
    units[UNIT_FP_ADD].latency = 4;
    units[UNIT_MUL].latency = 7;
    units[UNIT_DIV].latency = 25;
}

bool functional_units_parse(FuncUnitConfig units[NUM_UNITS], const char* spec) {
    if (strcmp(spec, "hp") == 0) {
        functional_units_hp(units);
        return true;
    }
    char buf[256];
    if (strlen(spec) >= sizeof(buf)) return false;
    strcpy(buf, spec);
    for (char* item = strtok(buf, ","); item; item = strtok(NULL, ",")) {
        char* eq = strchr(item, '=');
        if (!eq) return false;
        *eq = '\0';
        char* end;
        long latency = strtol(eq + 1, &end, 10);
        if (*end != '\0' || latency < 1 || latency > MAX_LATENCY) return false;
        bool found = false;
        for (int u = 0; u < NUM_UNITS; u++) {
            if (strcmp(item, units[u].name) == 0) {
                units[u].latency = (unsigned)latency;
                found = true;
            }
        }
        if (!found) return false;
    }
    return true;
}
