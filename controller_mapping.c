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

/* Invert the face-button mapping for user-facing help labels. */
int ermreader_physical_button_for_logical(int logical_button, int rotation,
    int xbox_layout, int face_buttons_rotate)
{
    static const int physical_buttons[] = {
        SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B,
        SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y
    };
    unsigned int i;

    for (i = 0; i < sizeof(physical_buttons) / sizeof(physical_buttons[0]); i++) {
        if (ermreader_map_controller_button(physical_buttons[i], rotation,
                xbox_layout, face_buttons_rotate, 0) == logical_button)
            return physical_buttons[i];
    }
    return -1;
}

/* Convert an SDL face-button position to the label printed on the user's
 * controller. SDL's GameController API uses the Xbox positional convention;
 * Nintendo-layout devices therefore need the same face-pair swap used by
 * the runtime input mapping when displaying their printed labels. */
int ermreader_physical_button_label(int physical_button, int xbox_layout)
{
    if (!xbox_layout) {
        if (physical_button == SDL_CONTROLLER_BUTTON_A) return SDL_CONTROLLER_BUTTON_A;
        if (physical_button == SDL_CONTROLLER_BUTTON_B) return SDL_CONTROLLER_BUTTON_B;
        if (physical_button == SDL_CONTROLLER_BUTTON_X) return SDL_CONTROLLER_BUTTON_X;
        if (physical_button == SDL_CONTROLLER_BUTTON_Y) return SDL_CONTROLLER_BUTTON_Y;
    } else {
        if (physical_button == SDL_CONTROLLER_BUTTON_A) return SDL_CONTROLLER_BUTTON_B;
        if (physical_button == SDL_CONTROLLER_BUTTON_B) return SDL_CONTROLLER_BUTTON_A;
        if (physical_button == SDL_CONTROLLER_BUTTON_X) return SDL_CONTROLLER_BUTTON_Y;
        if (physical_button == SDL_CONTROLLER_BUTTON_Y) return SDL_CONTROLLER_BUTTON_X;
    }
    return physical_button;
}
