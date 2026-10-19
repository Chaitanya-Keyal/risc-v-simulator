#include "functional_units.h"

#include <stdlib.h>
#include <string.h>

void functional_units_default(FuncUnitConfig units[NUM_UNITS]) {
    units[UNIT_INT] = (FuncUnitConfig){"int", 1, true};
    units[UNIT_FP_ADD] = (FuncUnitConfig){"fpadd", 4, true};
    units[UNIT_MUL] = (FuncUnitConfig){"mul", 7, true};
    units[UNIT_DIV] = (FuncUnitConfig){"div", 25, false};
}

bool functional_units_parse(FuncUnitConfig units[NUM_UNITS], const char* spec) {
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
