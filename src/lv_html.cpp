#include "lv_html.h"
#include <new>

struct lv_html_state_t {
    litehtml::document::ptr doc;
    LVGLDocumentContainer * container;
    bool                    rendered;
};

static void lv_html_draw_event_cb(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t *      obj  = (lv_obj_t *)lv_event_get_target(e);
    auto *          st   = (lv_html_state_t *)lv_obj_get_user_data(obj);

    if(code == LV_EVENT_DRAW_MAIN) {
        if(!st || !st->doc || !st->container) return;

        lv_layer_t * ctx = lv_event_get_layer(e);

        /* Lay out at current widget width on first draw. */
        lv_coord_t w = lv_obj_get_width(obj);
        if(w > 0 && (!st->rendered || true)) {
            st->doc->render(w);
            st->rendered = true;
        }

        /* compute document-space clip = intersection of widget and layer clip */
        lv_area_t obj_coords;
        lv_obj_get_coords(obj, &obj_coords);
        lv_area_t c;
        c.x1 = LV_MAX(obj_coords.x1, ctx->_clip_area.x1);
        c.y1 = LV_MAX(obj_coords.y1, ctx->_clip_area.y1);
        c.x2 = LV_MIN(obj_coords.x2, ctx->_clip_area.x2);
        c.y2 = LV_MIN(obj_coords.y2, ctx->_clip_area.y2);
        if(c.x2 < c.x1 || c.y2 < c.y1) return;

        st->container->m_layer = ctx;
        st->container->m_origin_x = obj_coords.x1;
        st->container->m_origin_y = obj_coords.y1;

        litehtml::position clip((litehtml::pixel_t)(c.x1 - obj_coords.x1),
                                (litehtml::pixel_t)(c.y1 - obj_coords.y1),
                                (litehtml::pixel_t)lv_area_get_width(&c),
                                (litehtml::pixel_t)lv_area_get_height(&c));

        st->doc->draw((litehtml::uint_ptr)ctx, 0, 0, &clip);
    }
    else if(code == LV_EVENT_DELETE) {
        if(st) {
            delete st->container;
            delete st;
            lv_obj_set_user_data(obj, nullptr);
        }
    }
}

lv_obj_t * lv_html_create(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));

    auto * st = new (std::nothrow) lv_html_state_t();
    if(!st) return obj;
    st->container = new (std::nothrow) LVGLDocumentContainer();
    st->rendered  = false;
    lv_obj_set_user_data(obj, st);

    lv_obj_add_event_cb(obj, lv_html_draw_event_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(obj, lv_html_draw_event_cb, LV_EVENT_DELETE, NULL);
    return obj;
}

void lv_html_set_text(lv_obj_t * obj, const char * html)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    if(!st || !st->container || !html) return;

    st->doc = litehtml::document::createFromString(html, st->container);
    st->rendered = false;
    lv_obj_invalidate(obj);
}

LVGLDocumentContainer * lv_html_get_container(lv_obj_t * obj)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    return st ? st->container : nullptr;
}

litehtml::document::ptr lv_html_get_doc(lv_obj_t * obj)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    return st ? st->doc : nullptr;
}

void lv_html_refresh(lv_obj_t * obj)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    if(!st) return;
    st->rendered = false;
    lv_obj_invalidate(obj);
}

/* Mouse forwarding: takes widget-local (x, y) and forwards to the litehtml
   document as (x, y, client_x, client_y, redraw_cb). litehtml's client coords
   are document-relative (same as x, y here for a non-scrolled widget), so we
   pass the same value for both. */
static void lv_html_forward_mouse(lv_obj_t * obj, lv_coord_t x, lv_coord_t y, bool down)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    if(!st || !st->doc) return;

    auto redraw_box = [obj](const litehtml::position & pos) {
        LV_UNUSED(pos);
        lv_html_refresh(obj);
    };

    if(down) {
        st->doc->on_lbutton_down((litehtml::pixel_t)x, (litehtml::pixel_t)y,
                                 (litehtml::pixel_t)x, (litehtml::pixel_t)y,
                                 redraw_box);
    } else {
        st->doc->on_lbutton_up((litehtml::pixel_t)x, (litehtml::pixel_t)y,
                               (litehtml::pixel_t)x, (litehtml::pixel_t)y,
                               redraw_box);
    }
}

void lv_html_mouse_down(lv_obj_t * obj, lv_coord_t x, lv_coord_t y)
{
    lv_html_forward_mouse(obj, x, y, true);
}

void lv_html_mouse_up(lv_obj_t * obj, lv_coord_t x, lv_coord_t y)
{
    lv_html_forward_mouse(obj, x, y, false);
}

void lv_html_set_on_click(lv_obj_t * obj, LVGLDocumentContainer::click_callback_t cb)
{
    auto * st = (lv_html_state_t *)lv_obj_get_user_data(obj);
    if(!st || !st->container) return;
    st->container->m_on_click = std::move(cb);
}
