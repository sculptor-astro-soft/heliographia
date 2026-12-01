/* Heliographia — línea de comandos sin ventana.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef HG_CLI_H
#define HG_CLI_H

int hg_cli_wants(int argc, char **argv);   /* 1 si hay una acción sin ventana */
int hg_cli_run(int argc, char **argv);

#endif
