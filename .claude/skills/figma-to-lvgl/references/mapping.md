# Figma to LVGL 8.3 mapping

Style names are the suffix of `lv_style_set_<name>()` (shared) and `lv_obj_set_style_<name>()` (local).

## Traps

These compile and then render wrong.

- **Child origin.** A child's x/y starts inside the parent's border *and* padding. Figma's starts at the frame edge. For absolutely placed children, use a parent with zero padding, and subtract its `border_width` from x and y.
- **Background opacity.** After `lv_obj_remove_style_all()`, `bg_opa` is transparent, so `bg_color` alone shows nothing. Set both.
- **Line height.** LVGL adds space between lines: `text_line_space = figma_line_height - font->line_height`, often negative. `line_height` is in the font's `.c` file. A single-line label is `line_height` tall, so centre it in the Figma text box instead of copying the box's y.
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
| Solid fill | `bg_color` with `lv_color_hex(0xRRGGBB)`, plus `bg_opa` = `pct * 255 / 100` |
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
| Swipe | `LV_EVENT_GESTURE` on the screen, then `lv_indev_get_gesture_dir(lv_indev_get_act())` |
| Navigate, instant | `lv_scr_load(scr)` |
| Navigate, dissolve | `lv_scr_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_ON, ms, 0, auto_del)` |
| Navigate, push or slide | `LV_SCR_LOAD_ANIM_MOVE_LEFT`, `_RIGHT`, `_TOP`, `_BOTTOM` |
| Overlay | object on `lv_layer_top()` |
| Smart animate | one `lv_anim_t` per changing property |

With `auto_del` true, LVGL deletes the old screen itself. Reset its global pointers from an `LV_EVENT_DELETE` callback rather than also calling its destroy function.

Animate position and opacity freely. Zoom and rotation of large images are slow without PSRAM.
