/* Which cores the runtime's threads run on, on phones and handhelds with two or three kinds of core (cores.c). */
#ifndef EGG_CORES_H
#define EGG_CORES_H

enum { CORES_GAME, CORES_SIDE, CORES_HELPER, CORES_DISPLAY, CORES_OTHER };

/* The calling thread's part from now on: its cores and its priority. Does nothing but on Android. A thread starts with
 * those of the thread that made it: every thread the game thread may make begins with CORES_OTHER, or it would work
 * on the fast cores, ahead of the display. */
void cores_take(int part);
/* From the game thread, around a library making threads of its own (FFmpeg's decoders): 1 before, 0 after. */
void cores_making_threads(int on);
/* From the game thread, every second or so: the threads' cores again, which the system forgets when the app goes to
 * the background and back. */
void cores_refresh(void);
/* The cores faster than the slowest kind; 0: all alike, or not known. */
int cores_fast(void);

#endif
