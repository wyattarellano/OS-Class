#ifndef SHELL_H
#define SHELL_H

void shell_init(void);
int shell_execute_line(char *line);
void shell_run_file(const char *filename);
void shell_interactive(void);

#endif /* SHELL_H */

