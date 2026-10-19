#ifndef ZICSR_H
#define ZICSR_H

/* Registers the CSR instructions csrrw, csrrs, csrrc and their immediate
 * forms. They are serializing (ExecuteFn style): a CSR such as frm changes
 * how later instructions behave, so the pipeline runs a CSR instruction only
 * when every older instruction has finished, and starts younger ones only
 * after it has committed. See core/csr.c for the CSRs that exist. */
void register_zicsr(void);

#endif /* ZICSR_H */
