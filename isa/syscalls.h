#ifndef SYSCALLS_H
#define SYSCALLS_H

#include "isa_registry.h"

/* The ecall handler. The service number is in a7 and arguments in a0-a2 /
 * fa0, following the RARS convention used in the labs:
 *
 *    1 print int (a0)          10 exit
 *    2 print float (fa0)       11 print char (a0)
 *    4 print string (a0)       12 read char -> a0
 *    5 read int -> a0          34 print int in hex (0x%08x)
 *    6 read float -> fa0       35 print int in binary (32 digits)
 *    8 read string (a0, a1)    36 print int as unsigned
 *    9 sbrk (a0 bytes) -> a0   63 read(fd, buf, len), 64 write(fd, buf, len)
 *                              93 exit with code a0
 *
 * Reads 5, 6, 8 and 12 each take one whole line of stdin, as in RARS.
 * Anything else prints a warning on stderr and is ignored. */
void syscall_ecall(CPUState* cpu, Memory* mem, DecodedInstr* instr);

/* A run whose result may be thrown away (plain --batch, see main.c) can
 * have its input given to a second run: syscalls_record_input() keeps every
 * character the program reads from now on, and syscalls_replay_input()
 * makes the next reads return those characters again before reading on
 * from stdin. Nothing is read ahead, so a program that reads no input never
 * touches stdin. */
void syscalls_record_input(void);
void syscalls_replay_input(void);

#endif /* SYSCALLS_H */
