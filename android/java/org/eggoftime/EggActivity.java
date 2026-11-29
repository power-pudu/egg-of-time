package org.eggoftime;

import org.libsdl.app.SDLActivity;

/* SDL's activity: loads libSDL3.so and libmain.so (the runtime), whose main() runs the game. The runtime loads
 * libeggoftime_game.so (the game library) itself. */
public class EggActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }
}
