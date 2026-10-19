#ifndef FLOAT_TEXT_H
#define FLOAT_TEXT_H

#include <stddef.h>
#include <stdint.h>

/* Formats the IEEE-754 single with bit pattern `bits` the way Java's
 * Float.toString does, which is what RARS's print-float syscall prints:
 * the shortest decimal that reads back as the same float, in plain notation
 * when 1e-3 <= |x| < 1e7 ("1.5", "100.0", "0.001") and otherwise in
 * scientific notation ("1.0E7", "1.2345E-5"); plus "NaN", "Infinity",
 * "-Infinity", "0.0" and "-0.0". */
void float_to_text(uint32_t bits, char* buf, size_t size);

#endif /* FLOAT_TEXT_H */
