/* ermReader controller mapping implementation.
 * SPDX-License-Identifier: AGPL-3.0-only
 */
#if defined(__has_include)
# if __has_include(<SDL.h>)
#  include <SDL.h>
# elif __has_include(<SDL2/SDL.h>)
#  include <SDL2/SDL.h>
# else
#  error "SDL2 headers not found"
# endif
#else
# include <SDL.h>
#endif
#include "controller_mapping.h"

/* Convert SDL GameController button IDs into the reader's logical controls.
 * Keep this independent of reader state so every combination can be tested
 * without starting SDL or opening a document. */
int ermreader_map_controller_button(int button, int rotation, int xbox_layout,
    int face_buttons_rotate, int hotkey_held)
{
    int face_rotation = face_buttons_rotate ? (rotation & 3) : 0;
    int dpad_rotation = hotkey_held ? face_rotation : (rotation & 3);

    if (xbox_layout) {
        if (button == SDL_CONTROLLER_BUTTON_A) button = SDL_CONTROLLER_BUTTON_B;
        else if (button == SDL_CONTROLLER_BUTTON_B) button = SDL_CONTROLLER_BUTTON_A;
        else if (button == SDL_CONTROLLER_BUTTON_X) button = SDL_CONTROLLER_BUTTON_Y;
        else if (button == SDL_CONTROLLER_BUTTON_Y) button = SDL_CONTROLLER_BUTTON_X;
    }

    /* Plain D-pad navigation follows document orientation. Select+D-pad
     * follows the face-button rotation setting instead. */
    switch (dpad_rotation) {
    case 1:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
        }
        break;
    case 2:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
        }
        break;
    case 3:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: button = SDL_CONTROLLER_BUTTON_DPAD_RIGHT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: button = SDL_CONTROLLER_BUTTON_DPAD_DOWN; break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: button = SDL_CONTROLLER_BUTTON_DPAD_LEFT; break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: button = SDL_CONTROLLER_BUTTON_DPAD_UP; break;
        }
        break;
    default:
        break;
    }

    /* Face-button bindings rotate only when explicitly enabled. */
    switch (face_rotation) {
    case 1:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_X; break;
        case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_A; break;
        case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_Y; break;
        case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_B; break;
        }
        break;
    case 2:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_Y; break;
        case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_X; break;
        case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_B; break;
        case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_A; break;
        }
        break;
    case 3:
        switch (button) {
        case SDL_CONTROLLER_BUTTON_A: button = SDL_CONTROLLER_BUTTON_B; break;
        case SDL_CONTROLLER_BUTTON_B: button = SDL_CONTROLLER_BUTTON_Y; break;
        case SDL_CONTROLLER_BUTTON_X: button = SDL_CONTROLLER_BUTTON_A; break;
        case SDL_CONTROLLER_BUTTON_Y: button = SDL_CONTROLLER_BUTTON_X; break;
        }
        break;
    default:
        break;
    }
    return button;
}
