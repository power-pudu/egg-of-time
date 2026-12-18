/* Android: the player's files in the shared EggOfTime folder, and the access to it (android_files.c). */
#ifndef EGG_ANDROID_FILES_H
#define EGG_ANDROID_FILES_H

#include <stddef.h>
#include <stdint.h>

#include <SDL3/SDL.h>

/* The data folder (with a trailing '/'), decided at the first look (main.c's find_dirs, before the log is open): the
 * shared EggOfTime folder when the app may use it (the hidden folder's files it lacks copied across the first time),
 * else the app's hidden folder. */
void android_files_find(char *data_dir, size_t n);

/* After the log is open: what android_files_find had to say. */
void android_files_log(void);

/* Once the window exists, before the ROM is looked for: without access (and not refused for good), the screen that
 * asks for it, and the switch to the shared folder once given; then any note (where the files are, which were kept).
 * extra_keys: as game_build_choose's. 0 if the player closed the window. */
int android_storage_screen(uint32_t (*extra_keys)(Uint64 now));

/* The ROM the app was opened with (a frontend's ACTION_VIEW): a content:// URI or a path, in out; 0 if none. */
int android_view_rom(char *out, size_t n);

/* Android only. The system's folder picker: opened; then, asked each frame, 1 once it is done, the folder's
 * content:// URI in uri ("": none chosen), readable at later starts too. */
void android_pick_folder(void);
int android_picked_folder(char *uri, size_t n);
/* The content:// URI of the file called name in such a folder, which SDL opens as a path; 0 if it has none. */
int android_folder_file(const char *uri, const char *name, char *out, size_t n);

/* The activity turned upright (Portrait) or to landscape, either way up; nothing off Android. */
void android_set_portrait(int on);

/* The Second display setting to the activity (0 Auto, 1 Bottom screen, 2 Game, 3 Top screen: EggActivity.setSecondMode). */
void android_set_second_mode(int mode);

/* The highest refresh rate (Hz) the screen offers at its present size; 0 if unknown or off Android. */
int android_max_refresh(void);

#endif
