/* A crash (a fault in any thread) written to the log before the program dies. */
#ifndef EGG_CRASH_H
#define EGG_CRASH_H

void crash_init(void);
void crash_game_thread(void); /* called by the game thread as it starts */
void crash_log_to(int fd); /* the log's file descriptor; -1: none */
/* EGG_CRASH=main|game (tests): that thread crashes 3 s after start. Called by each, with its own name. */
void crash_test(const char *thread);

#endif
