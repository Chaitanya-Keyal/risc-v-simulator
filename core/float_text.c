#include "float_text.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Does the decimal mantissa*10^exp10 read back as exactly x? */
static bool reads_back_as(float x, long long mantissa, int exp10) {
    char text[48];
    snprintf(text, sizeof(text), "%llde%d", mantissa, exp10);
    return strtof(text, NULL) == x;
}

/* The p-digit decimal mantissa * 10^exp10 nearest to x that still reads
 * back as x. printf's %.*e gives the correctly rounded p-digit decimal, with
 * an exact tie going to the even digit -- exactly Java's choice. Only if that
 * one does not read back (next to a power of two the round-trip interval is
 * lopsided) are its two neighbours tried. Returns false if no p-digit
 * decimal reads back as x. */
static bool best_candidate(float x, int p, long long* mantissa_out,
                           int* exp10_out, double* error_out) {
    char text[48];
    snprintf(text, sizeof(text), "%.*e", p - 1, (double)x);
    /* text is "d.ddd...e+XX": collect the digits and the exponent */
    long long mantissa = 0;
    const char* s = text;
    for (; *s && *s != 'e'; s++) {
        if (*s >= '0' && *s <= '9') mantissa = mantissa * 10 + (*s - '0');
    }
    int exp10 = atoi(s + 1) - (p - 1); /* value = mantissa * 10^exp10 */

    double err = fabs((double)mantissa * pow(10, exp10) - (double)x);
    if (mantissa > 0 && reads_back_as(x, mantissa, exp10)) {
        *mantissa_out = mantissa;
        *exp10_out = exp10;
        *error_out = err;
        return true;
    }
    bool found = false; /* otherwise: the closer neighbour that reads back */
    for (long long delta = -1; delta <= 1; delta += 2) {
        long long m = mantissa + delta;
        if (m <= 0 || !reads_back_as(x, m, exp10)) continue;
        err = fabs((double)m * pow(10, exp10) - (double)x);
        if (!found || err < *error_out) {
            *mantissa_out = m;
            *exp10_out = exp10;
            *error_out = err;
            found = true;
        }
    }
    return found;
}

/* Shortest decimal digits for x > 0, chosen as Java does: among the
 * decimals of minimal length that read back as x, the one closest to x --
 * except that when one digit would do, two-digit decimals compete too
 * (so the smallest float prints as 1.4E-45, not 1.0E-45). On return digits
 * holds d1 d2 ... dn (no trailing zeros), x == d1.d2...dn * 10^(*point). */
static void shortest_digits(float x, char digits[24], int* point) {
    for (int p = 1; p <= 9; p++) {
        long long best;
        int exp10;
        double err;
        if (!best_candidate(x, p, &best, &exp10, &err)) continue;
        if (p == 1) {
            long long best2;
            int exp2;
            double err2;
            if (best_candidate(x, 2, &best2, &exp2, &err2) && err2 < err) {
                best = best2;
                exp10 = exp2;
            }
        }
        /* normalise: drop trailing zeros, then locate the decimal point */
        while (best % 10 == 0) {
            best /= 10;
            exp10++;
        }
        snprintf(digits, 24, "%lld", best);
        *point = exp10 + (int)strlen(digits) - 1;
        return;
    }
    /* unreachable: nine digits always identify a float */
    snprintf(digits, 24, "0");
    *point = 0;
}

void float_to_text(uint32_t bits, char* buf, size_t size) {
    float x;
    memcpy(&x, &bits, sizeof(x));
    const char* sign = (bits >> 31) ? "-" : "";
    if (isnan(x)) {
        snprintf(buf, size, "NaN");
        return;
    }
    if (isinf(x)) {
        snprintf(buf, size, "%sInfinity", sign);
        return;
    }
    if (x == 0) {
        snprintf(buf, size, "%s0.0", sign);
        return;
    }

    char digits[24];
    int point;
    shortest_digits(fabsf(x), digits, &point);
    int n = (int)strlen(digits);
    char body[64];

    if (point >= -3 && point < 7) {
        /* plain notation: integer part, '.', at least one fraction digit */
        int pos = 0;
        if (point < 0) {
            pos += snprintf(body + pos, sizeof(body) - pos, "0.");
            for (int i = 0; i < -point - 1; i++) body[pos++] = '0';
            snprintf(body + pos, sizeof(body) - pos, "%s", digits);
        } else {
            for (int i = 0; i <= point; i++) {
                body[pos++] = i < n ? digits[i] : '0';
            }
            body[pos++] = '.';
            if (n > point + 1) {
                snprintf(body + pos, sizeof(body) - pos, "%s",
                         digits + point + 1);
            } else {
                snprintf(body + pos, sizeof(body) - pos, "0");
            }
        }
    } else {
        /* scientific: d.ddd E exponent, again with at least one fraction digit
         */
        snprintf(body, sizeof(body), "%c.%sE%d", digits[0],
                 n > 1 ? digits + 1 : "0", point);
    }
    snprintf(buf, size, "%s%s", sign, body);
}
