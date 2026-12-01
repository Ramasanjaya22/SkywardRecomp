#pragma once

// Hide the system cursor while our UI draws its own (menu.mm, launcher.mm). State changes only when on differs.
void ui_cursor_use(bool on);
// The themed pointer at ImGui's mouse position; nothing when a pad or the keyboard drove the last input.
void ui_cursor_draw(float scale);
