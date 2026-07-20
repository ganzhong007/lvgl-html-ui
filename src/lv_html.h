#ifndef LV_HTML_H
#define LV_HTML_H

#include "lvgl.h"
#include "litehtml.h"
#include "lvgl_html_container.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create an HTML view widget. The widget renders a litehtml document through
   the LVGLDocumentContainer bridge using the active draw backend (NanoVG). */
lv_obj_t * lv_html_create(lv_obj_t * parent);

/* Set (or replace) the HTML content. The document is parsed and laid out at
   the widget's current width. */
void lv_html_set_text(lv_obj_t * obj, const char * html);

/* Get the document container (e.g. to bind JS, inspect layout, ...). */
LVGLDocumentContainer * lv_html_get_container(lv_obj_t * obj);

/* Get the underlying litehtml document (may be nullptr if not yet set). */
litehtml::document::ptr lv_html_get_doc(lv_obj_t * obj);

/* Re-render after content/size change. */
void lv_html_refresh(lv_obj_t * obj);

/* Forward pointer events to the litehtml document. Coordinates are widget-local
   (origin = widget top-left). Both calls invalidate the widget. */
void lv_html_mouse_down(lv_obj_t * obj, lv_coord_t x, lv_coord_t y);
void lv_html_mouse_up  (lv_obj_t * obj, lv_coord_t x, lv_coord_t y);

#ifdef __cplusplus
}
#endif

/* Set the on-element-click handler (called from litehtml via
   LVGLDocumentContainer::on_element_click). Receives the litehtml element under
   the cursor. Return true to consume the click (stops parent propagation).
   C++-only (uses std::function). */
void lv_html_set_on_click(lv_obj_t * obj, LVGLDocumentContainer::click_callback_t cb);

#endif /* LV_HTML_H */
