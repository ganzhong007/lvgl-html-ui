#ifndef LVGL_HTML_CONTAINER_H
#define LVGL_HTML_CONTAINER_H

#include "litehtml.h"
#include "lvgl.h"
#include <unordered_map>
#include <map>
#include <string>
#include <vector>
#include <functional>

/**
 * LVGLDocumentContainer bridges litehtml's document_container callback
 * interface to LVGL's draw API. The litehtml document is rendered directly
 * into the LVGL draw context (which is GPU-accelerated by the NanoVG
 * backend on the Mali-400), so no intermediate framebuffer is needed.
 */
class LVGLDocumentContainer : public litehtml::document_container {
  public:
    lv_layer_t *    m_layer = nullptr;      /* set before doc->draw() */
    lv_coord_t      m_origin_x = 0;         /* widget screen position */
    lv_coord_t      m_origin_y = 0;

    std::unordered_map<std::string, const lv_font_t *> m_fonts;

    struct CachedImage {
        lv_image_dsc_t dsc;
        uint8_t *      data = nullptr;
        bool           ok   = false;
    };
    std::map<std::string, CachedImage> m_images;

    std::vector<lv_area_t> m_clip_stack;

    LVGLDocumentContainer()  = default;
    ~LVGLDocumentContainer() override;

    /* helpers */
    const lv_font_t *   font_for(const litehtml::font_description & descr);
    static lv_color_t   to_lv(const litehtml::web_color & c);
    void                pos_to_area(const litehtml::position & pos, lv_area_t & area) const;

    /* Called from on_element_click() with the litehtml element under the
       cursor at click time. Receivers should return true if they consumed
       the click (stops propagation). Default: no-op. */
    using click_callback_t = std::function<bool(const litehtml::element::ptr &)>;
    click_callback_t     m_on_click;

    /* document_container interface */
    litehtml::uint_ptr  create_font(const litehtml::font_description & descr,
                                    const litehtml::document * doc,
                                    litehtml::font_metrics * fm) override;
    void                delete_font(litehtml::uint_ptr hFont) override;
    litehtml::pixel_t   text_width(const char * text, litehtml::uint_ptr hFont) override;
    void                draw_text(litehtml::uint_ptr hdc, const char * text, litehtml::uint_ptr hFont,
                                  litehtml::web_color color, const litehtml::position & pos) override;
    litehtml::pixel_t   pt_to_px(float pt) const override;
    litehtml::pixel_t   get_default_font_size() const override;
    const char *        get_default_font_name() const override;
    void                draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker & marker) override;
    void                load_image(const char * src, const char * baseurl, bool redraw_on_ready) override;
    void                get_image_size(const char * src, const char * baseurl, litehtml::size & sz) override;
    void                draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                   const std::string & url, const std::string & base_url) override;
    void                draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                        const litehtml::web_color & color) override;
    void                draw_linear_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                             const litehtml::background_layer::linear_gradient & gradient) override;
    void                draw_radial_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                             const litehtml::background_layer::radial_gradient & gradient) override;
    void                draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer & layer,
                                            const litehtml::background_layer::conic_gradient & gradient) override;
    void                draw_borders(litehtml::uint_ptr hdc, const litehtml::borders & borders,
                                     const litehtml::position & draw_pos, bool root) override;
    void                set_caption(const char * caption) override;
    void                set_base_url(const char * base_url) override;
    void                link(const std::shared_ptr<litehtml::document> & doc,
                             const litehtml::element::ptr & el) override;
    void                on_anchor_click(const char * url, const litehtml::element::ptr & el) override;
    bool                on_element_click(const litehtml::element::ptr & el) override;
    void                on_mouse_event(const litehtml::element::ptr & el, litehtml::mouse_event event) override;
    void                set_cursor(const char * cursor) override;
    void                transform_text(std::string & text, litehtml::text_transform tt) override;
    void                import_css(std::string & text, const std::string & url, std::string & baseurl) override;
    void                set_clip(const litehtml::position & pos, const litehtml::border_radiuses & bdr_radius) override;
    void                del_clip() override;
    void                get_viewport(litehtml::position & viewport) const override;
    litehtml::element::ptr create_element(const char * tag_name, const litehtml::string_map & attributes,
                                          const std::shared_ptr<litehtml::document> & doc) override;
    void                get_media_features(litehtml::media_features & media) const override;
    void                get_language(std::string & language, std::string & culture) const override;
};

#endif /* LVGL_HTML_CONTAINER_H */
