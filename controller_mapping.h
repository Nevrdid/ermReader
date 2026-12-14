/* ermReader controller mapping interface.
 * SPDX-License-Identifier: AGPL-3.0-only
 */
#ifndef ERMREADER_CONTROLLER_MAPPING_H
#define ERMREADER_CONTROLLER_MAPPING_H

/* Return the logical SDL controller button for a physical button. */
int ermreader_map_controller_button(int button, int rotation, int xbox_layout,
    int face_buttons_rotate, int hotkey_held);

#endif
