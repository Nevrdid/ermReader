#include <stdio.h>
#include <stdlib.h>
#include <SDL.h>
#include "controller_mapping.h"

static void check(const char *label, int actual, int expected)
{
    if (actual != expected) {
        fprintf(stderr, "%s: got %d, expected %d\n", label, actual, expected);
        exit(1);
    }
}

static int map(int button, int rotation, int xbox, int rotate_faces, int hotkey)
{
    return ermreader_map_controller_button(button, rotation, xbox, rotate_faces, hotkey);
}

int main(void)
{
    static const int face[4][4] = {
        { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
          SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y },
        { SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_A,
          SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_B },
        { SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_X,
          SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_A },
        { SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_Y,
          SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_X }
    };
    static const int dpad[4][4] = {
        { SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
          SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT },
        { SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_UP,
          SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_DOWN },
        { SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT,
          SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_RIGHT },
        { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, SDL_CONTROLLER_BUTTON_DPAD_DOWN,
          SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_UP }
    };
    static const int physical_faces[4] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
        SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y
    };
    static const int physical_dpad[4] = {
        SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
        SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT
    };
    int rotation, i, layout, rotate, hotkey;

    check("Xbox printed A label is east", ermreader_physical_button_label(SDL_CONTROLLER_BUTTON_B, 1), SDL_CONTROLLER_BUTTON_A);
    check("Xbox printed B label is south", ermreader_physical_button_label(SDL_CONTROLLER_BUTTON_A, 1), SDL_CONTROLLER_BUTTON_B);
    check("Xbox printed X label is north", ermreader_physical_button_label(SDL_CONTROLLER_BUTTON_Y, 1), SDL_CONTROLLER_BUTTON_X);
    check("Xbox printed Y label is west", ermreader_physical_button_label(SDL_CONTROLLER_BUTTON_X, 1), SDL_CONTROLLER_BUTTON_Y);
    check("Nintendo printed labels", ermreader_physical_button_label(SDL_CONTROLLER_BUTTON_A, 0), SDL_CONTROLLER_BUTTON_A);

    for (rotation = 0; rotation < 4; rotation++) {
        for (i = 0; i < 4; i++) {
            int expected = face[rotation][i];
            check("Nintendo face rotation", map(physical_faces[i], rotation, 0, 1, 0), expected);
            check("Nintendo face rotation with hotkey", map(physical_faces[i], rotation, 0, 1, 1), expected);
            check("Face rotation disabled", map(physical_faces[i], rotation, 0, 0, 0), physical_faces[i]);
            check("Xbox face rotation", map(physical_faces[i], rotation, 1, 1, 0),
                face[rotation][(i ^ 1)]);
            check("Xbox face rotation disabled", map(physical_faces[i], rotation, 1, 0, 0),
                physical_faces[i ^ 1]);
            for (layout = 0; layout < 2; layout++)
                for (rotate = 0; rotate < 2; rotate++)
                    for (hotkey = 0; hotkey < 2; hotkey++) {
                        int dpad_rotation = hotkey ? (rotate ? rotation : 0) : rotation;
                        check("D-pad rotation and layout combination",
                            map(physical_dpad[i], rotation, layout, rotate, hotkey),
                            dpad[dpad_rotation][i]);
                    }
        }
        for (layout = 0; layout < 2; layout++)
            for (rotate = 0; rotate < 2; rotate++)
                for (hotkey = 0; hotkey < 2; hotkey++)
                    check("Unrelated button unchanged", map(SDL_CONTROLLER_BUTTON_START,
                        rotation, layout, rotate, hotkey), SDL_CONTROLLER_BUTTON_START);
        for (layout = 0; layout < 2; layout++)
            for (rotate = 0; rotate < 2; rotate++)
                for (i = 0; i < 4; i++) {
                    int physical = ermreader_physical_button_for_logical(
                        physical_faces[i], rotation, layout, rotate);
                    check("Inverse face mapping exists", physical >= 0, 1);
                    check("Inverse face mapping round trip",
                        map(physical, rotation, layout, rotate, 0), physical_faces[i]);
                }
    }
    puts("Controller mapping tests passed.");
    return 0;
}
