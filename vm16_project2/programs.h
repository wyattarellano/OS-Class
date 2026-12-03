#ifndef PROGRAMS_H
#define PROGRAMS_H

#define BURST_MAX 250

struct program_entry {
    const char *name;
    const int *code;
    int length;
};

const struct program_entry *programs_find(const char *name);
int programs_make_burst(int n, int *out_buffer);
void programs_list(void);

#endif /* PROGRAMS_H */

