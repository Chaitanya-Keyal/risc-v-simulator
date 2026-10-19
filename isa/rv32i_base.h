#ifndef RV32I_BASE_H
#define RV32I_BASE_H

/* Registers every RV32I base instruction (plus fence/fence.i and ebreak)
 * into the shared ISA registry. Must be called after isa_registry_init()
 * and before assembling or executing anything. */
void register_rv32i_base(void);

#endif /* RV32I_BASE_H */
