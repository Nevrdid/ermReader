/* ermReader controller mapping interface.
 * SPDX-License-Identifier: AGPL-3.0-only
 */
#ifndef ERMREADER_CONTROLLER_MAPPING_H
#define ERMREADER_CONTROLLER_MAPPING_H

/* Return the logical SDL controller button for a physical button. */
int ermreader_map_controller_button(int button, int rotation, int xbox_layout,
    int face_buttons_rotate, int hotkey_held);

/* Find the physical face button that produces a requested logical button. */
int ermreader_physical_button_for_logical(int logical_button, int rotation,
    int xbox_layout, int face_buttons_rotate);

/* Return the printed face-button label for an SDL physical position. */
int ermreader_physical_button_label(int physical_button, int xbox_layout);

#endif
