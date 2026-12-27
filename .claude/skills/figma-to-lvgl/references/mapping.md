# Figma to LVGL 8.3 mapping

Style names are the suffix of `lv_style_set_<name>()` (shared) and `lv_obj_set_style_<name>()` (local).

## Traps

These compile and then render wrong.

- **Child origin.** A child's x/y starts inside the parent's border *and* padding. Figma's starts at the frame edge. For absolutely placed children, use a parent with zero padding, and subtract its `border_width` from x and y.
- **Background opacity.** After `lv_obj_remove_style_all()`, `bg_opa` is transparent, so `bg_color` alone shows nothing. Set both.
- **Line height.** The project's fonts have the line height Figma calls "Auto", so a label can use the Figma text box as it is. For any other line height, `text_line_space = figma_line_height - font->line_height`, often negative. `line_height` is in the font's `.c` file.
- **Text outside its box.** A label cuts off text that is taller than its size, which Figma does not. Put the label in an object of the box's size with `LV_OBJ_FLAG_OVERFLOW_VISIBLE`, and give that object the `UI_NAME`. See `ui_WelcomeScreen.c`.
- **Letter spacing.** `text_letter_space` takes whole pixels. Figma percentages convert as `font_size * pct / 100`, rounded.
- **Group opacity.** `opa` applies to each descendant separately, so overlapping children show through one another. `opa_layered` blends the group as a whole but needs a 24 KB buffer from the 32 KB LVGL heap; if that fails it retries with a smaller, slower one. Use `opa` when nothing overlaps; otherwise precompute the blended colours or bake the group.
- **Clipping.** Children are clipped to the parent's rectangle, not its rounded corners. `clip_corner` fixes that at a drawing cost. For a rounded photo, bake the corners into the PNG instead.
- **Overflow.** To let children draw outside the parent, add `LV_OBJ_FLAG_OVERFLOW_VISIBLE`.
- **Touch targets.** For small icons, call `lv_obj_set_ext_click_area(obj, px)` to reach about 44 px without changing the look.

## Layout

| Figma | LVGL |
|---|---|
| Auto layout, horizontal / vertical | `lv_obj_set_flex_flow(obj, LV_FLEX_FLOW_ROW` / `_COLUMN)` |
| Wrap | `LV_FLEX_FLOW_ROW_WRAP` |
| Gap | `pad_column` in a row, `pad_row` in a column |
| Padding | `pad_left`, `pad_right`, `pad_top`, `pad_bottom` |
| Primary and counter axis alignment | `lv_obj_set_flex_align(obj, main, cross, track)` |
| Space between | `LV_FLEX_ALIGN_SPACE_BETWEEN` as `main` |
| Hug contents | `LV_SIZE_CONTENT` |
| Fill container, along the flow | `lv_obj_set_flex_grow(child, 1)` |
| Fill container, across the flow | `lv_pct(100)` |
| Fixed | pixel value |
| Absolute child inside auto layout | `lv_obj_add_flag(child, LV_OBJ_FLAG_IGNORE_LAYOUT)` |
| Constraints: centre, right, bottom | `lv_obj_align(obj, LV_ALIGN_..., dx, dy)` |
| Layer order, bottom to top | creation order |

Use flex where Figma uses auto layout, and `lv_obj_align` for free placement. An offset from the centre is `x + w/2 - 180`, `y + h/2 - 180`.

## Fills, strokes and effects

| Figma | LVGL |
|---|---|
| Solid fill | `bg_color` from `ui_colors`, so that it follows the colour the user chose, or `lv_color_hex(0xRRGGBB)` for what looks the same in every colour, plus `bg_opa` = `pct * 255 / 100` |
| Linear gradient, 2 stops, horizontal or vertical | `bg_color`, `bg_grad_color`, `bg_grad_dir`, `bg_main_stop`, `bg_grad_stop` (0 to 255) |
| Gradient that is angled, radial, angular, over 2 stops, or varies in alpha | bake |
| Image fill | `lv_img`, or `bg_img_src` when it has children |
| Corner radius | `radius`; `LV_RADIUS_CIRCLE` for pills and circles |
| Different radius per corner | bake, or overlay a square-cornered object |
| Stroke, inside | `border_width`, `border_color`, `border_opa` |
| Stroke, outside | `outline_width`, `outline_color`, `outline_opa`, with `outline_pad` 0 |
| Stroke, centred | half the width as border and half as outline |
| Stroke on some sides | `border_side` with `LV_BORDER_SIDE_...` |
| Drop shadow | `shadow_width` (blur), `shadow_ofs_x`, `shadow_ofs_y`, `shadow_spread`, `shadow_color`, `shadow_opa`; one per object |
| Inner shadow, second shadow, layer blur | bake |
| Background blur | bake over a static background, otherwise drop and use a translucent fill |
| Blend mode | bake |

Large shadows are redrawn in software on every refresh. Bake any that sit under moving content. RGB565 bands on subtle gradients, so check dark ones on the device.

## Text

| Figma | LVGL |
|---|---|
| Text layer | `lv_label`; set `text_font` and `text_color` |
| `text-path` layer | `ui_CurvedTitle_create`, see step 4 of the skill |
| Alignment in a fixed box | set the width, then `text_align` |
| Truncate with ellipsis | set width and height, then `lv_label_set_long_mode(l, LV_LABEL_LONG_DOT)` |
| Long live text, such as a song title | `LV_LABEL_LONG_SCROLL_CIRCULAR` |
| Auto height | set the width and use `LV_LABEL_LONG_WRAP` |
| Underline, strikethrough | `text_decor` |
| Mixed styles in one layer | `lv_spangroup_create()` with one `lv_span_t` per style |

## Widgets

| Design element | Widget | Parts to style |
|---|---|---|
| Button | `lv_btn` with a label or image child | `MAIN`, plus `LV_STATE_PRESSED` |
| Progress bar | `lv_bar` | `MAIN`, `INDICATOR` |
| Draggable bar | `lv_slider` | `MAIN`, `INDICATOR`, `KNOB` |
| Ring or dial | `lv_arc` | `MAIN`, `INDICATOR`, `KNOB` |
| Loading spinner | `lv_spinner` | `MAIN`, `INDICATOR` |
| Toggle | `lv_switch` | `MAIN`, `INDICATOR` with `LV_STATE_CHECKED`, `KNOB` |
| Checkbox | `lv_checkbox` | `MAIN`, `INDICATOR` with `LV_STATE_CHECKED` |
| Wheel picker | `lv_roller` | `MAIN`, `SELECTED` |
| Scrolling list | flex column `lv_obj`, scrollable | `MAIN`, `SCROLLBAR` |
| Swipeable pages | `lv_tileview` | `MAIN` |
| Straight line | `lv_obj` 1 px high, or `lv_line` | `MAIN` |
| Any other vector | bake | |

An arc uses `arc_width`, `arc_color` and `arc_rounded` on `MAIN` and `INDICATOR`. Angles run clockwise with 0 at 3 o'clock, so a ring starting at the top needs `lv_arc_set_rotation(arc, 270)` and `lv_arc_set_bg_angles(arc, 0, 360)`. For a display-only arc, remove the `LV_PART_KNOB` style and clear `LV_OBJ_FLAG_CLICKABLE`.

Figma variants named pressed, disabled, checked or focused become styles on `LV_STATE_PRESSED`, `LV_STATE_DISABLED`, `LV_STATE_CHECKED` and `LV_STATE_FOCUSED` of a single widget.

## Interactions and motion

| Figma prototype | LVGL |
|---|---|
| On tap | `LV_EVENT_CLICKED` |
| While pressing | styles on `LV_STATE_PRESSED` |
| Long press | `LV_EVENT_LONG_PRESSED` |
| Swipe | `.swipe` in the screen's `ui_screen_t` |
| Navigate | `ui_open(&ui_<Name>)`, which slides, or `ui_open_now(&ui_<Name>)` |
| Back | `ui_back()` |
| Overlay | a screen with `.overlay = true` |
| Smart animate | one `lv_anim_t` per changing property |

Never call `lv_scr_load` or `lv_scr_load_anim`: the screen manager in `main/ui/ui_screen.c` decides which screen exists.

Animate position and opacity freely. Zoom and rotation of large images are slow.
