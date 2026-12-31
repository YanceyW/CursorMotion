#pragma once
#include "common.h"

namespace cursor {

// Replaces every styled system cursor (arrow, text I-beam, hand, resize, busy, pin, person...)
// in the current session with fully transparent, kind-tagged cursors. The overlay draws the
// matching styled glyph from kCursorSlots. Slots that are already our tagged blank are skipped
// so shared cursor handles held by running apps stay valid.
bool HideSystemCursors();

// Reloads the user's cursor scheme from the registry (undoes HideSystemCursors).
// broadcast = false skips the WM_SETTINGCHANGE broadcast (used for temporary fallbacks).
void RestoreSystemCursors(bool broadcast = true);

// Restores visible system cursors and replaces the arrow slot with a themed HCURSOR (other slots
// stay native so they remain visible with correct semantics). Pass nullptr to just restore.
// Used while the pointer is over higher-band shell surfaces the overlay cannot cover.
bool ShowThemedArrowCursor(HCURSOR themedArrow);

// Bumped whenever the system cursor handles are replaced/restored (invalidates handle caches).
uint32_t Epoch();

// True when the given system cursor (LoadCursor id, e.g. 32512) has a blank bitmap.
bool IsSystemCursorBlank(int idcConst);

bool IsSystemArrowBlank();

// True when the cursor bitmap is fully transparent (or one of our tagged blanks).
bool IsCursorBlank(HCURSOR cur);

// Returns the kCursorSlots index when cur is one of our tagged blank cursors (shared handle or
// a per-app copy such as WinForms' Cursor objects), otherwise -1 (application custom cursor).
int IdentifyCursor(HCURSOR cur);

}  // namespace cursor
