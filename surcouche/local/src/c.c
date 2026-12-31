/*
 * c.c -- /helios/bin/c for the emulated MC2: same as the Helios C 2.08
 * driver (renamed /helios/bin/cdriver), but compiles for the T800 by
 * default. The original driver defaults to the T414 (-T4: software
 * floating point). Give -T4, -T5, -T8 or -T9 to choose yourself.
 * Copyright (c) 2026 Damien Carlier. MIT licence (TransEmu LICENSE file).
 */
#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

static char* args[512];

int main (int argc, char** argv)
{
    int i, k = 0, typed = 0, status;
    pid_t pid;

    for (i = 1; i < argc; i++)
	if (argv[i][0] == '-' && argv[i][1] == 'T')
	    typed = 1;
    args[k++] = argv[0];
    if (!typed)
	args[k++] = "-T8";
    for (i = 1; i < argc && k < 511; i++)
	args[k++] = argv[i];
    args[k] = NULL;
    /* Helios's execv starts a new task without waiting for it: wait here,
       so that the shell, make or a script go on only when it is done. */
    pid = vfork ();
    if (pid == 0)
    {
	execv ("/helios/bin/cdriver", args);
	_exit (127);
    }
    if (pid < 0 || waitpid (pid, &status, 0) != pid)
    {
	perror ("/helios/bin/cdriver");
	return 1;
    }
    return WIFEXITED (status) ? WEXITSTATUS (status) : 1;
}
