package com.osakasimulator.recomp;

import org.libsdl.app.SDLActivity;

// Hosts the native game. SDL2 loads libSDL2.so and then libmain.so (built from CMakeLists.txt).
public class MainActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }
}
