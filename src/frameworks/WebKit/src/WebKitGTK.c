#include "WebKitGTK.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Keep Linux headers and GTK types out of Darling's macOS SDK build. */
typedef struct _GdkPixbuf GdkPixbuf;
typedef struct {
    double red;
    double green;
    double blue;
    double alpha;
} GdkRGBA;
typedef struct {
    unsigned int domain;
    int code;
    char *message;
} GError;
typedef struct _GAsyncResult GAsyncResult;
typedef struct _GCancellable GCancellable;
typedef struct _GObject GObject;
typedef struct _GBytes GBytes;
typedef struct _GDateTime GDateTime;
typedef struct _GUri GUri;
typedef struct _WebKitWebResource WebKitWebResource;
typedef struct _GDateTime GDateTime;
typedef struct _WebKitFeatureList WebKitFeatureList;
typedef struct _WebKitFeature WebKitFeature;
typedef struct _GInputStream GInputStream;
typedef struct _WebKitURISchemeRequest WebKitURISchemeRequest;
typedef struct _GList { void *data; struct _GList *next, *prev; } GList;
typedef struct { char *str; size_t len, allocated_len; } GString;
typedef struct _WebKitWebsiteDataManager WebKitWebsiteDataManager;
typedef struct _WebKitCookieManager WebKitCookieManager;
typedef struct _SoupCookie SoupCookie;
typedef struct _WebKitWebContext WebKitWebContext;
typedef struct _WebKitITPFirstParty WebKitITPFirstParty;
typedef struct _WebKitITPThirdParty WebKitITPThirdParty;
typedef struct _JSCContext JSCContext;
typedef struct _JSCValue JSCValue;
typedef void (*GAsyncReadyCallback)(GObject *, GAsyncResult *, void *);
typedef struct _GClosure GClosure;
typedef struct _cairo cairo_t;
typedef struct _cairo_surface cairo_surface_t;
typedef int (*CairoWriteCallback)(void *, const unsigned char *, unsigned int);
typedef struct _GMainContext GMainContext;
typedef struct _GtkWidget GtkWidget;
typedef struct _GdkWindow GdkWindow;
typedef struct _GdkDisplay GdkDisplay;
typedef struct _GdkDevice GdkDevice;
typedef struct _GdkSeat GdkSeat;
typedef struct _GdkKeymap GdkKeymap;
typedef struct {
    unsigned keycode;
    int group;
    int level;
} GdkKeymapKey;
typedef union _GdkEvent GdkEvent;

/* Public GTK 3 GdkEventButton ABI. The event itself is allocated by GDK. */
typedef struct {
    int type;
    GdkWindow *window;
    int8_t sendEvent;
    uint32_t time;
    double x;
    double y;
    double *axes;
    unsigned state;
    unsigned button;
    GdkDevice *device;
    double xRoot;
    double yRoot;
} GdkEventButton;

typedef struct {
    int type;
    GdkWindow *window;
    int8_t sendEvent;
    uint32_t time;
    double x;
    double y;
    double *axes;
    unsigned state;
    int16_t isHint;
    GdkDevice *device;
    double xRoot;
    double yRoot;
} GdkEventMotion;

typedef struct {
    int type;
    GdkWindow *window;
    int8_t sendEvent;
    uint32_t time;
    double x;
    double y;
    unsigned state;
    int direction;
    GdkDevice *device;
    double xRoot;
    double yRoot;
    double deltaX;
    double deltaY;
} GdkEventScroll;

typedef struct {
    int type;
    GdkWindow *window;
    int8_t sendEvent;
    uint32_t time;
    unsigned state;
    unsigned keyval;
    int length;
    char *string;
    uint16_t hardwareKeycode;
    uint8_t group;
} GdkEventKey;

enum {
    GdkKeyPress = 8,
    GdkKeyRelease = 9,
    GdkMotionNotify = 3,
    GdkScroll = 31,
    GdkScrollSmooth = 4,
    GdkButtonPress = 4,
    GdkDoubleButtonPress = 5,
    GdkTripleButtonPress = 6,
    GdkButtonRelease = 7,
    GdkShiftMask = 1 << 0,
    GdkControlMask = 1 << 2,
    GdkMod1Mask = 1 << 3,
    GdkButton1Mask = 1 << 8,
    GdkMetaMask = 1 << 28,
};
typedef struct _GtkContainer GtkContainer;
typedef struct _GtkOffscreenWindow GtkOffscreenWindow;
typedef struct _WebKitWebView WebKitWebView;
typedef struct _WebKitWebInspector WebKitWebInspector;
typedef struct _WebKitSettings WebKitSettings;
typedef struct _WebKitFindController WebKitFindController;
typedef struct _WebKitUserContentManager WebKitUserContentManager;
typedef struct _WebKitUserScript WebKitUserScript;
typedef struct _WebKitJavascriptResult WebKitJavascriptResult;
typedef struct _WebKitScriptMessageReply WebKitScriptMessageReply;
typedef struct _WebKitScriptDialog WebKitScriptDialog;

struct PageMessageReply {
    WebKitScriptMessageReply *reply;
    JSCContext *context;
};

struct MessageHandler {
    struct MessageHandler *next;
    WebKitGTKView *view;
    unsigned long signal;
    const char *world;
    int withReply;
    char name[];
};
typedef struct _WebKitBackForwardList WebKitBackForwardList;
typedef struct _WebKitBackForwardListItem WebKitBackForwardListItem;
typedef struct _WebKitPolicyDecision WebKitPolicyDecision;
typedef struct _WebKitNavigationPolicyDecision WebKitNavigationPolicyDecision;
typedef struct _WebKitNavigationAction WebKitNavigationAction;
typedef struct _WebKitURIRequest WebKitURIRequest;
typedef struct _SoupMessageHeaders SoupMessageHeaders;
typedef void (*SoupHeadersCallback)(const char *, const char *, void *);
typedef struct _WebKitURIResponse WebKitURIResponse;
typedef struct _WebKitWebResource WebKitWebResource;
typedef struct _WebKitResponsePolicyDecision WebKitResponsePolicyDecision;

#define WEBKIT_GTK_FUNCTIONS(X) \
    X(int, gtk_init_check, (int *, char ***)) \
    X(GtkWidget *, gtk_offscreen_window_new, (void)) \
    X(GdkPixbuf *, gtk_offscreen_window_get_pixbuf, (GtkOffscreenWindow *)) \
    X(void, gtk_container_add, (GtkContainer *, GtkWidget *)) \
    X(void, gtk_widget_show_all, (GtkWidget *)) \
    X(GdkWindow *, gtk_widget_get_window, (GtkWidget *)) \
    X(GdkDisplay *, gtk_widget_get_display, (GtkWidget *)) \
    X(void, gtk_widget_grab_focus, (GtkWidget *)) \
    X(int, gtk_widget_event, (GtkWidget *, GdkEvent *)) \
    X(GdkSeat *, gdk_display_get_default_seat, (GdkDisplay *)) \
    X(GdkDevice *, gdk_seat_get_pointer, (GdkSeat *)) \
    X(GdkDevice *, gdk_seat_get_keyboard, (GdkSeat *)) \
    X(unsigned, gdk_unicode_to_keyval, (uint32_t)) \
    X(GdkKeymap *, gdk_keymap_get_for_display, (GdkDisplay *)) \
    X(int, gdk_keymap_get_entries_for_keyval, (GdkKeymap *, unsigned, GdkKeymapKey **, int *)) \
    X(GdkEvent *, gdk_event_new, (int)) \
    X(void, gdk_event_set_device, (GdkEvent *, GdkDevice *)) \
    X(void, gdk_event_free, (GdkEvent *)) \
    X(int64_t, g_get_monotonic_time, (void)) \
    X(void *, g_object_ref, (void *)) \
    X(void, gtk_widget_destroy, (GtkWidget *)) \
    X(void, gtk_widget_set_size_request, (GtkWidget *, int, int)) \
    X(int, g_main_context_iteration, (GMainContext *, int)) \
    X(int, gdk_pixbuf_get_width, (const GdkPixbuf *)) \
    X(int, gdk_pixbuf_get_height, (const GdkPixbuf *)) \
    X(GdkPixbuf *, gdk_pixbuf_new_subpixbuf, (GdkPixbuf *, int, int, int, int)) \
    X(GdkPixbuf *, gdk_pixbuf_scale_simple, (const GdkPixbuf *, int, int, int)) \
    X(GdkPixbuf *, gdk_pixbuf_get_from_surface, (cairo_surface_t *, int, int, int, int)) \
    X(int, cairo_image_surface_get_width, (cairo_surface_t *)) \
    X(int, cairo_image_surface_get_height, (cairo_surface_t *)) \
    X(void, cairo_surface_destroy, (cairo_surface_t *)) \
    X(void, webkit_web_view_get_snapshot, (WebKitWebView *, int, int, GCancellable *, GAsyncReadyCallback, void *)) \
    X(cairo_surface_t *, webkit_web_view_get_snapshot_finish, (WebKitWebView *, GAsyncResult *, GError **)) \
    X(cairo_surface_t *, cairo_image_surface_create, (int, int, int)) \
    X(int, cairo_surface_write_to_png_stream, (cairo_surface_t *, CairoWriteCallback, void *)) \
    X(cairo_t *, cairo_create, (cairo_surface_t *)) \
    X(void, cairo_destroy, (cairo_t *)) \
    X(void, cairo_paint, (cairo_t *)) \
    X(void, gdk_cairo_set_source_pixbuf, (cairo_t *, const GdkPixbuf *, double, double)) \
    X(unsigned long, g_signal_connect_data, (void *, const char *, void (*)(void), void *, void (*)(void *, GClosure *), int)) \
    X(unsigned long, g_signal_connect_object, (void *, const char *, void (*)(void), void *, int)) \
    X(void *, g_object_get_data, (void *, const char *)) \
    X(void, g_object_set_data, (void *, const char *, void *)) \
    X(void, g_object_unref, (void *)) \
    X(GBytes *, g_bytes_new, (const void *, size_t)) \
    X(void, g_bytes_unref, (GBytes *)) \
    X(void, g_free, (void *)) \
    X(GList *, g_list_prepend, (GList *, void *)) \
    X(GUri *, g_uri_parse, (const char *, unsigned, GError **)) \
    X(const char *, g_uri_get_host, (GUri *)) \
    X(void, g_uri_unref, (GUri *)) \
    X(char *, g_ascii_strdown, (const char *, intptr_t)) \
    X(const char *, soup_tld_get_base_domain, (const char *, GError **)) \
    X(WebKitWebResource *, webkit_web_view_get_main_resource, (WebKitWebView *)) \
    X(const char *, webkit_web_resource_get_uri, (WebKitWebResource *)) \
    X(GInputStream *, g_memory_input_stream_new_from_data, (const void *, long, void (*)(void *))) \
    X(uint32_t, g_quark_from_static_string, (const char *)) \
    X(GError *, g_error_new_literal, (uint32_t, int, const char *)) \
    X(void, g_error_free, (GError *)) \
    X(void, g_list_free_full, (GList *, void (*)(void *))) \
    X(int64_t, g_date_time_to_unix, (GDateTime *)) \
    X(GString *, g_string_new, (const char *)) \
    X(GString *, g_string_append_len, (GString *, const char *, intptr_t)) \
    X(void, g_string_append_printf, (GString *, const char *, ...)) \
    X(char *, g_string_free, (GString *, int)) \
    X(int, jsc_value_is_undefined, (JSCValue *)) \
    X(int, jsc_value_is_boolean, (JSCValue *)) \
    X(int, jsc_value_is_number, (JSCValue *)) \
    X(int, jsc_value_is_string, (JSCValue *)) \
    X(JSCContext *, jsc_value_get_context, (JSCValue *)) \
    X(JSCValue *, jsc_value_new_string, (JSCContext *, const char *)) \
    X(char *, jsc_value_to_string, (JSCValue *)) \
    X(char *, jsc_value_to_json, (JSCValue *, unsigned int)) \
    X(WebKitFindController *, webkit_web_view_get_find_controller, (WebKitWebView *)) \
    X(void, webkit_find_controller_search, (WebKitFindController *, const char *, unsigned, unsigned)) \
    X(void, webkit_find_controller_search_finish, (WebKitFindController *)) \
    X(GtkWidget *, webkit_web_view_new, (void)) \
    X(void, webkit_web_context_set_spell_checking_enabled, (WebKitWebContext *, int)) \
    X(WebKitWebContext *, webkit_web_view_get_context, (WebKitWebView *)) \
    X(void, webkit_web_context_register_uri_scheme, (WebKitWebContext *, const char *, void (*)(WebKitURISchemeRequest *, void *), void *, void (*)(void *))) \
    X(const char *, webkit_uri_scheme_request_get_uri, (WebKitURISchemeRequest *)) \
    X(void, webkit_uri_scheme_request_finish, (WebKitURISchemeRequest *, GInputStream *, int64_t, const char *)) \
    X(void, webkit_uri_scheme_request_finish_error, (WebKitURISchemeRequest *, GError *)) \
    X(WebKitWebContext *, webkit_web_context_new_ephemeral, (void)) \
    X(WebKitWebsiteDataManager *, webkit_website_data_manager_new, (const char *, ...)) \
    X(WebKitWebContext *, webkit_web_context_new_with_website_data_manager, (WebKitWebsiteDataManager *)) \
    X(GtkWidget *, webkit_web_view_new_with_context, (WebKitWebContext *)) \
    X(WebKitUserContentManager *, webkit_web_view_get_user_content_manager, (WebKitWebView *)) \
    X(WebKitUserScript *, webkit_user_script_new, (const char *, int, int, const char *const *, const char *const *)) \
    X(WebKitUserScript *, webkit_user_script_new_for_world, (const char *, int, int, const char *, const char *const *, const char *const *)) \
    X(void, webkit_user_script_unref, (WebKitUserScript *)) \
    X(void, webkit_user_content_manager_add_script, (WebKitUserContentManager *, WebKitUserScript *)) \
    X(int, webkit_user_content_manager_register_script_message_handler, (WebKitUserContentManager *, const char *)) \
    X(int, webkit_user_content_manager_register_script_message_handler_with_reply, (WebKitUserContentManager *, const char *, const char *)) \
    X(WebKitScriptMessageReply *, webkit_script_message_reply_ref, (WebKitScriptMessageReply *)) \
    X(void, webkit_script_message_reply_unref, (WebKitScriptMessageReply *)) \
    X(void, webkit_script_message_reply_return_value, (WebKitScriptMessageReply *, JSCValue *)) \
    X(void, webkit_script_message_reply_return_error_message, (WebKitScriptMessageReply *, const char *)) \
    X(JSCValue *, jsc_value_new_from_json, (JSCContext *, const char *)) \
    X(int, webkit_user_content_manager_register_script_message_handler_in_world, (WebKitUserContentManager *, const char *, const char *)) \
    X(void, webkit_user_content_manager_unregister_script_message_handler_in_world, (WebKitUserContentManager *, const char *, const char *)) \
    X(void, webkit_user_content_manager_unregister_script_message_handler, (WebKitUserContentManager *, const char *)) \
    X(JSCValue *, webkit_javascript_result_get_js_value, (WebKitJavascriptResult *)) \
    X(void, g_signal_handler_disconnect, (void *, unsigned long)) \
    X(int, webkit_script_dialog_get_dialog_type, (WebKitScriptDialog *)) \
    X(const char *, webkit_script_dialog_get_message, (WebKitScriptDialog *)) \
    X(const char *, webkit_script_dialog_prompt_get_default_text, (WebKitScriptDialog *)) \
    X(void, webkit_script_dialog_confirm_set_confirmed, (WebKitScriptDialog *, int)) \
    X(void, webkit_script_dialog_prompt_set_text, (WebKitScriptDialog *, const char *)) \
    X(WebKitScriptDialog *, webkit_script_dialog_ref, (WebKitScriptDialog *)) \
    X(void, webkit_script_dialog_unref, (WebKitScriptDialog *)) \
    X(void, webkit_script_dialog_close, (WebKitScriptDialog *)) \
    X(void, webkit_user_content_manager_remove_all_scripts, (WebKitUserContentManager *)) \
    X(WebKitNavigationAction *, webkit_navigation_policy_decision_get_navigation_action, (WebKitNavigationPolicyDecision *)) \
    X(WebKitURIRequest *, webkit_navigation_action_get_request, (WebKitNavigationAction *)) \
    X(int, webkit_navigation_action_get_navigation_type, (WebKitNavigationAction *)) \
    X(unsigned, webkit_navigation_action_get_mouse_button, (WebKitNavigationAction *)) \
    X(unsigned, webkit_navigation_action_get_modifiers, (WebKitNavigationAction *)) \
    X(WebKitURIRequest *, webkit_uri_request_new, (const char *)) \
    X(void, webkit_web_view_load_request, (WebKitWebView *, WebKitURIRequest *)) \
    X(void, soup_message_headers_replace, (SoupMessageHeaders *, const char *, const char *)) \
    X(const char *, webkit_uri_request_get_uri, (WebKitURIRequest *)) \
    X(const char *, webkit_uri_request_get_http_method, (WebKitURIRequest *)) \
    X(SoupMessageHeaders *, webkit_uri_request_get_http_headers, (WebKitURIRequest *)) \
    X(SoupMessageHeaders *, webkit_uri_response_get_http_headers, (WebKitURIResponse *)) \
    X(void, soup_message_headers_foreach, (SoupMessageHeaders *, SoupHeadersCallback, void *)) \
    X(WebKitURIResponse *, webkit_response_policy_decision_get_response, (WebKitResponsePolicyDecision *)) \
    X(int, webkit_response_policy_decision_is_main_frame_main_resource, (WebKitResponsePolicyDecision *)) \
    X(int, webkit_response_policy_decision_is_mime_type_supported, (WebKitResponsePolicyDecision *)) \
    X(const char *, webkit_uri_response_get_uri, (WebKitURIResponse *)) \
    X(const char *, webkit_uri_response_get_mime_type, (WebKitURIResponse *)) \
    X(unsigned, webkit_uri_response_get_status_code, (WebKitURIResponse *)) \
    X(uint64_t, webkit_uri_response_get_content_length, (WebKitURIResponse *)) \
    X(void, webkit_policy_decision_use, (WebKitPolicyDecision *)) \
    X(void, webkit_policy_decision_ignore, (WebKitPolicyDecision *)) \
    X(void, webkit_web_view_set_zoom_level, (WebKitWebView *, double)) \
    X(WebKitWebInspector *, webkit_web_view_get_inspector, (WebKitWebView *)) \
    X(void, webkit_web_inspector_show, (WebKitWebInspector *)) \
    X(void, webkit_web_inspector_close, (WebKitWebInspector *)) \
    X(int, webkit_settings_get_enable_developer_extras, (WebKitSettings *)) \
    X(void, webkit_settings_set_enable_developer_extras, (WebKitSettings *, int)) \
    X(WebKitSettings *, webkit_web_view_get_settings, (WebKitWebView *)) \
    X(void, webkit_settings_set_user_agent, (WebKitSettings *, const char *)) \
    X(void, webkit_settings_set_enable_back_forward_navigation_gestures, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_enable_tabs_to_links, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_javascript_can_open_windows_automatically, (WebKitSettings *, int)) \
    X(const char *, webkit_settings_get_user_agent, (WebKitSettings *)) \
    X(void, webkit_settings_set_enable_javascript_markup, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_minimum_font_size, (WebKitSettings *, unsigned)) \
    X(void, webkit_settings_set_default_font_family, (WebKitSettings *, const char *)) \
    X(void, webkit_settings_set_monospace_font_family, (WebKitSettings *, const char *)) \
    X(void, webkit_settings_set_default_font_size, (WebKitSettings *, unsigned)) \
    X(void, webkit_settings_set_default_monospace_font_size, (WebKitSettings *, unsigned)) \
    X(void, webkit_settings_set_zoom_text_only, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_enable_media_stream, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_enable_fullscreen, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_enable_mediasource, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_enable_javascript, (WebKitSettings *, int)) \
    X(void, webkit_settings_set_draw_compositing_indicators, (WebKitSettings *, int)) \
    X(WebKitWebsiteDataManager *, webkit_web_view_get_website_data_manager, (WebKitWebView *)) \
    X(WebKitCookieManager *, webkit_website_data_manager_get_cookie_manager, (WebKitWebsiteDataManager *)) \
    X(void, webkit_cookie_manager_set_accept_policy, (WebKitCookieManager *, int)) \
    X(void, webkit_cookie_manager_get_cookies, (WebKitCookieManager *, const char *, GCancellable *, GAsyncReadyCallback, void *)) \
    X(void, webkit_cookie_manager_get_all_cookies, (WebKitCookieManager *, GCancellable *, GAsyncReadyCallback, void *)) \
    X(GList *, webkit_cookie_manager_get_cookies_finish, (WebKitCookieManager *, GAsyncResult *, GError **)) \
    X(GList *, webkit_cookie_manager_get_all_cookies_finish, (WebKitCookieManager *, GAsyncResult *, GError **)) \
    X(const char *, soup_cookie_get_name, (SoupCookie *)) \
    X(const char *, soup_cookie_get_value, (SoupCookie *)) \
    X(const char *, soup_cookie_get_domain, (SoupCookie *)) \
    X(const char *, soup_cookie_get_path, (SoupCookie *)) \
    X(int, soup_cookie_get_secure, (SoupCookie *)) \
    X(int, soup_cookie_get_http_only, (SoupCookie *)) \
    X(GDateTime *, soup_cookie_get_expires, (SoupCookie *)) \
    X(void, soup_cookie_free, (void *)) \
    X(void, webkit_website_data_manager_set_itp_enabled, (WebKitWebsiteDataManager *, int)) \
    X(void, webkit_website_data_manager_get_itp_summary, (WebKitWebsiteDataManager *, GCancellable *, GAsyncReadyCallback, void *)) \
    X(GList *, webkit_website_data_manager_get_itp_summary_finish, (WebKitWebsiteDataManager *, GAsyncResult *, GError **)) \
    X(const char *, webkit_itp_third_party_get_domain, (WebKitITPThirdParty *)) \
    X(GList *, webkit_itp_third_party_get_first_parties, (WebKitITPThirdParty *)) \
    X(void, webkit_itp_third_party_unref, (void *)) \
    X(const char *, webkit_itp_first_party_get_domain, (WebKitITPFirstParty *)) \
    X(int, webkit_itp_first_party_get_website_data_access_allowed, (WebKitITPFirstParty *)) \
    X(GDateTime *, webkit_itp_first_party_get_last_update_time, (WebKitITPFirstParty *)) \
    X(void, webkit_settings_set_hardware_acceleration_policy, (WebKitSettings *, int)) \
    X(void, webkit_web_view_set_editable, (WebKitWebView *, int)) \
    X(void, webkit_web_view_set_background_color, (WebKitWebView *, const GdkRGBA *)) \
    X(void, webkit_web_view_set_custom_charset, (WebKitWebView *, const char *)) \
    X(void, webkit_web_view_load_uri, (WebKitWebView *, const char *)) \
    X(void, webkit_web_view_load_bytes, (WebKitWebView *, GBytes *, const char *, const char *, const char *)) \
    X(void, webkit_web_view_load_alternate_html, (WebKitWebView *, const char *, const char *, const char *)) \
    X(void, webkit_web_view_load_html, (WebKitWebView *, const char *, const char *)) \
    X(void, webkit_web_view_evaluate_javascript, (WebKitWebView *, const char *, intptr_t, const char *, const char *, GCancellable *, GAsyncReadyCallback, void *)) \
    X(unsigned int, webkit_network_error_quark, (void)) \
    X(unsigned int, webkit_policy_error_quark, (void)) \
    X(unsigned int, g_io_error_quark, (void)) \
    X(unsigned int, webkit_javascript_error_quark, (void)) \
    X(void, webkit_web_view_call_async_javascript_function, (WebKitWebView *, const char *, intptr_t, void *, const char *, const char *, GCancellable *, GAsyncReadyCallback, void *)) \
    X(JSCValue *, webkit_web_view_call_async_javascript_function_finish, (WebKitWebView *, GAsyncResult *, GError **)) \
    X(JSCValue *, webkit_web_view_evaluate_javascript_finish, (WebKitWebView *, GAsyncResult *, GError **)) \
    X(void, webkit_web_view_stop_loading, (WebKitWebView *)) \
    X(void, webkit_web_view_reload_bypass_cache, (WebKitWebView *)) \
    X(void, webkit_web_view_reload, (WebKitWebView *)) \
    X(WebKitBackForwardList *, webkit_web_view_get_back_forward_list, (WebKitWebView *)) \
    X(WebKitBackForwardListItem *, webkit_back_forward_list_get_nth_item, (WebKitBackForwardList *, int)) \
    X(const char *, webkit_back_forward_list_item_get_uri, (WebKitBackForwardListItem *)) \
    X(const char *, webkit_back_forward_list_item_get_original_uri, (WebKitBackForwardListItem *)) \
    X(const char *, webkit_back_forward_list_item_get_title, (WebKitBackForwardListItem *)) \
    X(void, webkit_web_view_go_to_back_forward_list_item, (WebKitWebView *, WebKitBackForwardListItem *)) \
    X(void, webkit_web_view_go_back, (WebKitWebView *)) \
    X(void, webkit_web_view_go_forward, (WebKitWebView *)) \
    X(const char *, webkit_web_view_get_uri, (WebKitWebView *)) \
    X(const char *, webkit_web_view_get_title, (WebKitWebView *)) \
    X(double, webkit_web_view_get_estimated_load_progress, (WebKitWebView *)) \
    X(int, webkit_web_view_is_loading, (WebKitWebView *)) \
    X(int, webkit_web_view_is_playing_audio, (WebKitWebView *)) \
    X(void, webkit_web_view_set_is_muted, (WebKitWebView *, int)) \
    X(int, webkit_web_view_get_camera_capture_state, (WebKitWebView *)) \
    X(int, webkit_web_view_get_microphone_capture_state, (WebKitWebView *)) \
    X(void, webkit_web_view_set_camera_capture_state, (WebKitWebView *, int)) \
    X(void, webkit_web_view_set_microphone_capture_state, (WebKitWebView *, int)) \
    X(void, webkit_web_view_set_display_capture_state, (WebKitWebView *, int)) \
    X(int, webkit_web_view_get_tls_info, (WebKitWebView *, void **, unsigned *)) \
    X(int, webkit_website_data_manager_get_tls_errors_policy, (WebKitWebsiteDataManager *)) \
    X(int, webkit_web_view_can_go_back, (WebKitWebView *)) \
    X(int, webkit_web_view_can_go_forward, (WebKitWebView *))

static struct {
#define DECLARE(result, name, arguments) result (*name) arguments;
    WEBKIT_GTK_FUNCTIONS(DECLARE)
#undef DECLARE
} api;

struct WebKitGTKView {
    GtkWidget *window;
    WebKitWebView *webView;
    unsigned long paintRevision;
    WebKitGTKBinaryReply findReply;
    void *findData;
    struct MessageHandler *messageHandlers;
    WebKitGTKMessageObserver messageObserver;
    WebKitGTKDialogObserver dialogObserver;
    void *dialogObserverData;
    void *messageObserverData;
    unsigned long historyRevision;
    uint32_t nextHistoryIdentifier;
    WebKitGTKLoadObserver loadObserver;
    WebKitGTKPolicyObserver policyObserver;
    void *policyObserverData;
    void *loadObserverData;
    int loadFailed;
    int insecureContent;
    int inFullscreen;
    unsigned mouseButtons;
    unsigned storageBlockingPolicy;
    unsigned cookieAcceptPolicy;
    uint32_t enabledStorageFeatures;
    GList *subresourceDomains;
    unsigned storageBlockingPolicy;
    unsigned cookieAcceptPolicy;
    uint32_t enabledStorageFeatures;
};

static WebKitFeatureList *(*allFeatures)(void);
static WebKitFeature *(*findFeature)(WebKitFeatureList *, const char *);
static void (*unrefFeatures)(WebKitFeatureList *);
static void (*setFeatureEnabled)(WebKitSettings *, WebKitFeature *, int);
static int (*getFeatureEnabled)(WebKitSettings *, WebKitFeature *);

int WebKitGTKInitialize(const WebKitGTKLoader *loader)
{
    static void *library;
    if (library)
        return api.gtk_init_check(NULL, NULL);

    void *candidate = loader->open("libwebkit2gtk-4.1.so.0");
    if (!candidate)
        return 0;

#define RESOLVE(result, name, arguments) \
    api.name = (result (*) arguments)loader->symbol(candidate, #name); \
    if (!api.name) \
        goto missingSymbol;
    WEBKIT_GTK_FUNCTIONS(RESOLVE)
#undef RESOLVE

    allFeatures = (WebKitFeatureList *(*)(void))loader->symbol(candidate, "webkit_settings_get_all_features");
    findFeature = (WebKitFeature *(*)(WebKitFeatureList *, const char *))loader->symbol(candidate, "webkit_feature_list_find");
    unrefFeatures = (void (*)(WebKitFeatureList *))loader->symbol(candidate, "webkit_feature_list_unref");
    setFeatureEnabled = (void (*)(WebKitSettings *, WebKitFeature *, int))loader->symbol(candidate, "webkit_settings_set_feature_enabled");
    getFeatureEnabled = (int (*)(WebKitSettings *, WebKitFeature *))loader->symbol(candidate, "webkit_settings_get_feature_enabled");

    /* GTK and its WebKit child-process machinery remain resident after init. */
    library = candidate;
    return api.gtk_init_check(NULL, NULL);

missingSymbol:
    loader->close(candidate);
    return 0;
}

static int windowDrawn(GtkWidget *widget, cairo_t *context, void *data)
{
    (void)widget;
    (void)context;
    WebKitGTKView *view = data;
    ++view->paintRevision;
    return 0;
}

static void loadChanged(WebKitWebView *webView, int event, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    if (event == WebKitGTKLoadStarted) {
        view->loadFailed = 0;
        view->insecureContent = 0;
    }
    if (view->loadObserver && event >= 0 && event <= 3 && !(event == 3 && view->loadFailed))
        view->loadObserver((WebKitGTKLoadEvent)event, 0, NULL, view->loadObserverData);
}

static const char resourceViewKey[] = "darling-resource-view";
static const char resourceFailedKey[] = "darling-resource-failed";

static char *registrableDomain(const char *address)
{
    GUri *uri = address ? api.g_uri_parse(address, 0, NULL) : NULL;
    if (!uri)
        return NULL;
    const char *host = api.g_uri_get_host(uri);
    char *domain = host && *host ? api.g_ascii_strdown(host, -1) : NULL;
    api.g_uri_unref(uri);
    if (!domain)
        return NULL;
    size_t length = strlen(domain);
    if (domain[length - 1] == '.')
        domain[length - 1] = 0;
    const char *base = api.soup_tld_get_base_domain(domain, NULL);
    if (base && base != domain)
        memmove(domain, base, strlen(base) + 1);
    if (!*domain || strpbrk(domain, "\r\n")) {
        api.g_free(domain);
        return NULL;
    }
    return domain;
}

static void resourceLoadFailed(WebKitWebResource *resource, GError *error, void *data)
{
    (void)error;
    api.g_object_set_data(resource, resourceFailedKey, data);
}

static void resourceLoadFinished(WebKitWebResource *resource, WebKitWebView *webView)
{
    WebKitGTKView *view = api.g_object_get_data(webView, resourceViewKey);
    if (!view || api.g_object_get_data(resource, resourceFailedKey) ||
        resource == api.webkit_web_view_get_main_resource(webView))
        return;
    char *domain = registrableDomain(api.webkit_web_resource_get_uri(resource));
    if (!domain)
        return;
    char *mainDomain = registrableDomain(api.webkit_web_view_get_uri(webView));
    bool includeDomain = mainDomain && strcmp(domain, mainDomain) != 0;
    api.g_free(mainDomain);
    for (GList *entry = view->subresourceDomains; includeDomain && entry; entry = entry->next)
        includeDomain = strcmp(domain, entry->data) != 0;
    if (includeDomain)
        view->subresourceDomains = api.g_list_prepend(view->subresourceDomains, domain);
    else
        api.g_free(domain);
}

static void resourceLoadStarted(WebKitWebView *webView, WebKitWebResource *resource,
    WebKitURIRequest *request, void *data)
{
    (void)request;
    (void)data;
    api.g_signal_connect_object(resource, "failed", (void (*)(void))resourceLoadFailed, webView, 0);
    api.g_signal_connect_object(resource, "finished", (void (*)(void))resourceLoadFinished, webView, 0);
}

static void insecureContentDetected(WebKitWebView *webView, int event, void *data)
{
    (void)webView;
    (void)event;
    WebKitGTKView *view = data;
    view->insecureContent = 1;
}

static int enterFullscreen(WebKitWebView *webView, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    view->inFullscreen = 1;
    return 1;
}

static int leaveFullscreen(WebKitWebView *webView, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    view->inFullscreen = 0;
    return 1;
}

static int loadFailed(WebKitWebView *webView, int event, const char *uri, GError *error, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    view->loadFailed = 1;
    WebKitGTKLoadError failure = { WebKitGTKLoadErrorUnknown, uri, error ? error->message : "Page load failed" };
    if (error && error->domain == api.webkit_network_error_quark()) {
        switch (error->code) {
        case 301: /* WEBKIT_NETWORK_ERROR_UNKNOWN_PROTOCOL */
            failure.code = WebKitGTKLoadErrorUnsupportedURL;
            break;
        case 302: /* WEBKIT_NETWORK_ERROR_CANCELLED */
            failure.code = WebKitGTKLoadErrorCancelled;
            break;
        case 303: /* WEBKIT_NETWORK_ERROR_FILE_DOES_NOT_EXIST */
            failure.code = WebKitGTKLoadErrorFileNotFound;
            break;
        }
    } else if (error && error->domain == api.webkit_policy_error_quark() &&
               error->code == 102) { /* WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE */
        failure.code = WebKitGTKLoadErrorPolicyInterrupted;
    } else if (error && error->domain == api.g_io_error_quark()) {
        if (error->code == 1 && uri && !strncmp(uri, "file:", 5)) /* G_IO_ERROR_NOT_FOUND */
            failure.code = WebKitGTKLoadErrorFileNotFound;
        else if (error->code == 19) /* G_IO_ERROR_CANCELLED */
            failure.code = WebKitGTKLoadErrorCancelled;
    }
    if (view->loadObserver)
        view->loadObserver(event == 2 ? WebKitGTKLoadFailure : WebKitGTKLoadProvisionalFailure,
            0, &failure, view->loadObserverData);
    return 1;
}

static void webProcessTerminated(WebKitWebView *webView, int reason, void *data)
{
    (void)webView;
    (void)reason;
    WebKitGTKView *view = data;
    if (view->loadObserver)
        view->loadObserver(WebKitGTKLoadProcessTerminated, 0, NULL, view->loadObserverData);
}

void WebKitGTKObserveLoads(WebKitGTKView *view, WebKitGTKLoadObserver observer, void *data)
{
    view->loadObserver = observer;
    view->loadObserverData = data;
}

void WebKitGTKObservePolicy(WebKitGTKView *view, WebKitGTKPolicyObserver observer, void *data)
{
    view->policyObserver = observer;
    view->policyObserverData = data;
}

void WebKitGTKResolvePolicy(void *decision, int allow)
{
    if (allow)
        api.webkit_policy_decision_use(decision);
    else
        api.webkit_policy_decision_ignore(decision);
    api.g_object_unref(decision);
}

struct SerializedHeaders {
    char *bytes;
    size_t length;
    size_t capacity;
    int failed;
};

static void writeHeader(const char *name, const char *value, void *data)
{
    struct SerializedHeaders *headers = data;
    if (headers->failed)
        return;
    size_t nameLength = strlen(name) + 1;
    size_t valueLength = strlen(value) + 1;
    size_t length = headers->length + nameLength + valueLength;
    if (length > WebKitGTKMaxMessageSize) {
        headers->failed = 1;
        return;
    }
    if (length > headers->capacity) {
        size_t capacity = headers->capacity ? headers->capacity * 2 : 512;
        if (capacity < length)
            capacity = length;
        char *bytes = realloc(headers->bytes, capacity);
        if (!bytes) {
            headers->failed = 1;
            return;
        }
        headers->bytes = bytes;
        headers->capacity = capacity;
    }
    memcpy(headers->bytes + headers->length, name, nameLength);
    memcpy(headers->bytes + headers->length + nameLength, value, valueLength);
    headers->length = length;
}

static int observePolicy(WebKitGTKView *view, WebKitPolicyDecision *decision, WebKitGTKPolicyInfo info,
    const char *uri, const char *detail, SoupMessageHeaders *messageHeaders)
{
    if (!uri)
        return 0;
    struct SerializedHeaders headers = { 0 };
    if (messageHeaders)
        api.soup_message_headers_foreach(messageHeaders, writeHeader, &headers);
    api.g_object_ref(decision);
    int handled = !headers.failed && view->policyObserver(0, info, uri, detail,
        headers.bytes, headers.length, decision, view->policyObserverData);
    free(headers.bytes);
    if (!handled)
        api.g_object_unref(decision);
    return handled;
}

static int observeResponsePolicy(WebKitGTKView *view, WebKitPolicyDecision *decision)
{
    WebKitResponsePolicyDecision *policy = (WebKitResponsePolicyDecision *)decision;
    WebKitURIResponse *response = api.webkit_response_policy_decision_get_response(policy);
    if (!response)
        return 0;
    WebKitGTKPolicyInfo info = {
        .kind = WebKitGTKResponsePolicy,
        .statusCode = api.webkit_uri_response_get_status_code(response),
        .contentLength = api.webkit_uri_response_get_content_length(response),
        .isMainFrame = api.webkit_response_policy_decision_is_main_frame_main_resource(policy),
        .canShowMIMEType = api.webkit_response_policy_decision_is_mime_type_supported(policy),
    };
    return observePolicy(view, decision, info, api.webkit_uri_response_get_uri(response),
        api.webkit_uri_response_get_mime_type(response), api.webkit_uri_response_get_http_headers(response));
}

static int decidePolicy(WebKitWebView *webView, WebKitPolicyDecision *decision, int type, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    if (!view->policyObserver)
        return 0;
    /* WEBKIT_POLICY_DECISION_TYPE_RESPONSE */
    if (type == 2)
        return observeResponsePolicy(view, decision);
    /* WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION */
    if (type != 0)
        return 0;
    WebKitNavigationAction *action = api.webkit_navigation_policy_decision_get_navigation_action(
        (WebKitNavigationPolicyDecision *)decision);
    if (!action)
        return 0;
    WebKitURIRequest *request = api.webkit_navigation_action_get_request(action);
    const char *uri = request ? api.webkit_uri_request_get_uri(request) : NULL;
    if (!uri)
        return 0;

    unsigned flags = api.webkit_navigation_action_get_modifiers(action);
    WebKitGTKPolicyInfo payload = {
        .kind = WebKitGTKActionPolicy,
        .navigationType = api.webkit_navigation_action_get_navigation_type(action),
        .button = api.webkit_navigation_action_get_mouse_button(action),
        .modifiers = ((flags & GdkShiftMask) ? WebKitGTKShift : 0)
            | ((flags & GdkControlMask) ? WebKitGTKControl : 0)
            | ((flags & GdkMod1Mask) ? WebKitGTKAlt : 0)
            | ((flags & GdkMetaMask) ? WebKitGTKMeta : 0),
    };
    return observePolicy(view, decision, payload, uri, api.webkit_uri_request_get_http_method(request),
        api.webkit_uri_request_get_http_headers(request));
}

static void historyChanged(WebKitBackForwardList *list, WebKitBackForwardListItem *added,
    void *removed, void *data)
{
    (void)list;
    (void)added;
    (void)removed;
    ++((WebKitGTKView *)data)->historyRevision;
}

static void historyTitleChanged(WebKitWebView *webView, void *property, void *data)
{
    (void)webView;
    (void)property;
    ++((WebKitGTKView *)data)->historyRevision;
}

void WebKitGTKObserveDialogs(WebKitGTKView *view, WebKitGTKDialogObserver observer, void *data)
{
    view->dialogObserver = observer;
    view->dialogObserverData = data;
}

void WebKitGTKResolveDialog(void *data, int accepted, const char *text)
{
    WebKitScriptDialog *dialog = data;
    switch (api.webkit_script_dialog_get_dialog_type(dialog)) {
    case WebKitGTKConfirm:
    case WebKitGTKBeforeUnload:
        api.webkit_script_dialog_confirm_set_confirmed(dialog, accepted);
        break;
    case WebKitGTKPrompt:
        if (accepted)
            api.webkit_script_dialog_prompt_set_text(dialog, text);
        break;
    }
    api.webkit_script_dialog_close(dialog);
    api.webkit_script_dialog_unref(dialog);
}

static int scriptDialog(WebKitWebView *webView, WebKitScriptDialog *dialog, void *data)
{
    (void)webView;
    WebKitGTKView *view = data;
    if (!view->dialogObserver)
        return 0;
    int kind = api.webkit_script_dialog_get_dialog_type(dialog);
    const char *message = api.webkit_script_dialog_get_message(dialog);
    const char *text = kind == WebKitGTKPrompt ? api.webkit_script_dialog_prompt_get_default_text(dialog) : NULL;
    view->dialogObserver(0, kind, message ? message : "", text ? text : "",
        api.webkit_script_dialog_ref(dialog), view->dialogObserverData);
    return 1;
}

static void replyFind(WebKitGTKView *view, unsigned char matched)
{
    WebKitGTKBinaryReply reply = view->findReply;
    void *data = view->findData;
    view->findReply = NULL;
    view->findData = NULL;
    if (reply)
        reply(&matched, 1, data);
}

static void textFound(WebKitFindController *controller, unsigned count, void *data)
{
    (void)controller;
    (void)count;
    replyFind(data, 1);
}

static void textNotFound(WebKitFindController *controller, void *data)
{
    (void)controller;
    replyFind(data, 0);
}

void WebKitGTKFind(WebKitGTKView *view, const char *query, uint32_t options,
    WebKitGTKBinaryReply reply, void *data)
{
    WebKitFindController *controller = api.webkit_web_view_get_find_controller(view->webView);
    if (!*query) {
        unsigned char matched = 0;
        api.webkit_find_controller_search_finish(controller);
        reply(&matched, 1, data);
        return;
    }
    view->findReply = reply;
    view->findData = data;
    api.webkit_find_controller_search(controller, query, options, UINT32_MAX);
}

WebKitGTKView *WebKitGTKCreate(int width, int height, int javaScriptEnabled, int allowsContentJavaScript,
    int ephemeral, const char *dataDirectory, const char *cacheDirectory, const char *hstsDirectory)
{
    WebKitGTKView *view = calloc(1, sizeof(*view));
    if (!view)
        return NULL;

    GtkWidget *widget;
    if (ephemeral) {
        WebKitWebContext *context = api.webkit_web_context_new_ephemeral();
        widget = context ? api.webkit_web_view_new_with_context(context) : NULL;
        if (context)
            api.g_object_unref(context);
    } else if (dataDirectory || cacheDirectory || hstsDirectory) {
        WebKitWebsiteDataManager *manager = api.webkit_website_data_manager_new(
            "base-data-directory", dataDirectory, "base-cache-directory", cacheDirectory,
            "hsts-cache-directory", hstsDirectory, NULL);
        WebKitWebContext *context = manager ? api.webkit_web_context_new_with_website_data_manager(manager) : NULL;
        widget = context ? api.webkit_web_view_new_with_context(context) : NULL;
        if (context)
            api.g_object_unref(context);
        if (manager)
            api.g_object_unref(manager);
    } else {
        widget = api.webkit_web_view_new();
    }
    if (!widget) {
        free(view);
        return NULL;
    }
    view->window = api.gtk_offscreen_window_new();
    view->cookieAcceptPolicy = 2;
    view->webView = (WebKitWebView *)widget;
    api.g_object_set_data(widget, resourceViewKey, view);
    api.g_signal_connect_data(widget, "resource-load-started",
        (void (*)(void))resourceLoadStarted, NULL, NULL, 0);
    WebKitFindController *find = api.webkit_web_view_get_find_controller(view->webView);
    api.g_signal_connect_data(find, "found-text", (void (*)(void))textFound, view, NULL, 0);
    api.g_signal_connect_data(find, "failed-to-find-text", (void (*)(void))textNotFound, view, NULL, 0);
    WebKitBackForwardList *history = api.webkit_web_view_get_back_forward_list(view->webView);
    api.g_signal_connect_data(history, "changed", (void (*)(void))historyChanged, view, NULL, 0);
    api.g_signal_connect_data(widget, "notify::title", (void (*)(void))historyTitleChanged, view, NULL, 0);
    api.g_signal_connect_data(widget, "script-dialog", (void (*)(void))scriptDialog, view, NULL, 0);
    api.g_signal_connect_data(widget, "decide-policy", (void (*)(void))decidePolicy, view, NULL, 0);
    api.g_signal_connect_data(widget, "load-changed", (void (*)(void))loadChanged, view, NULL, 0);
    api.g_signal_connect_data(widget, "insecure-content-detected",
        (void (*)(void))insecureContentDetected, view, NULL, 0);
    api.g_signal_connect_data(widget, "enter-fullscreen", (void (*)(void))enterFullscreen, view, NULL, 0);
    api.g_signal_connect_data(widget, "leave-fullscreen", (void (*)(void))leaveFullscreen, view, NULL, 0);
    api.g_signal_connect_data(widget, "load-failed", (void (*)(void))loadFailed, view, NULL, 0);
    api.g_signal_connect_data(widget, "web-process-terminated", (void (*)(void))webProcessTerminated, view, NULL, 0);
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    api.webkit_settings_set_enable_javascript(settings, javaScriptEnabled);
    api.webkit_settings_set_enable_javascript_markup(settings, allowsContentJavaScript);
    /* WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER allows offscreen GTK painting. */
    api.webkit_settings_set_hardware_acceleration_policy(settings, 2);
    api.gtk_container_add((GtkContainer *)view->window, widget);
    WebKitGTKResize(view, width, height);
    api.g_signal_connect_data(view->window, "draw", (void (*)(void))windowDrawn, view, NULL, 0);
    api.gtk_widget_show_all(view->window);
    return view;
}

struct NativeSchemeRegistration {
    WebKitGTKNativeSchemeHandler handler;
    void *data;
};

static void nativeSchemeRequest(WebKitURISchemeRequest *request, void *data)
{
    struct NativeSchemeRegistration *registration = data;
    registration->handler(api.g_object_ref(request), api.webkit_uri_scheme_request_get_uri(request), registration->data);
}

void WebKitGTKRegisterNativeURLScheme(WebKitGTKView *view, const char *scheme, WebKitGTKNativeSchemeHandler handler, void *data)
{
    struct NativeSchemeRegistration *registration = malloc(sizeof(*registration));
    if (!registration)
        return;
    *registration = (struct NativeSchemeRegistration){handler, data};
    api.webkit_web_context_register_uri_scheme(api.webkit_web_view_get_context(view->webView),
        scheme, nativeSchemeRequest, registration, free);
}

void WebKitGTKFinishNativeScheme(void *request, const char *mime, const void *bytes, size_t length)
{
    void *contents = mime ? malloc(length ? length : 1) : NULL;
    if (contents) {
        if (length)
            memcpy(contents, bytes, length);
        GInputStream *stream = api.g_memory_input_stream_new_from_data(contents, length, free);
        api.webkit_uri_scheme_request_finish(request, stream, length, mime);
        api.g_object_unref(stream);
    } else {
        GError *error = api.g_error_new_literal(api.g_quark_from_static_string("darling-url-scheme"), 1,
            "Custom URL scheme handler could not load the resource");
        api.webkit_uri_scheme_request_finish_error(request, error);
        api.g_error_free(error);
    }
    api.g_object_unref(request);
}

void WebKitGTKDestroy(WebKitGTKView *view)
{
    api.g_object_set_data(view->webView, resourceViewKey, NULL);
    WebKitGTKClearSubresourceDomains(view);
    WebKitGTKSetMessageHandlers(view, NULL, 0);
    api.gtk_widget_destroy(view->window);
    free(view);
}

void WebKitGTKGetSubresourceDomains(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data)
{
    GString *domains = api.g_string_new("");
    for (GList *entry = view->subresourceDomains; entry; entry = entry->next)
        api.g_string_append_printf(domains, "%s\n", (char *)entry->data);
    reply(domains->str, domains->len, data);
    api.g_string_free(domains, 1);
}

void WebKitGTKClearSubresourceDomains(WebKitGTKView *view)
{
    api.g_list_free_full(view->subresourceDomains, api.g_free);
    view->subresourceDomains = NULL;
}

void WebKitGTKResize(WebKitGTKView *view, int width, int height)
{
    api.gtk_widget_set_size_request((GtkWidget *)view->webView, width > 0 ? width : 1,
        height > 0 ? height : 1);
}

void WebKitGTKPumpEvents(void)
{
    /* Yield to AppKit even if the GLib main context has continuous work. */
    for (unsigned i = 0; i < 32; ++i) {
        if (!api.g_main_context_iteration(NULL, 0))
            break;
    }
}

static int applyRequestHeaders(SoupMessageHeaders *fields, const char *bytes, size_t length)
{
    const char *end = bytes + length;
    const char token[] = "!#$%&'*+-.^_`|~0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    while (bytes < end) {
        const char *nameEnd = memchr(bytes, 0, end - bytes);
        if (!nameEnd || nameEnd == bytes || nameEnd + 1 == end || bytes + strspn(bytes, token) != nameEnd)
            return 0;
        const char *value = nameEnd + 1;
        const char *valueEnd = memchr(value, 0, end - value);
        if (!valueEnd || strpbrk(value, "\r\n")
            || !strcasecmp(bytes, "Transfer-Encoding")
            || (!strcasecmp(bytes, "Content-Length") && strcmp(value, "0")))
            return 0;

        api.soup_message_headers_replace(fields, bytes, value);
        bytes = valueEnd + 1;
    }
    return 1;
}

int WebKitGTKLoadURI(WebKitGTKView *view, const char *uri, const char *headers, size_t length)
{
    if (!length) {
        api.webkit_web_view_load_uri(view->webView, uri);
        return 1;
    }

    WebKitURIRequest *request = api.webkit_uri_request_new(uri);
    if (!request)
        return 0;
    SoupMessageHeaders *fields = api.webkit_uri_request_get_http_headers(request);
    int accepted = fields && applyRequestHeaders(fields, headers, length);
    if (accepted)
        api.webkit_web_view_load_request(view->webView, request);
    api.g_object_unref(request);
    return accepted;
}

void WebKitGTKLoadBytes(WebKitGTKView *view, const void *bytes, size_t length,
    const char *mimeType, const char *encoding, const char *baseURI)
{
    GBytes *data = api.g_bytes_new(bytes, length);
    api.webkit_web_view_load_bytes(view->webView, data, mimeType, encoding, baseURI);
    api.g_bytes_unref(data);
}

void WebKitGTKLoadAlternateHTML(WebKitGTKView *view, const char *html,
    const char *unreachableURI, const char *baseURI)
{
    api.webkit_web_view_load_alternate_html(view->webView, html, unreachableURI, baseURI);
}

void WebKitGTKLoadHTML(WebKitGTKView *view, const char *html, const char *baseURI)
{
    api.webkit_web_view_load_html(view->webView, html, baseURI);
}

struct ScriptRequest {
    WebKitGTKScriptReply reply;
    WebKitGTKScriptMode mode;
    void *data;
};

static void scriptFinished(GObject *source, GAsyncResult *result, void *data)
{
    struct ScriptRequest *request = data;
    GError *error = NULL;
    JSCValue *value = request->mode == WebKitGTKScriptCallAsync
        ? api.webkit_web_view_call_async_javascript_function_finish((WebKitWebView *)source, result, &error)
        : api.webkit_web_view_evaluate_javascript_finish((WebKitWebView *)source, result, &error);
    char *text = NULL;
    const char *message = NULL;
    WebKitGTKScriptStatus status = WebKitGTKScriptSucceeded;
    if (error) {
        enum { WebKitGTKJavaScriptInvalidResult = 601 };
        status = error->domain == api.webkit_javascript_error_quark()
            && error->code == WebKitGTKJavaScriptInvalidResult
            ? WebKitGTKScriptUnsupportedResult : WebKitGTKScriptFailed;
        message = error->message;
    } else if (!value) {
        status = WebKitGTKScriptUnavailable;
        message = "JavaScript evaluation returned no result";
    } else if (request->mode == WebKitGTKScriptLegacyString) {
        if (api.jsc_value_is_string(value)) {
            text = api.jsc_value_to_json(value, 0);
        } else if (api.jsc_value_is_boolean(value) || api.jsc_value_is_number(value)) {
            char *scalar = api.jsc_value_to_string(value);
            if (scalar) {
                JSCValue *string = api.jsc_value_new_string(api.jsc_value_get_context(value), scalar);
                text = api.jsc_value_to_json(string, 0);
                api.g_object_unref(string);
                api.g_free(scalar);
            }
        }
    } else if (!api.jsc_value_is_undefined(value)) {
        text = api.jsc_value_to_json(value, 0);
        if (!text) {
            status = WebKitGTKScriptUnsupportedResult;
            message = "Unsupported JavaScript result type";
        }
    }
    request->reply(status, message ?: text, request->data);
    if (value)
        api.g_object_unref(value);
    if (error)
        api.g_error_free(error);
    api.g_free(text);
    free(request);
}

void WebKitGTKEvaluate(WebKitGTKView *view, const char *script, size_t length,
    const char *world, WebKitGTKScriptMode mode, WebKitGTKScriptReply reply, void *data)
{
    struct ScriptRequest *request = malloc(sizeof(*request));
    if (!request) {
        reply(WebKitGTKScriptUnavailable, "Unable to allocate JavaScript evaluation request", data);
        return;
    }
    *request = (struct ScriptRequest){ reply, mode, data };
    if (mode == WebKitGTKScriptCallAsync) {
        api.webkit_web_view_call_async_javascript_function(view->webView, script, length,
            NULL, world, NULL, NULL, scriptFinished, request);
    } else {
        api.webkit_web_view_evaluate_javascript(view->webView, script, length, world, NULL, NULL,
            scriptFinished, request);
    }
}

static void scriptMessageReceived(WebKitUserContentManager *manager, WebKitJavascriptResult *result, void *data)
{
    (void)manager;
    struct MessageHandler *handler = data;
    WebKitGTKView *view = handler->view;
    if (!view->messageObserver)
        return;
    JSCValue *value = api.webkit_javascript_result_get_js_value(result);
    char *json = value && !api.jsc_value_is_undefined(value) ? api.jsc_value_to_json(value, 0) : NULL;
    view->messageObserver(handler->name, handler->world, json ? json : "null", 0, NULL, view->messageObserverData);
    api.g_free(json);
}

static int scriptMessageWithReplyReceived(WebKitUserContentManager *manager, JSCValue *value,
    WebKitScriptMessageReply *reply, void *data)
{
    (void)manager;
    struct MessageHandler *handler = data;
    WebKitGTKView *view = handler->view;
    if (!view->messageObserver)
        return 0;
    struct PageMessageReply *pending = malloc(sizeof(*pending));
    if (!pending)
        return 0;
    pending->reply = api.webkit_script_message_reply_ref(reply);
    pending->context = api.g_object_ref(api.jsc_value_get_context(value));
    char *json = !api.jsc_value_is_undefined(value) ? api.jsc_value_to_json(value, 0) : NULL;
    view->messageObserver(handler->name, handler->world, json ? json : "null", 0, pending,
        view->messageObserverData);
    api.g_free(json);
    return 1;
}

void WebKitGTKResolveMessage(void *data, const char *text, int isError)
{
    struct PageMessageReply *message = data;
    if (isError) {
        api.webkit_script_message_reply_return_error_message(message->reply, text);
    } else {
        JSCValue *value = api.jsc_value_new_from_json(message->context, text);
        if (value) {
            api.webkit_script_message_reply_return_value(message->reply, value);
            api.g_object_unref(value);
        } else {
            api.webkit_script_message_reply_return_error_message(message->reply, "Invalid script message reply");
        }
    }
    api.webkit_script_message_reply_unref(message->reply);
    api.g_object_unref(message->context);
    free(message);
}

void WebKitGTKObserveMessages(WebKitGTKView *view, WebKitGTKMessageObserver observer, void *data)
{
    view->messageObserver = observer;
    view->messageObserverData = data;
}

static int readMessageRegistration(const char **cursor, size_t *remaining,
    const char **name, const char **world, int *withReply)
{
    if (!*remaining || (**cursor != '0' && **cursor != '1'))
        return 0;
    *withReply = **cursor == '1';
    ++*cursor;
    --*remaining;
    const char *nameEnd = memchr(*cursor, 0, *remaining);
    if (!nameEnd || nameEnd == *cursor)
        return 0;
    const char *worldStart = nameEnd + 1;
    size_t nameSize = worldStart - *cursor;
    const char *worldEnd = memchr(worldStart, 0, *remaining - nameSize);
    if (!worldEnd)
        return 0;
    *name = *cursor;
    *world = worldStart;
    *remaining -= (size_t)(worldEnd + 1 - *cursor);
    *cursor = worldEnd + 1;
    return 1;
}

static int includesMessageHandler(const char *bytes, size_t length, const struct MessageHandler *handler)
{
    const char *name;
    const char *world;
    int withReply;
    while (length && readMessageRegistration(&bytes, &length, &name, &world, &withReply)) {
        if (withReply == handler->withReply && !strcmp(name, handler->name) && !strcmp(world, handler->world))
            return 1;
    }
    return 0;
}

void WebKitGTKSetMessageHandlers(WebKitGTKView *view, const void *records, size_t length)
{
    const char *cursor = records;
    size_t remaining = length;
    const char *name;
    const char *world;
    int withReply;
    while (remaining) {
        if (!readMessageRegistration(&cursor, &remaining, &name, &world, &withReply))
            return;
    }

    WebKitUserContentManager *manager = api.webkit_web_view_get_user_content_manager(view->webView);
    struct MessageHandler **link = &view->messageHandlers;
    while (*link) {
        struct MessageHandler *handler = *link;
        if (includesMessageHandler(records, length, handler)) {
            link = &handler->next;
        } else {
            if (*handler->world)
                api.webkit_user_content_manager_unregister_script_message_handler_in_world(manager,
                    handler->name, handler->world);
            else
                api.webkit_user_content_manager_unregister_script_message_handler(manager, handler->name);
            api.g_signal_handler_disconnect(manager, handler->signal);
            *link = handler->next;
            free(handler);
        }
    }

    cursor = records;
    remaining = length;
    while (remaining && readMessageRegistration(&cursor, &remaining, &name, &world, &withReply)) {
        struct MessageHandler *handler = view->messageHandlers;
        while (handler && strcmp(handler->name, name))
            handler = handler->next;
        if (handler)
            continue;

        const char *signalPrefix = withReply ? "script-message-with-reply-received::" : "script-message-received::";
        size_t prefixSize = strlen(signalPrefix);
        size_t nameSize = strlen(name) + 1;
        size_t worldSize = strlen(world) + 1;
        char *signal = malloc(prefixSize + nameSize);
        handler = malloc(sizeof(*handler) + nameSize + worldSize);
        if (signal && handler) {
            memcpy(signal, signalPrefix, prefixSize);
            memcpy(signal + prefixSize, name, nameSize);
            handler->view = view;
            handler->withReply = withReply;
            memcpy(handler->name, name, nameSize);
            handler->world = handler->name + nameSize;
            memcpy(handler->name + nameSize, world, worldSize);
            void (*callback)(void) = withReply ? (void (*)(void))scriptMessageWithReplyReceived
                : (void (*)(void))scriptMessageReceived;
            handler->signal = api.g_signal_connect_data(manager, signal, callback, handler, NULL, 0);
            if (handler->signal) {
                int registered;
                if (withReply)
                    registered = api.webkit_user_content_manager_register_script_message_handler_with_reply(
                        manager, name, *world ? world : NULL);
                else if (*world)
                    registered = api.webkit_user_content_manager_register_script_message_handler_in_world(manager, name, world);
                else
                    registered = api.webkit_user_content_manager_register_script_message_handler(manager, name);
                if (registered) {
                    handler->next = view->messageHandlers;
                    view->messageHandlers = handler;
                    handler = NULL;
                } else {
                    api.g_signal_handler_disconnect(manager, handler->signal);
                }
            }
        }
        free(handler);
        free(signal);
    }
}

static int readUserScript(const char **cursor, size_t *remaining, WebKitGTKUserScriptInfo *info,
    const char **source, const char **world, const char **include, const char **exclude)
{
    if (*remaining < sizeof(*info))
        return 0;
    memcpy(info, *cursor, sizeof(*info));
    *cursor += sizeof(*info);
    *remaining -= sizeof(*info);
    if (!info->sourceLength || info->sourceLength > *remaining
        || (*cursor)[info->sourceLength - 1] || info->atDocumentEnd > 1 || info->mainFrameOnly > 1)
        return 0;
    *source = *cursor;
    *cursor += info->sourceLength;
    *remaining -= info->sourceLength;
    if (info->worldLength > *remaining || (info->worldLength && (*cursor)[info->worldLength - 1]))
        return 0;
    *world = info->worldLength ? *cursor : NULL;
    *cursor += info->worldLength;
    *remaining -= info->worldLength;
    if (info->includeLength > *remaining || info->excludeLength > *remaining - info->includeLength)
        return 0;
    *include = *cursor;
    *exclude = *cursor + info->includeLength;
    if ((info->includeLength && (*include)[info->includeLength - 1])
        || (info->excludeLength && (*exclude)[info->excludeLength - 1]))
        return 0;
    *cursor += info->includeLength + info->excludeLength;
    *remaining -= info->includeLength + info->excludeLength;
    return 1;
}

static const char **userScriptPatterns(const char *bytes, size_t length)
{
    if (!length)
        return NULL;
    size_t count = 0;
    for (size_t i = 0; i < length; ++i)
        count += bytes[i] == 0;
    const char **patterns = calloc(count + 1, sizeof(*patterns));
    if (!patterns)
        return NULL;
    for (size_t index = 0; index < count; ++index) {
        patterns[index] = bytes;
        bytes += strlen(bytes) + 1;
    }
    return patterns;
}

void WebKitGTKSetInspectable(WebKitGTKView *view, int inspectable)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    if (!inspectable && api.webkit_settings_get_enable_developer_extras(settings))
        api.webkit_web_inspector_close(api.webkit_web_view_get_inspector(view->webView));
    api.webkit_settings_set_enable_developer_extras(settings, inspectable);
}

void WebKitGTKShowInspector(WebKitGTKView *view)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    if (api.webkit_settings_get_enable_developer_extras(settings))
        api.webkit_web_inspector_show(api.webkit_web_view_get_inspector(view->webView));
}

void WebKitGTKHideInspector(WebKitGTKView *view)
{
    api.webkit_web_inspector_close(api.webkit_web_view_get_inspector(view->webView));
}

int WebKitGTKSetCustomCharset(WebKitGTKView *view, const char *charset)
{
    api.webkit_web_view_set_custom_charset(view->webView, charset);
    return 1;
}

void WebKitGTKSetJavaScriptEnabled(WebKitGTKView *view, int enabled)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    api.webkit_settings_set_enable_javascript(settings, enabled);
}

void WebKitGTKSetMediaSourceEnabled(WebKitGTKView *view, int enabled)
{
    api.webkit_settings_set_enable_mediasource(api.webkit_web_view_get_settings(view->webView), enabled);
}

void WebKitGTKSetFullScreenEnabled(WebKitGTKView *view, int enabled)
{
    api.webkit_settings_set_enable_fullscreen(api.webkit_web_view_get_settings(view->webView), enabled);
}

void WebKitGTKSetSpellCheckingEnabled(WebKitGTKView *view, int enabled)
{
    api.webkit_web_context_set_spell_checking_enabled(api.webkit_web_view_get_context(view->webView), enabled);
}

void WebKitGTKSetPlatformFeature(WebKitGTKView *view, const char *identifier, int enabled)
{
    /* The offscreen GTK widget is configured for software painting. */
    if (!strcmp(identifier, "AcceleratedCompositing"))
        enabled = 0;

    if (!strcmp(identifier, "TabFocusesLinks")) {
        api.webkit_settings_set_enable_tabs_to_links(
            api.webkit_web_view_get_settings(view->webView), enabled);
        return;
    }
    if (!strcmp(identifier, "JavaScriptCanOpenWindowsAutomatically")) {
        api.webkit_settings_set_javascript_can_open_windows_automatically(
            api.webkit_web_view_get_settings(view->webView), enabled);
        return;
    }
    if (!allFeatures || !findFeature || !unrefFeatures || !setFeatureEnabled)
        return;
    WebKitFeatureList *features = allFeatures();
    WebKitFeature *feature = findFeature(features, identifier);
    if (feature)
        setFeatureEnabled(api.webkit_web_view_get_settings(view->webView), feature, enabled);
    unrefFeatures(features);
}

void WebKitGTKSetMediaDevicesEnabled(WebKitGTKView *view, int enabled)
{
    api.webkit_settings_set_enable_media_stream(api.webkit_web_view_get_settings(view->webView), enabled);
}

void WebKitGTKSetCompositingIndicators(WebKitGTKView *view, int enabled)
{
    api.webkit_settings_set_draw_compositing_indicators(api.webkit_web_view_get_settings(view->webView), enabled);
}

void WebKitGTKSetFontFamily(WebKitGTKView *view, const char *family, int fixedPitch)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    if (fixedPitch)
        api.webkit_settings_set_monospace_font_family(settings, family);
    else
        api.webkit_settings_set_default_font_family(settings, family);
}

void WebKitGTKSetDefaultFontSize(WebKitGTKView *view, uint32_t size, int fixedPitch)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    if (fixedPitch)
        api.webkit_settings_set_default_monospace_font_size(settings, size);
    else
        api.webkit_settings_set_default_font_size(settings, size);
}

void WebKitGTKSetITPEnabled(WebKitGTKView *view, int enabled)
{
    api.webkit_website_data_manager_set_itp_enabled(
        api.webkit_web_view_get_website_data_manager(view->webView), enabled);
}

struct ITPSummaryRequest {
    WebKitGTKBinaryReply reply;
    void *data;
};

static void itpSummaryFinished(GObject *source, GAsyncResult *result, void *data)
{
    struct ITPSummaryRequest *request = data;
    GList *parties = api.webkit_website_data_manager_get_itp_summary_finish(
        (WebKitWebsiteDataManager *)source, result, NULL);
    GString *text = api.g_string_new("");
    for (GList *third = parties; third && text->len < WebKitGTKMaxMessageSize; third = third->next) {
        api.g_string_append_printf(text, "%s\n", api.webkit_itp_third_party_get_domain(third->data));
        for (GList *first = api.webkit_itp_third_party_get_first_parties(third->data);
             first && text->len < WebKitGTKMaxMessageSize; first = first->next) {
            GDateTime *date = api.webkit_itp_first_party_get_last_update_time(first->data);
            api.g_string_append_printf(text, "%s\t%d\t%lld\n",
                api.webkit_itp_first_party_get_domain(first->data),
                api.webkit_itp_first_party_get_website_data_access_allowed(first->data),
                date ? (long long)api.g_date_time_to_unix(date) : 0LL);
        }
    }
    request->reply(text->str, text->len, request->data);
    api.g_string_free(text, 1);
    api.g_list_free_full(parties, api.webkit_itp_third_party_unref);
    free(request);
}

void WebKitGTKGetITPSummary(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data)
{
    struct ITPSummaryRequest *request = malloc(sizeof(*request));
    if (!request) {
        reply(NULL, 0, data);
        return;
    }
    *request = (struct ITPSummaryRequest){reply, data};
    api.webkit_website_data_manager_get_itp_summary(
        api.webkit_web_view_get_website_data_manager(view->webView), NULL, itpSummaryFinished, request);
}

struct CookieRequest {
    WebKitGTKBinaryReply reply;
    void *data;
    int all;
};

static void cookiesFinished(GObject *source, GAsyncResult *result, void *data)
{
    struct CookieRequest *request = data;
    WebKitCookieManager *manager = (WebKitCookieManager *)source;
    GList *cookies = request->all ? api.webkit_cookie_manager_get_all_cookies_finish(manager, result, NULL)
                                 : api.webkit_cookie_manager_get_cookies_finish(manager, result, NULL);
    GString *buffer = api.g_string_new("");
    for (GList *entry = cookies; entry; entry = entry->next) {
        SoupCookie *cookie = entry->data;
        const char *fields[] = {api.soup_cookie_get_name(cookie), api.soup_cookie_get_value(cookie),
                                api.soup_cookie_get_domain(cookie), api.soup_cookie_get_path(cookie)};
        WebKitGTKCookieRecord record = {0};
        size_t length = sizeof(record);
        for (size_t i = 0; i < 4; ++i) {
            size_t fieldLength = fields[i] ? strlen(fields[i]) : 0;
            if (fieldLength > WebKitGTKMaxMessageSize) {
                length = WebKitGTKMaxMessageSize + 1UL;
                break;
            }
            record.fieldLengths[i] = fieldLength;
            length += fieldLength;
        }
        if (length > WebKitGTKMaxMessageSize - buffer->len)
            break;
        if (api.soup_cookie_get_secure(cookie))
            record.flags |= WebKitGTKCookieSecure;
        if (api.soup_cookie_get_http_only(cookie))
            record.flags |= WebKitGTKCookieHTTPOnly;
        GDateTime *expires = api.soup_cookie_get_expires(cookie);
        if (expires) {
            record.flags |= WebKitGTKCookieHasExpiration;
            record.expires = api.g_date_time_to_unix(expires);
        }
        api.g_string_append_len(buffer, (const char *)&record, sizeof(record));
        for (size_t i = 0; i < 4; ++i)
            if (record.fieldLengths[i])
                api.g_string_append_len(buffer, fields[i], record.fieldLengths[i]);
    }
    request->reply(buffer->str, buffer->len, request->data);
    api.g_string_free(buffer, 1);
    api.g_list_free_full(cookies, api.soup_cookie_free);
    free(request);
}

static void updateCookiePolicy(WebKitGTKView *view)
{
    WebKitCookieManager *manager = api.webkit_website_data_manager_get_cookie_manager(
        api.webkit_web_view_get_website_data_manager(view->webView));
    unsigned policy = view->cookieAcceptPolicy;
    if (view->storageBlockingPolicy == 2)
        policy = 1;
    else if (view->storageBlockingPolicy == 1 && policy != 1)
        policy = 2;
    api.webkit_cookie_manager_set_accept_policy(manager, (int)policy);
}

void WebKitGTKSetStorageBlockingPolicy(WebKitGTKView *view, unsigned policy)
{
    unsigned previous = view->storageBlockingPolicy;
    if (previous == policy)
        return;
    view->storageBlockingPolicy = policy;
    updateCookiePolicy(view);

    if ((previous != 2 && policy != 2) ||
        !allFeatures || !findFeature || !unrefFeatures || !setFeatureEnabled || !getFeatureEnabled)
        return;
    const char *const identifiers[] = {"LocalStorage", "SessionStorage", "IndexedDBAPI", "CacheAPI", "ServiceWorkers", "StorageAPI"};
    WebKitFeatureList *features = allFeatures();
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    for (size_t i = 0; i < sizeof(identifiers) / sizeof(identifiers[0]); ++i) {
        WebKitFeature *feature = findFeature(features, identifiers[i]);
        if (!feature)
            continue;
        uint32_t bit = 1U << i;
        if (policy == 2 && getFeatureEnabled(settings, feature))
            view->enabledStorageFeatures |= bit;
        setFeatureEnabled(settings, feature, policy != 2 && (view->enabledStorageFeatures & bit));
    }
    if (policy != 2)
        view->enabledStorageFeatures = 0;
    unrefFeatures(features);
}

void WebKitGTKSetCookiePolicy(WebKitGTKView *view, uint32_t policy, WebKitGTKBinaryReply reply, void *data)
{
    // NSHTTPCookieAcceptPolicy and WebKitCookieAcceptPolicy use the same order.
    view->cookieAcceptPolicy = policy;
    updateCookiePolicy(view);
    if (reply)
        reply(NULL, 0, data);
}

void WebKitGTKGetCookies(WebKitGTKView *view, const char *uri, WebKitGTKBinaryReply reply, void *data)
{
    struct CookieRequest *request = malloc(sizeof(*request));
    if (!request) {
        reply(NULL, 0, data);
        return;
    }
    *request = (struct CookieRequest){reply, data, !uri};
    WebKitCookieManager *manager = api.webkit_website_data_manager_get_cookie_manager(
        api.webkit_web_view_get_website_data_manager(view->webView));
    if (uri)
        api.webkit_cookie_manager_get_cookies(manager, uri, NULL, cookiesFinished, request);
    else
        api.webkit_cookie_manager_get_all_cookies(manager, NULL, cookiesFinished, request);
}

void WebKitGTKSetAudioMuted(WebKitGTKView *view, int muted)
{
    api.webkit_web_view_set_is_muted(view->webView, muted != 0);
}

void WebKitGTKStopMediaCapture(WebKitGTKView *view)
{
    const int captureStateNone = 0;
    api.webkit_web_view_set_camera_capture_state(view->webView, captureStateNone);
    api.webkit_web_view_set_microphone_capture_state(view->webView, captureStateNone);
    api.webkit_web_view_set_display_capture_state(view->webView, captureStateNone);
}

void WebKitGTKSetMinimumFontSize(WebKitGTKView *view, uint32_t size)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    api.webkit_settings_set_minimum_font_size(settings, size);
}

void WebKitGTKSetEditable(WebKitGTKView *view, int editable)
{
    api.webkit_web_view_set_editable(view->webView, editable);
}

void WebKitGTKSetDrawsBackground(WebKitGTKView *view, int drawsBackground)
{
    const GdkRGBA color = { 1, 1, 1, drawsBackground ? 1 : 0 };
    api.webkit_web_view_set_background_color(view->webView, &color);
    ++view->paintRevision;
}

void WebKitGTKSetZoom(WebKitGTKView *view, double zoom, int textOnly)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    api.webkit_settings_set_zoom_text_only(settings, textOnly);
    api.webkit_web_view_set_zoom_level(view->webView, zoom);
}

void WebKitGTKSetBackForwardNavigationGestures(WebKitGTKView *view, int enabled)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    api.webkit_settings_set_enable_back_forward_navigation_gestures(settings, enabled);
}

void WebKitGTKSetUserAgent(WebKitGTKView *view, const char *custom, const char *applicationName)
{
    WebKitSettings *settings = api.webkit_web_view_get_settings(view->webView);
    if (custom && *custom) {
        api.webkit_settings_set_user_agent(settings, custom);
        return;
    }
    api.webkit_settings_set_user_agent(settings, NULL);
    if (!applicationName || !*applicationName)
        return;

    const char *standard = api.webkit_settings_get_user_agent(settings);
    size_t standardLength = strlen(standard);
    size_t applicationLength = strlen(applicationName);
    char *agent = malloc(standardLength + applicationLength + 2);
    if (!agent)
        return;
    memcpy(agent, standard, standardLength);
    agent[standardLength] = ' ';
    memcpy(agent + standardLength + 1, applicationName, applicationLength + 1);
    api.webkit_settings_set_user_agent(settings, agent);
    free(agent);
}

void WebKitGTKSetUserScripts(WebKitGTKView *view, const void *records, size_t length)
{
    const char *cursor = records;
    size_t remaining = length;
    WebKitGTKUserScriptInfo info;
    const char *source;
    const char *world;
    const char *include;
    const char *exclude;
    while (remaining) {
        if (!readUserScript(&cursor, &remaining, &info, &source, &world, &include, &exclude))
            return;
    }

    WebKitUserContentManager *manager = api.webkit_web_view_get_user_content_manager(view->webView);
    api.webkit_user_content_manager_remove_all_scripts(manager);
    cursor = records;
    remaining = length;
    while (remaining && readUserScript(&cursor, &remaining, &info, &source, &world, &include, &exclude)) {
        const char **allow = userScriptPatterns(include, info.includeLength);
        const char **block = userScriptPatterns(exclude, info.excludeLength);
        WebKitUserScript *script = NULL;
        if ((!info.includeLength || allow) && (!info.excludeLength || block)) {
            /* GTK uses 0 for all frames and document start, and 1 for top frame and document end. */
            script = world
                ? api.webkit_user_script_new_for_world(source, info.mainFrameOnly, info.atDocumentEnd, world, allow, block)
                : api.webkit_user_script_new(source, info.mainFrameOnly, info.atDocumentEnd, allow, block);
        }
        free(allow);
        free(block);
        if (script) {
            api.webkit_user_content_manager_add_script(manager, script);
            api.webkit_user_script_unref(script);
        }
    }
}

static void dispatchPointer(GtkWidget *widget, GdkWindow *window, GdkDevice *pointer,
    const WebKitGTKPointerEvent *input, int type, uint32_t time, unsigned state)
{
    GdkEvent *event = api.gdk_event_new(type);
    switch (type) {
    case GdkMotionNotify: {
        GdkEventMotion *motion = (GdkEventMotion *)event;
        motion->window = api.g_object_ref(window);
        motion->time = time;
        motion->x = motion->xRoot = input->x;
        motion->y = motion->yRoot = input->y;
        motion->state = state;
        break;
    }
    case GdkScroll: {
        GdkEventScroll *scroll = (GdkEventScroll *)event;
        scroll->window = api.g_object_ref(window);
        scroll->time = time;
        scroll->x = scroll->xRoot = input->x;
        scroll->y = scroll->yRoot = input->y;
        scroll->state = state;
        scroll->direction = GdkScrollSmooth;
        scroll->deltaX = input->deltaX;
        scroll->deltaY = input->deltaY;
        break;
    }
    default: {
        GdkEventButton *button = (GdkEventButton *)event;
        button->window = api.g_object_ref(window);
        button->time = time;
        button->x = button->xRoot = input->x;
        button->y = button->yRoot = input->y;
        button->button = input->button;
        button->state = state;
        break;
    }
    }
    api.gdk_event_set_device(event, pointer);
    api.gtk_widget_event(widget, event);
    api.gdk_event_free(event);
}

static unsigned keyModifiers(unsigned modifiers)
{
    unsigned state = 0;
    if (modifiers & WebKitGTKShift)
        state |= GdkShiftMask;
    if (modifiers & WebKitGTKControl)
        state |= GdkControlMask;
    if (modifiers & WebKitGTKAlt)
        state |= GdkMod1Mask;
    if (modifiers & WebKitGTKMeta)
        state |= GdkMetaMask;

    return state;
}

void WebKitGTKSendKey(WebKitGTKView *view, const WebKitGTKKeyEvent *input)
{
    GtkWidget *widget = (GtkWidget *)view->webView;
    GdkWindow *window = api.gtk_widget_get_window(widget);
    GdkDisplay *display = api.gtk_widget_get_display(widget);
    GdkSeat *seat = api.gdk_display_get_default_seat(display);
    GdkDevice *keyboard = seat ? api.gdk_seat_get_keyboard(seat) : NULL;
    unsigned keyval = input->keySymbol ? input->keySymbol : api.gdk_unicode_to_keyval(input->codePoint);
    if (!window || !keyboard || !keyval)
        return;

    GdkEvent *event = api.gdk_event_new(input->pressed ? GdkKeyPress : GdkKeyRelease);
    GdkEventKey *key = (GdkEventKey *)event;
    key->window = api.g_object_ref(window);
    key->time = api.g_get_monotonic_time() / 1000;
    key->state = keyModifiers(input->modifiers);
    key->keyval = keyval;

    GdkKeymapKey *mappings = NULL;
    int count = 0;
    GdkKeymap *keymap = api.gdk_keymap_get_for_display(display);
    if (keymap && api.gdk_keymap_get_entries_for_keyval(keymap, keyval, &mappings, &count) && count > 0) {
        key->hardwareKeycode = mappings[0].keycode;
        key->group = mappings[0].group;
    }
    api.g_free(mappings);

    api.gdk_event_set_device(event, keyboard);
    api.gtk_widget_event(widget, event);
    api.gdk_event_free(event);
}

void WebKitGTKSendPointer(WebKitGTKView *view, const WebKitGTKPointerEvent *input)
{
    GtkWidget *widget = (GtkWidget *)view->webView;
    GdkWindow *window = api.gtk_widget_get_window(widget);
    GdkSeat *seat = api.gdk_display_get_default_seat(api.gtk_widget_get_display(widget));
    GdkDevice *pointer = seat ? api.gdk_seat_get_pointer(seat) : NULL;
    if (!window || !pointer)
        return;

    unsigned state = view->mouseButtons | keyModifiers(input->modifiers);
    uint32_t time = api.g_get_monotonic_time() / 1000;
    if (input->kind == WebKitGTKPointerMotion || input->kind == WebKitGTKPointerScroll) {
        int type = input->kind == WebKitGTKPointerMotion ? GdkMotionNotify : GdkScroll;
        dispatchPointer(widget, window, pointer, input, type, time, state);
        return;
    }
    if (input->kind != WebKitGTKPointerButton || input->button < 1 || input->button > 5)
        return;

    unsigned buttonMask = GdkButton1Mask << (input->button - 1);
    if (input->pressed) {
        api.gtk_widget_grab_focus(widget);
        dispatchPointer(widget, window, pointer, input, GdkButtonPress, time, state);
        if (input->clickCount == 2 || input->clickCount == 3)
            dispatchPointer(widget, window, pointer, input,
                input->clickCount == 2 ? GdkDoubleButtonPress : GdkTripleButtonPress, time, state);
        view->mouseButtons |= buttonMask;
    } else {
        dispatchPointer(widget, window, pointer, input, GdkButtonRelease, time, state);
        view->mouseButtons &= ~buttonMask;
    }
}

void WebKitGTKStop(WebKitGTKView *view)
{
    api.webkit_web_view_stop_loading(view->webView);
}

void WebKitGTKReload(WebKitGTKView *view, int bypassCache)
{
    if (bypassCache)
        api.webkit_web_view_reload_bypass_cache(view->webView);
    else
        api.webkit_web_view_reload(view->webView);
}

void WebKitGTKGoBack(WebKitGTKView *view)
{
    api.webkit_web_view_go_back(view->webView);
}

unsigned long WebKitGTKHistoryRevision(WebKitGTKView *view)
{
    return view->historyRevision;
}

static WebKitBackForwardListItem *historyItem(WebKitGTKView *view, int offset)
{
    WebKitBackForwardList *list = api.webkit_web_view_get_back_forward_list(view->webView);
    return api.webkit_back_forward_list_get_nth_item(list, offset);
}

static const char historyIdentifierKey[] = "darling-webkit-history-identifier";

WebKitGTKHistoryItem WebKitGTKGetHistoryItem(WebKitGTKView *view, int offset)
{
    WebKitBackForwardListItem *item = historyItem(view, offset);
    if (!item)
        return (WebKitGTKHistoryItem){ 0 };
    uint32_t identifier = (uintptr_t)api.g_object_get_data(item, historyIdentifierKey);
    if (!identifier) {
        identifier = ++view->nextHistoryIdentifier;
        if (!identifier)
            identifier = ++view->nextHistoryIdentifier;
        api.g_object_set_data(item, historyIdentifierKey, (void *)(uintptr_t)identifier);
    }
    return (WebKitGTKHistoryItem){
        identifier,
        api.webkit_back_forward_list_item_get_uri(item),
        api.webkit_back_forward_list_item_get_original_uri(item),
        api.webkit_back_forward_list_item_get_title(item),
    };
}

int WebKitGTKGoToItem(WebKitGTKView *view, uint32_t identifier)
{
    if (!identifier)
        return 0;
    for (int direction = -1; direction <= 1; direction += 2) {
        for (int offset = direction; ; offset += direction) {
            WebKitBackForwardListItem *item = historyItem(view, offset);
            if (!item)
                break;
            if ((uintptr_t)api.g_object_get_data(item, historyIdentifierKey) == identifier) {
                api.webkit_web_view_go_to_back_forward_list_item(view->webView, item);
                return 1;
            }
        }
    }
    return 0;
}

void WebKitGTKGoForward(WebKitGTKView *view)
{
    api.webkit_web_view_go_forward(view->webView);
}

WebKitGTKPageState WebKitGTKGetPageState(WebKitGTKView *view)
{
    const char *uri = api.webkit_web_view_get_uri(view->webView);
    int loading = api.webkit_web_view_is_loading(view->webView);
    void *certificate = NULL;
    unsigned tlsErrors = 0;
    int secure = !loading && !view->loadFailed && !view->insecureContent &&
        uri && !strncmp(uri, "https://", 8) &&
        api.webkit_website_data_manager_get_tls_errors_policy(
            api.webkit_web_view_get_website_data_manager(view->webView)) == 1 &&
        api.webkit_web_view_get_tls_info(view->webView, &certificate, &tlsErrors) &&
        certificate && !tlsErrors;
    return (WebKitGTKPageState){
        .uri = uri,
        .title = api.webkit_web_view_get_title(view->webView),
        .progress = api.webkit_web_view_get_estimated_load_progress(view->webView),
        .loading = loading,
        .canGoBack = api.webkit_web_view_can_go_back(view->webView),
        .canGoForward = api.webkit_web_view_can_go_forward(view->webView),
        .playingAudio = api.webkit_web_view_is_playing_audio(view->webView),
        .cameraCaptureState = api.webkit_web_view_get_camera_capture_state(view->webView),
        .microphoneCaptureState = api.webkit_web_view_get_microphone_capture_state(view->webView),
        .hasOnlySecureContent = secure,
        .inFullscreen = view->inFullscreen,
    };
}

unsigned long WebKitGTKPaintRevision(WebKitGTKView *view)
{
    return view->paintRevision;
}

struct PNGBuffer {
    unsigned char *bytes;
    size_t length;
    size_t capacity;
};

static int writePNG(void *data, const unsigned char *bytes, unsigned int length)
{
    struct PNGBuffer *buffer = data;
    const int writeError = 11; /* CAIRO_STATUS_WRITE_ERROR */
    if (length > WebKitGTKMaxMessageSize - buffer->length)
        return writeError;

    size_t total = buffer->length + length;
    if (total > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity * 2 : 4096;
        if (capacity < total)
            capacity = total;
        if (capacity > WebKitGTKMaxMessageSize)
            capacity = WebKitGTKMaxMessageSize;
        unsigned char *grown = realloc(buffer->bytes, capacity);
        if (!grown)
            return writeError;
        buffer->bytes = grown;
        buffer->capacity = capacity;
    }
    if (length)
        memcpy(buffer->bytes + buffer->length, bytes, length);
    buffer->length = total;
    return 0;
}

static void replyPNG(cairo_surface_t *surface, WebKitGTKBinaryReply reply, void *data)
{
    /* GdkPixbuf may launch an encoder process. Cairo encodes inside the helper. */
    struct PNGBuffer buffer = { 0 };
    if (!surface || api.cairo_surface_write_to_png_stream(surface, writePNG, &buffer))
        reply(NULL, 0, data);
    else
        reply(buffer.bytes, buffer.length, data);
    free(buffer.bytes);
}

struct SnapshotRequest {
    WebKitGTKSnapshotOptions options;
    WebKitGTKBinaryReply reply;
    void *data;
};

static void replySnapshot(GdkPixbuf *pixbuf, struct SnapshotRequest *request)
{
    WebKitGTKSnapshotOptions rect = request->options;
    GdkPixbuf *scaled = NULL;
    if (pixbuf && rect.x >= 0 && rect.y >= 0 && rect.width > 0 && rect.height > 0
        && rect.x <= api.gdk_pixbuf_get_width(pixbuf) - rect.width
        && rect.y <= api.gdk_pixbuf_get_height(pixbuf) - rect.height
        && rect.outputWidth > 0 && rect.outputHeight > 0
        && (uint64_t)rect.outputWidth * rect.outputHeight <= 16 * 1024 * 1024) {
        GdkPixbuf *crop = api.gdk_pixbuf_new_subpixbuf(pixbuf, rect.x, rect.y, rect.width, rect.height);
        if (crop) {
            /* GDK_INTERP_BILINEAR */
            scaled = api.gdk_pixbuf_scale_simple(crop, rect.outputWidth, rect.outputHeight, 2);
            api.g_object_unref(crop);
        }
    }
    if (scaled) {
        /* CAIRO_FORMAT_ARGB32 */
        cairo_surface_t *surface = api.cairo_image_surface_create(0, rect.outputWidth, rect.outputHeight);
        cairo_t *context = api.cairo_create(surface);
        api.gdk_cairo_set_source_pixbuf(context, scaled, 0, 0);
        api.cairo_paint(context);
        api.cairo_destroy(context);
        replyPNG(surface, request->reply, request->data);
        api.cairo_surface_destroy(surface);
        api.g_object_unref(scaled);
    } else {
        request->reply(NULL, 0, request->data);
    }
    if (pixbuf)
        api.g_object_unref(pixbuf);
    free(request);
}

static GdkPixbuf *snapshotPixbuf(GObject *source, GAsyncResult *result)
{
    cairo_surface_t *surface = api.webkit_web_view_get_snapshot_finish((WebKitWebView *)source, result, NULL);
    if (!surface)
        return NULL;

    GdkPixbuf *pixbuf = api.gdk_pixbuf_get_from_surface(surface, 0, 0,
        api.cairo_image_surface_get_width(surface), api.cairo_image_surface_get_height(surface));
    api.cairo_surface_destroy(surface);
    return pixbuf;
}

static void snapshotFinished(GObject *source, GAsyncResult *result, void *data)
{
    replySnapshot(snapshotPixbuf(source, result), data);
}

static void frameFinished(GObject *source, GAsyncResult *result, void *data)
{
    struct SnapshotRequest *request = data;
    cairo_surface_t *surface = api.webkit_web_view_get_snapshot_finish((WebKitWebView *)source, result, NULL);
    replyPNG(surface, request->reply, request->data);
    if (surface)
        api.cairo_surface_destroy(surface);
    free(request);
}

void WebKitGTKRequestFrame(WebKitGTKView *view, WebKitGTKBinaryReply reply, void *data)
{
    struct SnapshotRequest *request = malloc(sizeof(*request));
    if (!request) {
        reply(NULL, 0, data);
        return;
    }
    *request = (struct SnapshotRequest){ .reply = reply, .data = data };
    /* WEBKIT_SNAPSHOT_REGION_VISIBLE and WEBKIT_SNAPSHOT_OPTIONS_NONE */
    api.webkit_web_view_get_snapshot(view->webView, 0, 0, NULL, frameFinished, request);
}

void WebKitGTKTakeSnapshot(WebKitGTKView *view, WebKitGTKSnapshotOptions options,
    WebKitGTKBinaryReply reply, void *data)
{
    struct SnapshotRequest *request = malloc(sizeof(*request));
    if (!request) {
        reply(NULL, 0, data);
        return;
    }
    *request = (struct SnapshotRequest){ options, reply, data };
    if (options.afterUpdates) {
        /* WEBKIT_SNAPSHOT_REGION_VISIBLE, optionally with TRANSPARENT_BACKGROUND. */
        const int transparentBackground = 1 << 1;
        api.webkit_web_view_get_snapshot(view->webView, 0,
            options.transparentBackground ? transparentBackground : 0, NULL, snapshotFinished, request);
    } else {
        GdkPixbuf *pixbuf = api.gtk_offscreen_window_get_pixbuf((GtkOffscreenWindow *)view->window);
        replySnapshot(pixbuf, request);
    }
}

void WebKitGTKFree(void *buffer)
{
    api.g_free(buffer);
}
