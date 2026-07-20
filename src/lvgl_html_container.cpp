#include "lvgl_html_container.h"
/* lvgl_private.h exposes internal APIs we need: image decoder, text metrics. */
#include "lvgl_private.h"
#include <cstring>
#include <algorithm>
#include <cctype>

/* ---- static helpers ---------------------------------------------------- */

static const lv_font_t * montserrat_for_px(int px)
{
    if(px <= 8)  return &lv_font_montserrat_8;
    if(px <= 10) return &lv_font_montserrat_10;
    if(px <= 12) return &lv_font_montserrat_12;
    if(px <= 14) return &lv_font_montserrat_14;
    if(px <= 16) return &lv_font_montserrat_16;
    if(px <= 18) return &lv_font_montserrat_18;
    if(px <= 20) return &lv_font_montserrat_20;
    if(px <= 22) return &lv_font_montserrat_22;
    if(px <= 24) return &lv_font_montserrat_24;
    if(px <= 26) return &lv_font_montserrat_26;
    if(px <= 28) return &lv_font_montserrat_28;
    if(px <= 32) return &lv_font_montserrat_32;
    if(px <= 36) return &lv_font_montserrat_36;
    if(px <= 40) return &lv_font_montserrat_40;
    return &lv_font_montserrat_48;
}

/* ---- lifecycle --------------------------------------------------------- */

LVGLDocumentContainer::~LVGLDocumentContainer()
{
    for(auto & kv : m_images) {
        if(kv.second.data) lv_free(kv.second.data);
    }
    m_images.clear();
}

/* ---- coordinate helpers ----------------------------------------------- */

lv_color_t LVGLDocumentContainer::to_lv(const litehtml::web_color & c)
{
    return lv_color_make(c.red, c.green, c.blue);
}

void LVGLDocumentContainer::pos_to_area(const litehtml::position & pos, lv_area_t & area) const
{
    area.x1 = m_origin_x + pos.x;
    area.y1 = m_origin_y + pos.y;
    area.x2 = area.x1 + pos.width - 1;
    area.y2 = area.y1 + pos.height - 1;
}

/* ---- fonts ------------------------------------------------------------- */

const lv_font_t * LVGLDocumentContainer::font_for(const litehtml::font_description & descr)
{
    std::string key = descr.hash();
    auto        it  = m_fonts.find(key);
    if(it != m_fonts.end()) return it->second;
    const lv_font_t * f = montserrat_for_px(descr.size.value());
    m_fonts[key]  = f;
    return f;
}

litehtml::uint_ptr LVGLDocumentContainer::create_font(const litehtml::font_description & descr,
                                                      const litehtml::document * doc,
                                                      litehtml::font_metrics * fm)
{
    const lv_font_t * f = font_for(descr);
    if(fm) {
        fm->height   = f->line_height;
        fm->ascent   = f->line_height - f->base_line;
        fm->descent  = f->base_line;
        fm->x_height = (litehtml::pixel_t)(f->line_height * 0.5f);
    }
    return (litehtml::uint_ptr)f;
}

void LVGLDocumentContainer::delete_font(litehtml::uint_ptr hFont)
{
    /* fonts are owned by LVGL (built-ins); nothing to free */
}

litehtml::pixel_t LVGLDocumentContainer::text_width(const char * text, litehtml::uint_ptr hFont)
{
    const lv_font_t * f = (const lv_font_t *)hFont;
    if(!f || !text) return 0;
    lv_text_attributes_t attr{};
    attr.letter_space = 0;
    attr.line_space   = 0;
    attr.max_width    = LV_COORD_MAX;
    attr.text_flags   = LV_TEXT_FLAG_NONE;
    return (litehtml::pixel_t)lv_text_get_width(text, (uint32_t)strlen(text), f, &attr);
}

/* ---- draw: text -------------------------------------------------------- */

void LVGLDocumentContainer::draw_text(litehtml::uint_ptr hdc, const char * text, litehtml::uint_ptr hFont,
                                      litehtml::web_color color, const litehtml::position & pos)
{
    if(!m_layer || !text || !*text) return;
    const lv_font_t * f = (const lv_font_t *)hFont;
    if(!f) return;

    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font  = (lv_font_t *)f;
    dsc.color = to_lv(color);
    dsc.text  = text;

    lv_area_t area;
    pos_to_area(pos, area);
    lv_draw_label(m_layer, &dsc, &area);
}

/* ---- unit conversion --------------------------------------------------- */

litehtml::pixel_t LVGLDocumentContainer::pt_to_px(float pt) const
{
    return (litehtml::pixel_t)(pt * 96.0f / 72.0f + 0.5f);
}

litehtml::pixel_t LVGLDocumentContainer::get_default_font_size() const
{
    return 16;
}

const char * LVGLDocumentContainer::get_default_font_name() const
{
    return "monospace";
}

/* ---- draw: list markers ------------------------------------------------ */

void LVGLDocumentContainer::draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker & marker)
{
    if(!m_layer) return;
    lv_area_t area;
    pos_to_area(marker.pos, area);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = to_lv(marker.color);
    dsc.bg_opa   = LV_OPA_COVER;

    /* Make the marker a true circle. The bullet box is r×r; setting radius=r
       (not LV_RADIUS_CIRCLE) ensures the NanoVG backend actually rounds the
       corners — LV_RADIUS_CIRCLE was rendering as a tiny square. */
    lv_area_t bullet = area;
    lv_coord_t r     = LV_MIN(lv_area_get_width(&bullet), lv_area_get_height(&bullet)) / 3;
    bullet.x1 += r;
    bullet.y1 += r;
    bullet.x2 = bullet.x1 + r;
    bullet.y2 = bullet.y1 + r;
    dsc.radius = r;
    lv_draw_rect(m_layer, &dsc, &bullet);
}

/* ---- images ------------------------------------------------------------ */

void LVGLDocumentContainer::load_image(const char * src, const char * baseurl, bool redraw_on_ready)
{
    if(!src) return;
    std::string url = src;
    if(m_images.find(url) != m_images.end()) return;

    CachedImage & ci = m_images[url];
    ci.ok            = false;

    lv_image_decoder_dsc_t dsc;
    lv_memzero(&dsc, sizeof(dsc));
    if(lv_image_decoder_open(&dsc, src, NULL) != LV_RESULT_OK) {
        lv_image_decoder_close(&dsc);
        return;
    }
    if(!dsc.decoded) {
        lv_image_decoder_close(&dsc);
        return;
    }

    const lv_draw_buf_t * db     = dsc.decoded;
    lv_color_format_t     cf     = (lv_color_format_t)db->header.cf;
    uint32_t              w      = dsc.header.w;
    uint32_t              h      = dsc.header.h;
    uint32_t              stride = db->header.stride;
    uint32_t              bpp    = lv_color_format_get_size(cf);
    uint32_t              size   = stride * h * bpp;

    if(size > 0 && db->data) {
        ci.data             = (uint8_t *)lv_malloc(size);
        memcpy(ci.data, db->data, size);
        ci.dsc.header.cf    = cf;
        ci.dsc.header.w     = w;
        ci.dsc.header.h     = h;
        ci.dsc.header.stride = stride;
        ci.dsc.data         = ci.data;
        ci.dsc.data_size    = size;
        ci.ok               = true;
    }
    lv_image_decoder_close(&dsc);
}

void LVGLDocumentContainer::get_image_size(const char * src, const char * baseurl, litehtml::size & sz)
{
    sz.width  = 0;
    sz.height = 0;
    if(!src) return;
    auto it = m_images.find(src);
    if(it != m_images.end() && it->second.ok) {
        sz.width  = (litehtml::pixel_t)(int)it->second.dsc.header.w;
        sz.height = (litehtml::pixel_t)(int)it->second.dsc.header.h;
    }
}

void LVGLDocumentContainer::draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                       const std::string & url, const std::string & base_url)
{
    if(!m_layer) return;
    auto it = m_images.find(url);
    if(it == m_images.end() || !it->second.ok) return;

    lv_draw_image_dsc_t dsc;
    lv_draw_image_dsc_init(&dsc);
    dsc.src  = &it->second.dsc;
    dsc.opa  = LV_OPA_COVER;

    lv_area_t box;
    pos_to_area(layer.border_box, box);
    lv_draw_image(m_layer, &dsc, &box);
}

/* ---- draw: backgrounds ------------------------------------------------- */

void LVGLDocumentContainer::draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                            const litehtml::web_color & color)
{
    if(!m_layer) return;
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = to_lv(color);
    dsc.bg_opa   = color.alpha;
    dsc.radius   = (lv_coord_t)LV_MIN(layer.border_radius.top_left_x, layer.border_radius.top_left_y);

    lv_area_t box;
    pos_to_area(layer.border_box, box);
    lv_draw_rect(m_layer, &dsc, &box);
}

void LVGLDocumentContainer::draw_linear_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                                 const litehtml::background_layer::linear_gradient & gradient)
{
    if(!m_layer) return;
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius  = (lv_coord_t)LV_MIN(layer.border_radius.top_left_x, layer.border_radius.top_left_y);
    dsc.bg_opa = LV_OPA_COVER;

    uint32_t n = (uint32_t)gradient.color_points.size();
    if(n > 0) {
        dsc.bg_grad.dir = LV_GRAD_DIR_HOR; /* default; refined below */
        float dx = gradient.end.x - gradient.start.x;
        float dy = gradient.end.y - gradient.start.y;
        if(fabsf(dx) < 1.0f && fabsf(dy) >= 1.0f) dsc.bg_grad.dir = LV_GRAD_DIR_VER;
        else if(fabsf(dx) >= 1.0f && fabsf(dy) < 1.0f) dsc.bg_grad.dir = LV_GRAD_DIR_HOR;
        else dsc.bg_grad.dir = LV_GRAD_DIR_HOR;

        for(uint32_t i = 0; i < n && i < LV_GRADIENT_MAX_STOPS; i++) {
            const auto & cp    = gradient.color_points[i];
            dsc.bg_grad.stops[i].color = to_lv(cp.color);
            dsc.bg_grad.stops[i].opa   = cp.color.alpha;
            dsc.bg_grad.stops[i].frac  = (uint8_t)(LV_CLAMP(cp.offset, 0.0f, 1.0f) * 255.0f);
        }
        dsc.bg_grad.stops_count = (uint8_t)n;
    }

    lv_area_t box;
    pos_to_area(layer.border_box, box);
    lv_draw_rect(m_layer, &dsc, &box);
}

void LVGLDocumentContainer::draw_radial_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                                 const litehtml::background_layer::radial_gradient & gradient)
{
    if(!m_layer) return;
    /* LVGL software rect draw only supports linear gradients; approximate
       with the gradient's first/last color as a solid fill. */
    lv_color_t c = gradient.color_points.empty() ? lv_color_black() : to_lv(gradient.color_points.back().color);
    draw_solid_fill(hdc, layer, gradient.color_points.empty() ? litehtml::web_color() : gradient.color_points.back().color);
    LV_UNUSED(c);
}

void LVGLDocumentContainer::draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                                const litehtml::background_layer::conic_gradient & gradient)
{
    if(!m_layer) return;
    lv_color_t c = gradient.color_points.empty() ? lv_color_black() : to_lv(gradient.color_points.back().color);
    draw_solid_fill(hdc, layer, gradient.color_points.empty() ? litehtml::web_color() : gradient.color_points.back().color);
    LV_UNUSED(c);
}

/* ---- draw: borders ----------------------------------------------------- */

void LVGLDocumentContainer::draw_borders(litehtml::uint_ptr hdc, const litehtml::borders & b,
                                         const litehtml::position & draw_pos, bool root)
{
    if(!m_layer) return;
    lv_area_t box;
    pos_to_area(draw_pos, box);

    auto draw_side = [&](lv_coord_t w, lv_color_t col, lv_area_t side) {
        if(w <= 0) return;
        lv_draw_rect_dsc_t dsc;
        lv_draw_rect_dsc_init(&dsc);
        dsc.bg_color = col;
        dsc.bg_opa   = LV_OPA_COVER;
        lv_draw_rect(m_layer, &dsc, &side);
    };

    lv_coord_t W = lv_area_get_width(&box);
    lv_coord_t H = lv_area_get_height(&box);

    if((int)b.top.width > 0) {
        lv_area_t s = {box.x1, box.y1, box.x2, box.y1 + (lv_coord_t)b.top.width - 1};
        draw_side((lv_coord_t)b.top.width, to_lv(b.top.color), s);
    }
    if((int)b.bottom.width > 0) {
        lv_area_t s = {box.x1, box.y2 - (lv_coord_t)b.bottom.width + 1, box.x2, box.y2};
        draw_side((lv_coord_t)b.bottom.width, to_lv(b.bottom.color), s);
    }
    if((int)b.left.width > 0) {
        lv_area_t s = {box.x1, box.y1, box.x1 + (lv_coord_t)b.left.width - 1, box.y2};
        draw_side((lv_coord_t)b.left.width, to_lv(b.left.color), s);
    }
    if((int)b.right.width > 0) {
        lv_area_t s = {box.x2 - (lv_coord_t)b.right.width + 1, box.y1, box.x2, box.y2};
        draw_side((lv_coord_t)b.right.width, to_lv(b.right.color), s);
    }
    LV_UNUSED(W);
    LV_UNUSED(H);
}

/* ---- misc callbacks ---------------------------------------------------- */

void LVGLDocumentContainer::set_caption(const char * caption)        { LV_UNUSED(caption); }
void LVGLDocumentContainer::set_base_url(const char * base_url)       { LV_UNUSED(base_url); }
void LVGLDocumentContainer::link(const std::shared_ptr<litehtml::document> & doc, const litehtml::element::ptr & el)
{
    LV_UNUSED(doc);
    LV_UNUSED(el);
}
void LVGLDocumentContainer::on_anchor_click(const char * url, const litehtml::element::ptr & el)
{
    LV_UNUSED(url);
    LV_UNUSED(el);
}
bool LVGLDocumentContainer::on_element_click(const litehtml::element::ptr & el)
{
    if(m_on_click) {
        return m_on_click(el);
    }
    return false;   /* not consumed → let litehtml propagate to parent */
}
void LVGLDocumentContainer::on_mouse_event(const litehtml::element::ptr & el, litehtml::mouse_event event)
{
    LV_UNUSED(el);
    LV_UNUSED(event);
}
void LVGLDocumentContainer::set_cursor(const char * cursor) { LV_UNUSED(cursor); }

void LVGLDocumentContainer::transform_text(std::string & text, litehtml::text_transform tt)
{
    switch(tt) {
        case litehtml::text_transform_uppercase:
            std::transform(text.begin(), text.end(), text.begin(), ::toupper);
            break;
        case litehtml::text_transform_lowercase:
            std::transform(text.begin(), text.end(), text.begin(), ::tolower);
            break;
        case litehtml::text_transform_capitalize:
            if(!text.empty()) text[0] = (char)::toupper((unsigned char)text[0]);
            break;
        default:
            break;
    }
}

void LVGLDocumentContainer::import_css(std::string & text, const std::string & url, std::string & baseurl)
{
    LV_UNUSED(url);
    LV_UNUSED(baseurl);
    text.clear(); /* no external CSS import in this build */
}

void LVGLDocumentContainer::set_clip(const litehtml::position & pos, const litehtml::border_radiuses & bdr_radius)
{
    if(!m_layer) return;
    lv_area_t clip;
    pos_to_area(pos, clip);
    m_clip_stack.push_back(m_layer->_clip_area);
    lv_area_t inter;
    if(lv_area_intersect(&inter, &m_layer->_clip_area, &clip)) {
        m_layer->_clip_area = inter;
    }
}

void LVGLDocumentContainer::del_clip()
{
    if(!m_layer || m_clip_stack.empty()) return;
    m_layer->_clip_area = m_clip_stack.back();
    m_clip_stack.pop_back();
}

void LVGLDocumentContainer::get_viewport(litehtml::position & viewport) const
{
    lv_display_t * disp = lv_display_get_default();
    if(disp) {
        lv_coord_t w, h;
        w = lv_display_get_horizontal_resolution(disp);
        h = lv_display_get_vertical_resolution(disp);
        viewport.width  = w;
        viewport.height = h;
    }
    else {
        viewport.width  = 800;
        viewport.height = 480;
    }
    viewport.x = 0;
    viewport.y = 0;
}

litehtml::element::ptr LVGLDocumentContainer::create_element(const char * tag_name,
                                                             const litehtml::string_map & attributes,
                                                             const std::shared_ptr<litehtml::document> & doc)
{
    LV_UNUSED(tag_name);
    LV_UNUSED(attributes);
    LV_UNUSED(doc);
    return nullptr; /* use default element handling */
}

void LVGLDocumentContainer::get_media_features(litehtml::media_features & media) const
{
    media.type         = litehtml::media_type_screen;
    media.color        = 8;
    media.monochrome   = 0;
    media.resolution   = 96;
    lv_display_t * disp = lv_display_get_default();
    if(disp) {
        lv_coord_t w, h;
        w = lv_display_get_horizontal_resolution(disp);
        h = lv_display_get_vertical_resolution(disp);
        media.width       = w;
        media.height      = h;
        media.device_width  = w;
        media.device_height = h;
    }
    else {
        media.width = media.device_width = 800;
        media.height = media.device_height = 480;
    }
}

void LVGLDocumentContainer::get_language(std::string & language, std::string & culture) const
{
    language = "en";
    culture  = "US";
}
