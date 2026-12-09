/*
 This file is part of Darling.
 Copyright (C) 2026 Darling Developers
 Licensed under GPLv3.
*/

#include "arm64-jit-internal.h"

#ifdef MLDR_ARM64_X11

#include <X11/extensions/XKBrules.h>

void Arm64JitCallbacks::handle_x11_display_call() {
    static void* library = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    static void* randr = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
    static void* cursor = dlopen("libXcursor.so.1", RTLD_NOW | RTLD_LOCAL);
    const auto reg = [&](unsigned index) { return jit_ptr->reg(index); };
    const uint64_t argument = reg(0);
    Display* display = nullptr;
    {
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        if (address_space_.x11_displays.count(argument))
            display = reinterpret_cast<Display*>(argument);
    }
    switch (jit_ptr->reg(16)) {
    case 0: {
        static auto open_display = library
            ? reinterpret_cast<decltype(&XOpenDisplay)>(dlsym(library, "XOpenDisplay")) : nullptr;
        auto* name = reinterpret_cast<const char*>(host_pointer(argument));
        Display* display = open_display && (!argument || name) ? open_display(name) : nullptr;
        if (display) {
            add_mapping(reinterpret_cast<uintptr_t>(display), sizeof(*display),
                        reinterpret_cast<uint8_t*>(display));
            const auto screens = reinterpret_cast<uintptr_t>(display->screens);
            const auto screen_bytes = sizeof(Screen) * display->nscreens;
            add_mapping(screens, screen_bytes, reinterpret_cast<uint8_t*>(screens));
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            address_space_.x11_displays.emplace(reinterpret_cast<uintptr_t>(display),
                                                std::make_pair(screens, screen_bytes));
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(display));
        break;
    }
    case 1: {
        static auto close_display = library
            ? reinterpret_cast<decltype(&XCloseDisplay)>(dlsym(library, "XCloseDisplay")) : nullptr;
        std::pair<uint64_t, size_t> screens;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            auto entry = address_space_.x11_displays.find(argument);
            if (entry == address_space_.x11_displays.end() || !close_display) {
                jit_ptr->set_reg(0, 0);
                break;
            }
            screens = entry->second;
            address_space_.x11_displays.erase(entry);
        }
        remove_mapping(screens.first, screens.second);
        remove_mapping(argument, sizeof(Display));
        jit_ptr->set_reg(0, close_display(reinterpret_cast<Display*>(argument)));
        break;
    }
    case 2: {
        static auto set_error_handler = library
            ? reinterpret_cast<decltype(&XSetErrorHandler)>(dlsym(library, "XSetErrorHandler")) : nullptr;
        if (set_error_handler) {
            set_error_handler([](Display*, XErrorEvent* event) {
                fprintf(stderr, "X11 error %u for request %u:%u\n",
                        event->error_code, event->request_code, event->minor_code);
                return 0;
            });
        }
        break;
    }
    case 3: {
        static auto set_repeat = library ? reinterpret_cast<decltype(&XkbSetDetectableAutoRepeat)>(
            dlsym(library, "XkbSetDetectableAutoRepeat")) : nullptr;
        const auto output = jit_ptr->reg(2);
        auto* supported = reinterpret_cast<Bool*>(guest_buffer(output, sizeof(Bool)));
        Bool result = False;
        if (set_repeat && (!output || supported)) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument)) {
                result = set_repeat(reinterpret_cast<Display*>(argument),
                                    static_cast<Bool>(jit_ptr->reg(1)), supported);
            }
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 4: {
        static auto version = library ? reinterpret_cast<decltype(&XkbLibraryVersion)>(
            dlsym(library, "XkbLibraryVersion")) : nullptr;
        auto* major = reinterpret_cast<int*>(guest_buffer(argument, sizeof(int)));
        auto* minor = reinterpret_cast<int*>(guest_buffer(jit_ptr->reg(1), sizeof(int)));
        jit_ptr->set_reg(0, version && major && minor && version(major, minor));
        break;
    }
    case 5: {
        static auto query = library ? reinterpret_cast<decltype(&XkbQueryExtension)>(
            dlsym(library, "XkbQueryExtension")) : nullptr;
        int* outputs[5] = {};
        bool valid = query != nullptr;
        for (unsigned index = 0; index < 5; ++index) {
            const auto address = jit_ptr->reg(index + 1);
            outputs[index] = reinterpret_cast<int*>(guest_buffer(address, sizeof(int)));
            valid &= !address || outputs[index];
        }
        Bool result = False;
        if (valid) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument)) {
                result = query(reinterpret_cast<Display*>(argument),
                               outputs[0], outputs[1], outputs[2], outputs[3], outputs[4]);
            }
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 6: {
        static auto set_locale = library ? reinterpret_cast<decltype(&XSetLocaleModifiers)>(
            dlsym(library, "XSetLocaleModifiers")) : nullptr;
        const auto* name = reinterpret_cast<const char*>(host_pointer(argument));
        if (set_locale && name)
            set_locale(name);
        break;
    }
    case 7: {
        static auto open_im = library ? reinterpret_cast<decltype(&XOpenIM)>(
            dlsym(library, "XOpenIM")) : nullptr;
        XIM input = nullptr;
        if (open_im && !(jit_ptr->reg(1) | jit_ptr->reg(2) | jit_ptr->reg(3))) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument)) {
                input = open_im(reinterpret_cast<Display*>(argument), nullptr, nullptr, nullptr);
                if (input)
                    address_space_.x11_input_methods.emplace(reinterpret_cast<uintptr_t>(input), argument);
            }
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(input));
        break;
    }
    case 8: {
        static auto close_im = library ? reinterpret_cast<decltype(&XCloseIM)>(
            dlsym(library, "XCloseIM")) : nullptr;
        Status result = 0;
        if (close_im) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_input_methods.erase(argument))
                result = close_im(reinterpret_cast<XIM>(argument));
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 9: {
        static auto query = randr ? reinterpret_cast<decltype(&XRRQueryExtension)>(
            dlsym(randr, "XRRQueryExtension")) : nullptr;
        auto* event = reinterpret_cast<int*>(guest_buffer(jit_ptr->reg(1), sizeof(int)));
        auto* error = reinterpret_cast<int*>(guest_buffer(jit_ptr->reg(2), sizeof(int)));
        Bool result = False;
        if (query && event && error) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument))
                result = query(reinterpret_cast<Display*>(argument), event, error);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 10: {
        static auto select_input = randr ? reinterpret_cast<decltype(&XRRSelectInput)>(
            dlsym(randr, "XRRSelectInput")) : nullptr;
        if (select_input) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_displays.count(argument)) {
                select_input(reinterpret_cast<Display*>(argument), jit_ptr->reg(1),
                             static_cast<int>(jit_ptr->reg(2)));
            }
        }
        break;
    }
    case 11: {
        static auto get = randr ? reinterpret_cast<decltype(&XRRGetScreenResources)>(
            dlsym(randr, "XRRGetScreenResources")) : nullptr;
        auto* value = get && display ? get(display, reg(1)) : nullptr;
        if (value) {
            map_x11_result(value);
            map_x11_result(value->outputs, value->noutput);
            map_x11_result(value->crtcs, value->ncrtc);
            map_x11_result(value->modes, value->nmode);
            for (int index = 0; index < value->nmode; ++index)
                map_x11_result(value->modes[index].name, value->modes[index].nameLength + 1);
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(value));
        break;
    }
    case 12: {
        static auto release = randr ? reinterpret_cast<decltype(&XRRFreeScreenResources)>(
            dlsym(randr, "XRRFreeScreenResources")) : nullptr;
        auto* value = reinterpret_cast<XRRScreenResources*>(host_pointer(argument));
        if (release && value) {
            for (int index = 0; index < value->nmode; ++index)
                unmap_x11_result(value->modes[index].name, value->modes[index].nameLength + 1);
            unmap_x11_result(value->outputs, value->noutput);
            unmap_x11_result(value->crtcs, value->ncrtc);
            unmap_x11_result(value->modes, value->nmode);
            unmap_x11_result(value);
            release(value);
        }
        break;
    }
    case 13: {
        static auto get = randr ? reinterpret_cast<decltype(&XRRGetOutputInfo)>(
            dlsym(randr, "XRRGetOutputInfo")) : nullptr;
        auto* resources = reinterpret_cast<XRRScreenResources*>(host_pointer(reg(1)));
        auto* value = get && display && resources ? get(display, resources, reg(2)) : nullptr;
        if (value) {
            map_x11_result(value);
            map_x11_result(value->name, value->nameLen + 1);
            map_x11_result(value->modes, value->nmode);
            map_x11_result(value->crtcs, value->ncrtc);
            map_x11_result(value->clones, value->nclone);
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(value));
        break;
    }
    case 14: {
        static auto release = randr ? reinterpret_cast<decltype(&XRRFreeOutputInfo)>(
            dlsym(randr, "XRRFreeOutputInfo")) : nullptr;
        auto* value = reinterpret_cast<XRROutputInfo*>(host_pointer(argument));
        if (release && value) {
            unmap_x11_result(value->name, value->nameLen + 1);
            unmap_x11_result(value->modes, value->nmode);
            unmap_x11_result(value->crtcs, value->ncrtc);
            unmap_x11_result(value->clones, value->nclone);
            unmap_x11_result(value);
            release(value);
        }
        break;
    }
    case 15: {
        static auto get = randr ? reinterpret_cast<decltype(&XRRGetCrtcInfo)>(
            dlsym(randr, "XRRGetCrtcInfo")) : nullptr;
        auto* resources = reinterpret_cast<XRRScreenResources*>(host_pointer(reg(1)));
        auto* value = get && display && resources ? get(display, resources, reg(2)) : nullptr;
        if (value) {
            map_x11_result(value);
            map_x11_result(value->outputs, value->noutput);
            map_x11_result(value->possible, value->npossible);
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(value));
        break;
    }
    case 16: {
        static auto release = randr ? reinterpret_cast<decltype(&XRRFreeCrtcInfo)>(
            dlsym(randr, "XRRFreeCrtcInfo")) : nullptr;
        auto* value = reinterpret_cast<XRRCrtcInfo*>(host_pointer(argument));
        if (release && value) {
            unmap_x11_result(value->outputs, value->noutput);
            unmap_x11_result(value->possible, value->npossible);
            unmap_x11_result(value);
            release(value);
        }
        break;
    }
    case 17: {
        static auto intern = library ? reinterpret_cast<decltype(&XInternAtom)>(
            dlsym(library, "XInternAtom")) : nullptr;
        const auto* name = reinterpret_cast<const char*>(host_pointer(reg(1)));
        jit_ptr->set_reg(0, intern && display && name ? intern(display, name, reg(2)) : None);
        break;
    }
    case 18: {
        static auto property = randr ? reinterpret_cast<decltype(&XRRGetOutputProperty)>(
            dlsym(randr, "XRRGetOutputProperty")) : nullptr;
        uint64_t stack[5];
        const auto* arguments = guest_buffer(jit_ptr->sp(), sizeof(stack));
        int status = BadValue;
        if (property && display && arguments) {
            std::memcpy(stack, arguments, sizeof(stack));
            auto* type = reinterpret_cast<Atom*>(guest_buffer(stack[0], sizeof(Atom)));
            auto* format = reinterpret_cast<int*>(guest_buffer(stack[1], sizeof(int)));
            auto* items = reinterpret_cast<unsigned long*>(guest_buffer(stack[2], sizeof(unsigned long)));
            auto* bytes_after = reinterpret_cast<unsigned long*>(guest_buffer(stack[3], sizeof(unsigned long)));
            auto* output = reinterpret_cast<unsigned char**>(guest_buffer(stack[4], sizeof(unsigned char*)));
            if (type && format && items && bytes_after && output) {
                status = property(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6),
                                  reg(7), type, format, items, bytes_after, output);
                if (status == Success && *output) {
                    const size_t stride = *format == 32 ? sizeof(long) : *format == 16 ? 2 : 1;
                    const size_t size = *items * stride + 1;
                    map_x11_result(*output, size);
                    std::lock_guard<std::mutex> lock(address_space_.mutex);
                    address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*output), size);
                }
            }
        }
        jit_ptr->set_reg(0, status);
        break;
    }
    case 19: {
        static auto release = library ? reinterpret_cast<decltype(&XFree)>(dlsym(library, "XFree")) : nullptr;
        size_t bytes = 0;
        {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            const auto entry = address_space_.x11_free_buffers.find(argument);
            if (entry != address_space_.x11_free_buffers.end()) {
                bytes = entry->second;
                address_space_.x11_free_buffers.erase(entry);
            }
        }
        if (bytes && release) {
            remove_mapping(argument, bytes);
            jit_ptr->set_reg(0, release(reinterpret_cast<void*>(argument)));
        } else {
            jit_ptr->set_reg(0, 0);
        }
        break;
    }
#define X11_SYMBOL(symbol) \
    static const auto function = library ? reinterpret_cast<decltype(&symbol)>(dlsym(library, #symbol)) : nullptr
    case 20: {
        static void* gl = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
        static const auto choose = gl ? reinterpret_cast<decltype(&glXChooseVisual)>(
            dlsym(gl, "glXChooseVisual")) : nullptr;
        std::vector<int> attributes;
        for (unsigned index = 0; index < 128; ++index) {
            const auto* entry = guest_buffer(reg(2) + index * sizeof(int), sizeof(int));
            if (!entry)
                break;
            int value;
            std::memcpy(&value, entry, sizeof(value));
            attributes.push_back(value);
            if (value == None)
                break;
        }
        auto* visual = choose && display && !attributes.empty() && attributes.back() == None
            ? choose(display, reg(1), attributes.data()) : nullptr;
        if (visual) {
            map_x11_result(visual);
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(visual), sizeof(*visual));
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(visual));
        break;
    }
    case 21: {
        X11_SYMBOL(XCreateColormap);
        auto* visual = reinterpret_cast<Visual*>(reg(2));
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), visual, reg(3)) : None);
        break;
    }
    case 22: {
        X11_SYMBOL(XCreateWindow);
        uint64_t stack[4];
        const auto* args = guest_buffer(jit_ptr->sp(), sizeof(stack));
        Window result = None;
        if (function && display && args) {
            std::memcpy(stack, args, sizeof(stack));
            auto* attrs = reinterpret_cast<XSetWindowAttributes*>(guest_buffer(stack[3], sizeof(XSetWindowAttributes)));
            if (attrs || !stack[2]) {
                result = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7),
                                  stack[0], reinterpret_cast<Visual*>(stack[1]), stack[2], attrs);
            }
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 23: {
        X11_SYMBOL(XSelectInput);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2)) : 0);
        break;
    }
    case 24: {
        X11_SYMBOL(XSetWMProtocols);
        const auto count = static_cast<int32_t>(reg(3));
        auto* atoms = count > 0 ? reinterpret_cast<Atom*>(guest_buffer(reg(2), count * sizeof(Atom))) : nullptr;
        jit_ptr->set_reg(0, function && display && atoms ? function(display, reg(1), atoms, count) : 0);
        break;
    }
    case 25: {
        X11_SYMBOL(XSetClassHint);
        const auto* guest = guest_buffer(reg(2), sizeof(XClassHint));
        int result = 0;
        if (function && display && guest) {
            XClassHint hint;
            std::memcpy(&hint, guest, sizeof(hint));
            hint.res_name = reinterpret_cast<char*>(host_pointer(reinterpret_cast<uintptr_t>(hint.res_name)));
            hint.res_class = reinterpret_cast<char*>(host_pointer(reinterpret_cast<uintptr_t>(hint.res_class)));
            result = function(display, reg(1), &hint);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 26: {
        X11_SYMBOL(XSetWindowBackgroundPixmap);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2)) : 0);
        break;
    }
    case 27: {
        X11_SYMBOL(XChangeProperty);
        const auto format = static_cast<int32_t>(reg(4));
        const auto count = static_cast<int32_t>(reg(7));
        const size_t item_size = format == 32 ? sizeof(long) : format == 16 ? 2 : format == 8 ? 1 : 0;
        const auto* data = count > 0 && item_size ? guest_buffer(reg(6), count * item_size) : nullptr;
        jit_ptr->set_reg(0, function && display && item_size && (data || count == 0)
            ? function(display, reg(1), reg(2), reg(3), format, reg(5), data, count) : 0);
        break;
    }
    case 28: {
        X11_SYMBOL(XSetTransientForHint);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2)) : 0);
        break;
    }
    case 29: {
        X11_SYMBOL(XAllocSizeHints);
        auto* hints = function ? function() : nullptr;
        if (hints) {
            map_x11_result(hints);
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(hints), sizeof(*hints));
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(hints));
        break;
    }
    case 30: {
        X11_SYMBOL(XSetWMSizeHints);
        auto* hints = reinterpret_cast<XSizeHints*>(guest_buffer(reg(2), sizeof(XSizeHints)));
        if (function && display && hints)
            function(display, reg(1), hints, reg(3));
        break;
    }
    case 31: {
        X11_SYMBOL(XMapWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 32: {
        X11_SYMBOL(XDestroyWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 33: {
        X11_SYMBOL(XFlush);
        jit_ptr->set_reg(0, function && display ? function(display) : 0);
        break;
    }
    case 34: {
        X11_SYMBOL(XCreateIC);
        // The backend supplies input style, client window, and focus window.
        uint64_t stack[7];
        const auto* args = guest_buffer(jit_ptr->sp(), sizeof(stack));
        XIC context = nullptr;
        if (function && args) {
            std::memcpy(stack, args, sizeof(stack));
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_input_methods.count(argument) && !stack[6]) {
                context = function(reinterpret_cast<XIM>(argument),
                    XNInputStyle, stack[1], XNClientWindow, stack[3], XNFocusWindow, stack[5], nullptr);
                if (context)
                    address_space_.x11_input_contexts.emplace(reinterpret_cast<uintptr_t>(context), argument);
            }
        }
        jit_ptr->set_reg(0, reinterpret_cast<uintptr_t>(context));
        break;
    }
    case 35: {
        X11_SYMBOL(XDestroyIC);
        if (function) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_input_contexts.erase(argument))
                function(reinterpret_cast<XIC>(argument));
        }
        break;
    }
    case 36: {
        static const auto load = cursor ? reinterpret_cast<decltype(&XcursorLibraryLoadCursor)>(
            dlsym(cursor, "XcursorLibraryLoadCursor")) : nullptr;
        const auto* name = reinterpret_cast<const char*>(host_pointer(reg(1)));
        jit_ptr->set_reg(0, load && display && name ? load(display, name) : None);
        break;
    }
    case 37: {
        X11_SYMBOL(XCreateBitmapFromData);
        const auto width = static_cast<uint32_t>(reg(3));
        const auto height = static_cast<uint32_t>(reg(4));
        const size_t bytes = ((static_cast<size_t>(width) + 7) / 8) * height;
        const auto* data = reinterpret_cast<const char*>(guest_buffer(reg(2), bytes));
        jit_ptr->set_reg(0, function && display && data
            ? function(display, reg(1), data, width, height) : None);
        break;
    }
    case 38: {
        X11_SYMBOL(XCreatePixmapCursor);
        auto* foreground = reinterpret_cast<XColor*>(guest_buffer(reg(3), sizeof(XColor)));
        auto* background = reinterpret_cast<XColor*>(guest_buffer(reg(4), sizeof(XColor)));
        jit_ptr->set_reg(0, function && display && foreground && background
            ? function(display, reg(1), reg(2), foreground, background, reg(5), reg(6)) : None);
        break;
    }
    case 39: {
        X11_SYMBOL(XFreeCursor);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 40: {
        X11_SYMBOL(XDefineCursor);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2)) : 0);
        break;
    }
    case 41: {
        X11_SYMBOL(XStoreName);
        const auto* name = reinterpret_cast<const char*>(host_pointer(reg(2)));
        jit_ptr->set_reg(0, function && display && name ? function(display, reg(1), name) : 0);
        break;
    }
    case 42: {
        X11_SYMBOL(XMoveResizeWindow);
        jit_ptr->set_reg(0, function && display
            ? function(display, reg(1), reg(2), reg(3), reg(4), reg(5)) : 0);
        break;
    }
    case 43: {
        X11_SYMBOL(XPending);
        jit_ptr->set_reg(0, function && display ? function(display) : 0);
        break;
    }
    case 44: {
        X11_SYMBOL(XNextEvent);
        auto* event = reinterpret_cast<XEvent*>(guest_buffer(reg(1), sizeof(XEvent)));
        const int result = function && display && event ? function(display, event) : 0;
        if (getenv("DARLING_ARM64_SAMPLE") && event &&
            (event->type == ButtonPress || event->type == ButtonRelease ||
             event->type == KeyPress || event->type == KeyRelease)) {
            fprintf(stderr, "arm64 JIT: X11 input type=%d window=%#lx\n",
                    event->type, event->xany.window);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 45: {
        X11_SYMBOL(XFilterEvent);
        auto* event = reinterpret_cast<XEvent*>(guest_buffer(argument, sizeof(XEvent)));
        jit_ptr->set_reg(0, function && event ? function(event, reg(1)) : False);
        break;
    }
    case 46: {
        X11_SYMBOL(XSync);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 47: {
        X11_SYMBOL(XGetWindowProperty);
        uint64_t stack[4];
        const auto* arguments = guest_buffer(jit_ptr->sp(), sizeof(stack));
        int status = BadValue;
        if (function && display && arguments) {
            std::memcpy(stack, arguments, sizeof(stack));
            auto* type = reinterpret_cast<Atom*>(guest_buffer(reg(7), sizeof(Atom)));
            auto* format = reinterpret_cast<int*>(guest_buffer(stack[0], sizeof(int)));
            auto* items = reinterpret_cast<unsigned long*>(guest_buffer(stack[1], sizeof(unsigned long)));
            auto* bytes_after = reinterpret_cast<unsigned long*>(guest_buffer(stack[2], sizeof(unsigned long)));
            auto* output = reinterpret_cast<unsigned char**>(guest_buffer(stack[3], sizeof(unsigned char*)));
            if (type && format && items && bytes_after && output) {
                status = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6),
                                  type, format, items, bytes_after, output);
                if (status == Success && *output) {
                    const size_t stride = *format == 32 ? sizeof(long) : *format == 16 ? 2 : 1;
                    const size_t size = *items * stride + 1;
                    map_x11_result(*output, size);
                    std::lock_guard<std::mutex> lock(address_space_.mutex);
                    address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*output), size);
                }
            }
        }
        jit_ptr->set_reg(0, status);
        break;
    }
    case 48: {
        X11_SYMBOL(XRaiseWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 49: {
        X11_SYMBOL(XLowerWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 50: {
        X11_SYMBOL(XUnmapWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 51: {
        X11_SYMBOL(XIconifyWindow);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2)) : 0);
        break;
    }
    case 52: {
        X11_SYMBOL(XRestackWindows);
        const auto count = static_cast<int32_t>(reg(2));
        auto* windows = count > 0 ? reinterpret_cast<Window*>(guest_buffer(reg(1), count * sizeof(Window))) : nullptr;
        jit_ptr->set_reg(0, function && display && windows ? function(display, windows, count) : 0);
        break;
    }
    case 53: {
        X11_SYMBOL(XCreateSimpleWindow);
        uint64_t background;
        const auto* source = guest_buffer(jit_ptr->sp(), sizeof(background));
        Window result = None;
        if (function && display && source) {
            std::memcpy(&background, source, sizeof(background));
            result = function(display, reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7), background);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 54: {
        X11_SYMBOL(XSendEvent);
        auto* event = reinterpret_cast<XEvent*>(guest_buffer(reg(4), sizeof(XEvent)));
        jit_ptr->set_reg(0, function && display && event
            ? function(display, reg(1), reg(2), reg(3), event) : 0);
        break;
    }
    case 55: {
        X11_SYMBOL(XSetInputFocus);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2), reg(3)) : 0);
        break;
    }
    case 56: {
        X11_SYMBOL(XGetInputFocus);
        auto* focus = reinterpret_cast<Window*>(guest_buffer(reg(1), sizeof(Window)));
        auto* revert = reinterpret_cast<int*>(guest_buffer(reg(2), sizeof(int)));
        jit_ptr->set_reg(0, function && display && focus && revert ? function(display, focus, revert) : 0);
        break;
    }
    case 57: {
        X11_SYMBOL(XFreeColormap);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 58: {
        X11_SYMBOL(XFreePixmap);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : 0);
        break;
    }
    case 59: {
        X11_SYMBOL(XGetGeometry);
        uint64_t depth;
        const auto* argument = guest_buffer(jit_ptr->sp(), sizeof(depth));
        Status status = 0;
        if (function && display && argument) {
            std::memcpy(&depth, argument, sizeof(depth));
            auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
            auto* x = reinterpret_cast<int*>(guest_buffer(reg(3), sizeof(int)));
            auto* y = reinterpret_cast<int*>(guest_buffer(reg(4), sizeof(int)));
            auto* width = reinterpret_cast<unsigned*>(guest_buffer(reg(5), sizeof(unsigned)));
            auto* height = reinterpret_cast<unsigned*>(guest_buffer(reg(6), sizeof(unsigned)));
            auto* border = reinterpret_cast<unsigned*>(guest_buffer(reg(7), sizeof(unsigned)));
            auto* actualDepth = reinterpret_cast<unsigned*>(guest_buffer(depth, sizeof(unsigned)));
            if (root && x && y && width && height && border && actualDepth)
                status = function(display, reg(1), root, x, y, width, height, border, actualDepth);
        }
        jit_ptr->set_reg(0, status);
        break;
    }
    case 60: {
        X11_SYMBOL(XQueryTree);
        auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
        auto* parent = reinterpret_cast<Window*>(guest_buffer(reg(3), sizeof(Window)));
        auto* children = reinterpret_cast<Window**>(guest_buffer(reg(4), sizeof(Window*)));
        auto* count = reinterpret_cast<unsigned*>(guest_buffer(reg(5), sizeof(unsigned)));
        Status status = 0;
        if (function && display && root && parent && children && count) {
            status = function(display, reg(1), root, parent, children, count);
            if (status && *children) {
                const size_t size = *count * sizeof(Window);
                map_x11_result(*children, *count);
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.x11_free_buffers.emplace(reinterpret_cast<uintptr_t>(*children), size);
            }
        }
        jit_ptr->set_reg(0, status);
        break;
    }
    case 61:
    case 62: {
        using SetFocus = decltype(&XSetICFocus);
        static auto focus = library ? reinterpret_cast<SetFocus>(dlsym(library, "XSetICFocus")) : nullptr;
        static auto unfocus = library ? reinterpret_cast<SetFocus>(dlsym(library, "XUnsetICFocus")) : nullptr;
        const auto function = reg(16) == 61 ? focus : unfocus;
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        if (function && address_space_.x11_input_contexts.count(argument))
            function(reinterpret_cast<XIC>(argument));
        break;
    }
    case 63: {
        X11_SYMBOL(XQueryPointer);
        uint64_t mask_address;
        const auto* stack = guest_buffer(jit_ptr->sp(), sizeof(mask_address));
        Bool result = False;
        if (function && display && stack) {
            std::memcpy(&mask_address, stack, sizeof(mask_address));
            auto* root = reinterpret_cast<Window*>(guest_buffer(reg(2), sizeof(Window)));
            auto* child = reinterpret_cast<Window*>(guest_buffer(reg(3), sizeof(Window)));
            auto* root_x = reinterpret_cast<int*>(guest_buffer(reg(4), sizeof(int)));
            auto* root_y = reinterpret_cast<int*>(guest_buffer(reg(5), sizeof(int)));
            auto* window_x = reinterpret_cast<int*>(guest_buffer(reg(6), sizeof(int)));
            auto* window_y = reinterpret_cast<int*>(guest_buffer(reg(7), sizeof(int)));
            auto* mask = reinterpret_cast<unsigned*>(guest_buffer(mask_address, sizeof(unsigned)));
            if (root && child && root_x && root_y && window_x && window_y && mask)
                result = function(display, reg(1), root, child, root_x, root_y, window_x, window_y, mask);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 64: {
        X11_SYMBOL(XLookupString);
        auto* event = reinterpret_cast<XKeyEvent*>(guest_buffer(argument, sizeof(XKeyEvent)));
        const auto count = static_cast<int32_t>(reg(2));
        auto* buffer = count > 0 ? reinterpret_cast<char*>(guest_buffer(reg(1), count)) : nullptr;
        auto* symbol = reinterpret_cast<KeySym*>(guest_buffer(reg(3), sizeof(KeySym)));
        auto* compose = reinterpret_cast<XComposeStatus*>(guest_buffer(reg(4), sizeof(XComposeStatus)));
        jit_ptr->set_reg(0, function && event && buffer && (!reg(3) || symbol) && (!reg(4) || compose)
            ? function(event, buffer, count, symbol, compose) : 0);
        break;
    }
    case 65: {
        X11_SYMBOL(Xutf8LookupString);
        auto* event = reinterpret_cast<XKeyPressedEvent*>(guest_buffer(reg(1), sizeof(XKeyPressedEvent)));
        const auto count = static_cast<int32_t>(reg(3));
        auto* buffer = count > 0 ? reinterpret_cast<char*>(guest_buffer(reg(2), count)) : nullptr;
        auto* symbol = reinterpret_cast<KeySym*>(guest_buffer(reg(4), sizeof(KeySym)));
        auto* status = reinterpret_cast<Status*>(guest_buffer(reg(5), sizeof(Status)));
        Status actualStatus;
        int result = 0;
        if (function && event && buffer && (!reg(4) || symbol) && (!reg(5) || status)) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            if (address_space_.x11_input_contexts.count(argument))
                result = function(reinterpret_cast<XIC>(argument), event, buffer, count, symbol,
                                  status ? status : &actualStatus);
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 66: {
        X11_SYMBOL(XkbKeycodeToKeysym);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1), reg(2), reg(3)) : NoSymbol);
        break;
    }
    case 67: {
        X11_SYMBOL(XkbGetState);
        auto* state = reinterpret_cast<XkbStateRec*>(guest_buffer(reg(2), sizeof(XkbStateRec)));
        jit_ptr->set_reg(0, function && display && state
            ? function(display, reg(1), state) : BadValue);
        break;
    }
    case 68: {
        static const auto load = cursor ? reinterpret_cast<decltype(&XcursorImageLoadCursor)>(
            dlsym(cursor, "XcursorImageLoadCursor")) : nullptr;
        const auto* source = guest_buffer(reg(1), sizeof(XcursorImage));
        Cursor result = None;
        if (load && display && source) {
            XcursorImage image;
            std::memcpy(&image, source, sizeof(image));
            if (image.width && image.height &&
                image.height <= SIZE_MAX / sizeof(XcursorPixel) / image.width) {
                const size_t bytes = size_t(image.width) * image.height * sizeof(XcursorPixel);
                image.pixels = reinterpret_cast<XcursorPixel*>(
                    guest_buffer(reinterpret_cast<uintptr_t>(image.pixels), bytes));
                if (image.pixels)
                    result = load(display, &image);
            }
        }
        jit_ptr->set_reg(0, result);
        break;
    }
    case 69: {
        X11_SYMBOL(XCreateFontCursor);
        jit_ptr->set_reg(0, function && display ? function(display, reg(1)) : None);
        break;
    }
    case 70: {
        X11_SYMBOL(XkbGetState);
        static const auto get_keyboard = library
            ? reinterpret_cast<decltype(&XkbGetKeyboard)>(dlsym(library, "XkbGetKeyboard")) : nullptr;
        static const auto free_keyboard = library
            ? reinterpret_cast<decltype(&XkbFreeKeyboard)>(dlsym(library, "XkbFreeKeyboard")) : nullptr;
        static const auto atom_name = library
            ? reinterpret_cast<decltype(&XGetAtomName)>(dlsym(library, "XGetAtomName")) : nullptr;
        static const auto release = library
            ? reinterpret_cast<decltype(&XFree)>(dlsym(library, "XFree")) : nullptr;
        static void* xkbfile = dlopen("libxkbfile.so.1", RTLD_NOW | RTLD_LOCAL);
        static const auto get_names = xkbfile
            ? reinterpret_cast<decltype(&XkbRF_GetNamesProp)>(dlsym(xkbfile, "XkbRF_GetNamesProp")) : nullptr;
        const auto size = reg(3);
        auto* short_name = size ? reinterpret_cast<char*>(guest_buffer(reg(1), size)) : nullptr;
        auto* full_name = size ? reinterpret_cast<char*>(guest_buffer(reg(2), size)) : nullptr;
        XkbStateRec state{};
        if (!display || !function || !release || !short_name || !full_name ||
            function(display, XkbUseCoreKbd, &state) != Success || state.group >= XkbNumKbdGroups)
            break;

        if (get_keyboard && free_keyboard && atom_name) {
            if (auto* keyboard = get_keyboard(display, XkbNamesMask, XkbUseCoreKbd)) {
                if (keyboard->names && keyboard->names->groups[state.group]) {
                    if (auto* name = atom_name(display, keyboard->names->groups[state.group])) {
                        std::snprintf(full_name, size, "%s", name);
                        release(name);
                    }
                }
                free_keyboard(keyboard, XkbAllComponentsMask, True);
            }
        }

        XkbRF_VarDefsRec rules{};
        if (get_names && get_names(display, nullptr, &rules) && rules.layout) {
            char* context = nullptr;
            char* name = strtok_r(rules.layout, ",", &context);
            for (unsigned group = 0; name && group < state.group; ++group)
                name = strtok_r(nullptr, ",", &context);
            if (name)
                std::snprintf(short_name, size, "%s", name);
        }
        release(rules.model);
        release(rules.layout);
        release(rules.variant);
        release(rules.options);
        break;
    }
#undef X11_SYMBOL
    default:
        jit_ptr->set_reg(0, 0);
        break;
    }
}

void Arm64JitCallbacks::handle_egl_call() {
    static void* library = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    uint64_t result = 0;
    const auto display = reinterpret_cast<EGLDisplay>(jit_ptr->reg(0));
    auto read_attributes = [&](uint64_t address, std::vector<EGLint>& list) {
        if (!address)
            return true;
        for (size_t index = 0; index < 256; ++index) {
            const auto* entry = guest_buffer(address + index * sizeof(EGLint), sizeof(EGLint));
            if (!entry)
                return false;
            EGLint value;
            std::memcpy(&value, entry, sizeof(value));
            list.push_back(value);
            if (index % 2 == 0 && value == EGL_NONE)
                return true;
        }
        return false;
    };
    switch (jit_ptr->reg(16)) {
    case 0: {
        static auto get_display = library
            ? reinterpret_cast<decltype(&eglGetDisplay)>(dlsym(library, "eglGetDisplay")) : nullptr;
        if (get_display)
            result = reinterpret_cast<uintptr_t>(get_display(
                reinterpret_cast<EGLNativeDisplayType>(jit_ptr->reg(0))));
        break;
    }
    case 1: {
        static auto initialize = library
            ? reinterpret_cast<decltype(&eglInitialize)>(dlsym(library, "eglInitialize")) : nullptr;
        if (initialize) {
            const auto major = jit_ptr->reg(1);
            const auto minor = jit_ptr->reg(2);
            auto* host_major = reinterpret_cast<EGLint*>(guest_buffer(major, sizeof(EGLint)));
            auto* host_minor = reinterpret_cast<EGLint*>(guest_buffer(minor, sizeof(EGLint)));
            if ((!major || host_major) && (!minor || host_minor))
                result = initialize(display, host_major, host_minor);
        }
        break;
    }
    case 2: {
        static auto choose_config = library
            ? reinterpret_cast<decltype(&eglChooseConfig)>(dlsym(library, "eglChooseConfig")) : nullptr;
        const auto attributes = jit_ptr->reg(1);
        const auto count = static_cast<EGLint>(jit_ptr->reg(3));
        auto* configs = count > 0 ? reinterpret_cast<EGLConfig*>(
            guest_buffer(jit_ptr->reg(2), static_cast<size_t>(count) * sizeof(EGLConfig))) : nullptr;
        auto* matched = reinterpret_cast<EGLint*>(guest_buffer(jit_ptr->reg(4), sizeof(EGLint)));
        std::vector<EGLint> list;
        if (choose_config && matched && count >= 0 && (!count || configs) &&
            read_attributes(attributes, list)) {
            result = choose_config(display, attributes ? list.data() : nullptr, configs, count, matched);
        }
        break;
    }
    case 3: {
        static auto bind_api = library
            ? reinterpret_cast<decltype(&eglBindAPI)>(dlsym(library, "eglBindAPI")) : nullptr;
        if (bind_api)
            result = bind_api(static_cast<EGLenum>(jit_ptr->reg(0)));
        break;
    }
    case 4: {
        static auto create = library ? reinterpret_cast<decltype(&eglCreateWindowSurface)>(
            dlsym(library, "eglCreateWindowSurface")) : nullptr;
        if (create && !jit_ptr->reg(3)) {
            result = reinterpret_cast<uintptr_t>(create(display,
                reinterpret_cast<EGLConfig>(jit_ptr->reg(1)), jit_ptr->reg(2), nullptr));
        }
        break;
    }
    case 5: {
        static auto destroy = library ? reinterpret_cast<decltype(&eglDestroySurface)>(
            dlsym(library, "eglDestroySurface")) : nullptr;
        if (destroy)
            result = destroy(display, reinterpret_cast<EGLSurface>(jit_ptr->reg(1)));
        break;
    }
    case 6: {
        static auto create = library ? reinterpret_cast<decltype(&eglCreateContext)>(
            dlsym(library, "eglCreateContext")) : nullptr;
        const auto attributes = jit_ptr->reg(3);
        std::vector<EGLint> list;
        if (create && read_attributes(attributes, list)) {
            result = reinterpret_cast<uintptr_t>(create(display,
                reinterpret_cast<EGLConfig>(jit_ptr->reg(1)),
                reinterpret_cast<EGLContext>(jit_ptr->reg(2)),
                attributes ? list.data() : nullptr));
        }
        break;
    }
    case 7: {
        static auto destroy = library ? reinterpret_cast<decltype(&eglDestroyContext)>(
            dlsym(library, "eglDestroyContext")) : nullptr;
        if (destroy)
            result = destroy(display, reinterpret_cast<EGLContext>(jit_ptr->reg(1)));
        break;
    }
    case 8: {
        static auto make_current = library ? reinterpret_cast<decltype(&eglMakeCurrent)>(
            dlsym(library, "eglMakeCurrent")) : nullptr;
        if (make_current) {
            result = make_current(display, reinterpret_cast<EGLSurface>(jit_ptr->reg(1)),
                reinterpret_cast<EGLSurface>(jit_ptr->reg(2)),
                reinterpret_cast<EGLContext>(jit_ptr->reg(3)));
        }
        break;
    }
    case 9: {
        static auto swap = library ? reinterpret_cast<decltype(&eglSwapBuffers)>(
            dlsym(library, "eglSwapBuffers")) : nullptr;
        if (swap)
            result = swap(display, reinterpret_cast<EGLSurface>(jit_ptr->reg(1)));
        break;
    }
    case 10: {
        static auto interval = library ? reinterpret_cast<decltype(&eglSwapInterval)>(
            dlsym(library, "eglSwapInterval")) : nullptr;
        if (interval)
            result = interval(display, static_cast<EGLint>(jit_ptr->reg(1)));
        break;
    }
    case 11: {
        static auto get_error = library ? reinterpret_cast<decltype(&eglGetError)>(
            dlsym(library, "eglGetError")) : nullptr;
        if (get_error)
            result = get_error();
        break;
    }
    }
    jit_ptr->set_reg(0, result);
}

template<class T>
T* Arm64JitCallbacks::font_output(unsigned reg) const {
    return reinterpret_cast<T*>(guest_buffer(jit_ptr->reg(reg), sizeof(T)));
}

void Arm64JitCallbacks::map_font_string(const char* string) {
    if (string)
        add_mapping(reinterpret_cast<uintptr_t>(string), std::strlen(string) + 1,
                    reinterpret_cast<uint8_t*>(const_cast<char*>(string)));
}

void Arm64JitCallbacks::map_font_face(FT_Face face) {
    add_mapping(reinterpret_cast<uintptr_t>(face), sizeof(*face), reinterpret_cast<uint8_t*>(face));
    if (face->glyph)
        add_mapping(reinterpret_cast<uintptr_t>(face->glyph), sizeof(*face->glyph),
                    reinterpret_cast<uint8_t*>(face->glyph));
    map_font_string(face->family_name);
    map_font_string(face->style_name);
    if (face->num_charmaps > 0) {
        add_mapping(reinterpret_cast<uintptr_t>(face->charmaps),
                    face->num_charmaps * sizeof(FT_CharMap), reinterpret_cast<uint8_t*>(face->charmaps));
        for (int index = 0; index < face->num_charmaps; ++index) {
            const auto item = face->charmaps[index];
            add_mapping(reinterpret_cast<uintptr_t>(item), sizeof(*item), reinterpret_cast<uint8_t*>(item));
        }
    }
}

void Arm64JitCallbacks::forget_font_bitmap(FT_GlyphSlot slot) {
    std::pair<uint64_t, size_t> bitmap;
    {
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        const auto entry = address_space_.font_bitmaps.find(slot);
        if (entry == address_space_.font_bitmaps.end())
            return;
        bitmap = entry->second;
        address_space_.font_bitmaps.erase(entry);
    }
    remove_mapping(bitmap.first, bitmap.second);
}

void Arm64JitCallbacks::forget_font_pattern_strings(FcPattern* pattern) {
    std::vector<std::unique_ptr<std::string>> strings;
    {
        std::lock_guard<std::mutex> lock(address_space_.mutex);
        const auto entry = address_space_.font_pattern_strings.find(pattern);
        if (entry == address_space_.font_pattern_strings.end())
            return;
        strings = std::move(entry->second);
        address_space_.font_pattern_strings.erase(entry);
    }
    for (const auto& value : strings)
        remove_mapping(reinterpret_cast<uintptr_t>(value->data()), value->size() + 1);
}

void Arm64JitCallbacks::handle_font_call() {
    static void* fontconfig = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL);
    static void* freetype = dlopen("libfreetype.so.6", RTLD_NOW | RTLD_LOCAL);
    const auto reg = [&](unsigned index) { return jit_ptr->reg(index); };
    const auto string = [&](unsigned index) { return reinterpret_cast<const char*>(host_pointer(reg(index))); };
    const auto chars = [&](unsigned index) { return reinterpret_cast<const FcChar8*>(string(index)); };
    const auto operation = reg(16);
    auto* config = reinterpret_cast<FcConfig*>(reg(0));
    auto* pattern = reinterpret_cast<FcPattern*>(reg(0));
    uint64_t result = 0;
#define FONT_SYMBOL(lib, symbol) \
    static const auto function = lib ? reinterpret_cast<decltype(&symbol)>(dlsym(lib, #symbol)) : nullptr
    switch (operation) {
    case 0: {
        FONT_SYMBOL(fontconfig, FcInitLoadConfigAndFonts);
        if (function)
            result = reinterpret_cast<uintptr_t>(function());
        break;
    }
    case 1: {
        FONT_SYMBOL(fontconfig, FcNameParse);
        if (function && chars(0))
            result = reinterpret_cast<uintptr_t>(function(chars(0)));
        break;
    }
    case 2: {
        FONT_SYMBOL(fontconfig, FcConfigSubstitute);
        if (function && reg(1))
            result = function(config, reinterpret_cast<FcPattern*>(reg(1)), static_cast<FcMatchKind>(reg(2)));
        break;
    }
    case 3: {
        FONT_SYMBOL(fontconfig, FcDefaultSubstitute);
        if (function && pattern)
            function(pattern);
        break;
    }
    case 4: {
        FONT_SYMBOL(fontconfig, FcFontMatch);
        auto* match = font_output<FcResult>(2);
        if (function && reg(1) && match)
            result = reinterpret_cast<uintptr_t>(function(config, reinterpret_cast<FcPattern*>(reg(1)), match));
        break;
    }
    case 5: {
        FONT_SYMBOL(fontconfig, FcPatternDestroy);
        if (function && pattern) {
            forget_font_pattern_strings(pattern);
            function(pattern);
        }
        break;
    }
    case 6: {
        FONT_SYMBOL(fontconfig, FcPatternGetString);
        auto* output = font_output<FcChar8*>(3);
        result = FcResultNoMatch;
        if (function && pattern && string(1) && output) {
            FcChar8* value = nullptr;
            result = function(pattern, string(1), reg(2), &value);
            if (result == FcResultMatch) {
                auto copy = std::make_unique<std::string>(reinterpret_cast<const char*>(value));
                if (std::strcmp(string(1), FC_FILE) == 0 && !copy->empty() && copy->front() == '/')
                    copy->insert(0, "/Volumes/SystemRoot");
                *output = reinterpret_cast<FcChar8*>(copy->data());
                map_font_string(copy->data());
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.font_pattern_strings[pattern].push_back(std::move(copy));
            }
        }
        break;
    }
    case 7: {
        FONT_SYMBOL(fontconfig, FcPatternGetInteger);
        auto* output = font_output<int>(3);
        result = function && pattern && string(1) && output
            ? function(pattern, string(1), reg(2), output) : FcResultNoMatch;
        break;
    }
    case 8: {
        FONT_SYMBOL(fontconfig, FcPatternCreate);
        if (function)
            result = reinterpret_cast<uintptr_t>(function());
        break;
    }
    case 9: {
        FONT_SYMBOL(fontconfig, FcPatternAddString);
        if (function && pattern && string(1) && chars(2))
            result = function(pattern, string(1), chars(2));
        break;
    }
    case 10: {
        FONT_SYMBOL(fontconfig, FcPatternAddInteger);
        if (function && pattern && string(1))
            result = function(pattern, string(1), reg(2));
        break;
    }
    case 11:
    case 12: {
        using AddFont = decltype(&FcConfigAppFontAddDir);
        static const auto directory = fontconfig ? reinterpret_cast<AddFont>(dlsym(fontconfig, "FcConfigAppFontAddDir")) : nullptr;
        static const auto file = fontconfig ? reinterpret_cast<AddFont>(dlsym(fontconfig, "FcConfigAppFontAddFile")) : nullptr;
        const auto function = operation == 11 ? directory : file;
        if (function && chars(1)) {
            const auto path = guest_path(reg(1));
            if (path)
                result = function(config, reinterpret_cast<const FcChar8*>(path->c_str()));
        }
        break;
    }
    case 13: {
        FONT_SYMBOL(freetype, FT_Init_FreeType);
        auto* output = font_output<FT_Library>(0);
        result = function && output ? function(output) : 6;
        break;
    }
    case 14: {
        FONT_SYMBOL(freetype, FT_New_Face);
        const auto path = guest_path(reg(1));
        auto* output = font_output<FT_Face>(3);
        result = function && path && output
            ? function(reinterpret_cast<FT_Library>(reg(0)), path->c_str(), reg(2), output) : 6;
        if (result == 0)
            map_font_face(*output);
        break;
    }
    case 15: {
        FONT_SYMBOL(freetype, FT_Select_Charmap);
        auto* face = reinterpret_cast<FT_Face>(reg(0));
        result = function && face ? function(face, static_cast<FT_Encoding>(reg(1))) : 6;
        break;
    }
    case 16: {
        FONT_SYMBOL(freetype, FT_Done_Face);
        auto* face = reinterpret_cast<FT_Face>(reg(0));
        if (!function || !face) {
            result = 6;
            break;
        }
        if (face->glyph) {
            forget_font_bitmap(face->glyph);
            remove_mapping(reinterpret_cast<uintptr_t>(face->glyph), sizeof(*face->glyph));
        }
        for (int index = 0; index < face->num_charmaps; ++index)
            remove_mapping(reinterpret_cast<uintptr_t>(face->charmaps[index]), sizeof(FT_CharMapRec));
        remove_mapping(reinterpret_cast<uintptr_t>(face->charmaps), face->num_charmaps * sizeof(FT_CharMap));
        if (face->family_name)
            remove_mapping(reinterpret_cast<uintptr_t>(face->family_name), std::strlen(face->family_name) + 1);
        if (face->style_name)
            remove_mapping(reinterpret_cast<uintptr_t>(face->style_name), std::strlen(face->style_name) + 1);
        remove_mapping(reg(0), sizeof(*face));
        result = function(face);
        break;
    }
    case 17: {
        FONT_SYMBOL(freetype, FT_Set_Char_Size);
        result = function && reg(0) ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2), reg(3), reg(4)) : 6;
        break;
    }
    case 18: {
        FONT_SYMBOL(freetype, FT_Load_Glyph);
        auto* face = reinterpret_cast<FT_Face>(reg(0));
        result = 6;
        if (function && face) {
            forget_font_bitmap(face->glyph);
            result = function(face, reg(1), reg(2));
        }
        break;
    }
    case 19: {
        FONT_SYMBOL(freetype, FT_Get_Char_Index);
        if (function && reg(0))
            result = function(reinterpret_cast<FT_Face>(reg(0)), reg(1));
        break;
    }
    case 20: {
        FONT_SYMBOL(freetype, FT_Get_Name_Index);
        if (function && reg(0) && string(1))
            result = function(reinterpret_cast<FT_Face>(reg(0)), string(1));
        break;
    }
    case 21: {
        FONT_SYMBOL(freetype, FT_Get_Glyph_Name);
        auto* output = guest_buffer(reg(2), reg(3));
        result = function && reg(0) && output
            ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), output, reg(3)) : 6;
        break;
    }
    case 22: {
        FONT_SYMBOL(freetype, FT_Render_Glyph);
        auto* slot = reinterpret_cast<FT_GlyphSlot>(reg(0));
        result = 6;
        if (function && slot) {
            forget_font_bitmap(slot);
            result = function(slot, static_cast<FT_Render_Mode>(reg(1)));
            const auto& bitmap = slot->bitmap;
            if (result == 0 && bitmap.buffer && bitmap.rows && bitmap.pitch) {
                const int64_t pitch = bitmap.pitch;
                auto* base = pitch < 0 ? bitmap.buffer + pitch * (bitmap.rows - 1) : bitmap.buffer;
                const size_t bytes = (pitch < 0 ? -pitch : pitch) * bitmap.rows;
                add_mapping(reinterpret_cast<uintptr_t>(base), bytes, base);
                std::lock_guard<std::mutex> lock(address_space_.mutex);
                address_space_.font_bitmaps[slot] = {reinterpret_cast<uintptr_t>(base), bytes};
            }
        }
        break;
    }
    case 23: {
        FONT_SYMBOL(freetype, FT_Load_Sfnt_Table);
        auto* length = font_output<FT_ULong>(4);
        auto* output = length ? guest_buffer(reg(3), *length) : nullptr;
        result = function && reg(0) && length && (!reg(3) || output)
            ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2), output, length) : 6;
        break;
    }
    case 24: {
        FONT_SYMBOL(freetype, FT_New_Memory_Face);
        auto* output = font_output<FT_Face>(4);
        const auto* data = guest_buffer(reg(1), reg(2));
        result = function && reg(0) && data && output
            ? function(reinterpret_cast<FT_Library>(reg(0)), data, reg(2), reg(3), output) : 6;
        if (result == 0)
            map_font_face(*output);
        break;
    }
    case 25: {
        FONT_SYMBOL(freetype, FT_Set_Pixel_Sizes);
        result = function && reg(0) ? function(reinterpret_cast<FT_Face>(reg(0)), reg(1), reg(2)) : 6;
        break;
    }
    case 26: {
        static const auto create = fontconfig ? reinterpret_cast<decltype(&FcObjectSetCreate)>(
            dlsym(fontconfig, "FcObjectSetCreate")) : nullptr;
        static const auto add = fontconfig ? reinterpret_cast<decltype(&FcObjectSetAdd)>(
            dlsym(fontconfig, "FcObjectSetAdd")) : nullptr;
        static const auto destroy = fontconfig ? reinterpret_cast<decltype(&FcObjectSetDestroy)>(
            dlsym(fontconfig, "FcObjectSetDestroy")) : nullptr;
        if (!create || !add || !destroy)
            break;
        auto* object_set = create();
        if (!object_set)
            break;
        uint64_t argument = reg(0);
        uint64_t next = jit_ptr->sp();
        // Darwin ARM64 passes the unnamed arguments starting at SP.
        for (unsigned index = 0; index < 256; ++index) {
            if (!argument) {
                result = reinterpret_cast<uintptr_t>(object_set);
                break;
            }
            const auto* property = reinterpret_cast<const char*>(host_pointer(argument));
            const auto* slot = guest_buffer(next, sizeof(argument));
            if (!property || !slot || !add(object_set, property))
                break;
            std::memcpy(&argument, slot, sizeof(argument));
            next += sizeof(argument);
        }
        if (!result)
            destroy(object_set);
        break;
    }
    case 27: {
        FONT_SYMBOL(fontconfig, FcObjectSetDestroy);
        if (function && reg(0))
            function(reinterpret_cast<FcObjectSet*>(reg(0)));
        break;
    }
    case 28: {
        FONT_SYMBOL(fontconfig, FcFontList);
        if (function && reg(1) && reg(2)) {
            auto* set = function(config, reinterpret_cast<FcPattern*>(reg(1)),
                                 reinterpret_cast<FcObjectSet*>(reg(2)));
            if (set) {
                result = reinterpret_cast<uintptr_t>(set);
                add_mapping(result, sizeof(*set), reinterpret_cast<uint8_t*>(set));
                if (set->nfont > 0) {
                    add_mapping(reinterpret_cast<uintptr_t>(set->fonts), set->nfont * sizeof(FcPattern*),
                                reinterpret_cast<uint8_t*>(set->fonts));
                }
            }
        }
        break;
    }
    case 29: {
        FONT_SYMBOL(fontconfig, FcFontSetDestroy);
        auto* set = reinterpret_cast<FcFontSet*>(reg(0));
        if (function && set) {
            for (int index = 0; index < set->nfont; ++index)
                forget_font_pattern_strings(set->fonts[index]);
            if (set->nfont > 0)
                remove_mapping(reinterpret_cast<uintptr_t>(set->fonts), set->nfont * sizeof(FcPattern*));
            remove_mapping(reg(0), sizeof(*set));
            function(set);
        }
        break;
    }
    case 30: {
        FONT_SYMBOL(fontconfig, FcNameUnparse);
        if (function && pattern) {
            auto* name = function(pattern);
            map_font_string(reinterpret_cast<const char*>(name));
            result = reinterpret_cast<uintptr_t>(name);
        }
        break;
    }
    case 31: {
        FONT_SYMBOL(fontconfig, FcStrFree);
        auto* value = reinterpret_cast<FcChar8*>(reg(0));
        if (function && value) {
            remove_mapping(reg(0), std::strlen(reinterpret_cast<const char*>(value)) + 1);
            function(value);
        }
        break;
    }
    case 32: {
        FONT_SYMBOL(freetype, FT_Get_First_Char);
        auto* glyph = font_output<FT_UInt>(1);
        if (function && reg(0) && glyph)
            result = function(reinterpret_cast<FT_Face>(reg(0)), glyph);
        break;
    }
    case 33: {
        FONT_SYMBOL(freetype, FT_Get_Next_Char);
        auto* glyph = font_output<FT_UInt>(2);
        if (function && reg(0) && glyph)
            result = function(reinterpret_cast<FT_Face>(reg(0)), reg(1), glyph);
        break;
    }
    }
#undef FONT_SYMBOL
    jit_ptr->set_reg(0, result);
}

bool Arm64JitCallbacks::decode_tiff() {
    static void* library = dlopen("libtiff.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!library)
        return false;
    static const auto open = reinterpret_cast<decltype(&TIFFClientOpen)>(dlsym(library, "TIFFClientOpen"));
    static const auto close = reinterpret_cast<decltype(&TIFFClose)>(dlsym(library, "TIFFClose"));
    static const auto set_directory = reinterpret_cast<decltype(&TIFFSetDirectory)>(dlsym(library, "TIFFSetDirectory"));
    static const auto get_field = reinterpret_cast<decltype(&TIFFGetField)>(dlsym(library, "TIFFGetField"));
    static const auto read_image = reinterpret_cast<decltype(&TIFFReadRGBAImageOriented)>(
        dlsym(library, "TIFFReadRGBAImageOriented"));
    if (!open || !close || !set_directory || !get_field || !read_image)
        return false;

    const auto length = jit_ptr->reg(1);
    const auto width = static_cast<uint32_t>(jit_ptr->reg(4));
    const auto height = static_cast<uint32_t>(jit_ptr->reg(5));
    const size_t pixels = static_cast<uint64_t>(width) * height;
    if (!pixels || pixels > std::numeric_limits<size_t>::max() / sizeof(uint32_t))
        return false;
    const auto* input = guest_buffer(jit_ptr->reg(0), length);
    auto* output = reinterpret_cast<uint32_t*>(guest_buffer(jit_ptr->reg(3), pixels * sizeof(uint32_t)));
    if (!input || !output)
        return false;

    struct Memory {
        const uint8_t* bytes;
        uint64_t length;
        uint64_t offset;
    } memory{input, length, 0};
    const auto read = [](thandle_t handle, void* buffer, tmsize_t count) -> tmsize_t {
        auto& data = *static_cast<Memory*>(handle);
        if (count < 0)
            return -1;
        const auto available = std::min<uint64_t>(count, data.length - data.offset);
        std::memcpy(buffer, data.bytes + data.offset, available);
        data.offset += available;
        return available;
    };
    const auto seek = [](thandle_t handle, toff_t offset, int whence) -> toff_t {
        auto& data = *static_cast<Memory*>(handle);
        const auto delta = static_cast<int64_t>(offset);
        const auto base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? data.offset : data.length;
        if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END)
            return static_cast<toff_t>(-1);
        const auto position = static_cast<__int128_t>(base) + delta;
        if (position < 0 || position > data.length)
            return static_cast<toff_t>(-1);
        data.offset = static_cast<uint64_t>(position);
        return data.offset;
    };
    TIFF* image = open("Onyx2D", "r", &memory, read,
                       [](thandle_t, void*, tmsize_t) -> tmsize_t { return -1; },
                       seek, [](thandle_t) -> int { return 0; },
                       [](thandle_t handle) -> toff_t { return static_cast<Memory*>(handle)->length; },
                       [](thandle_t, void**, toff_t*) -> int { return 0; },
                       [](thandle_t, void*, toff_t) {});
    if (!image)
        return false;
    uint32_t actual_width = 0;
    uint32_t actual_height = 0;
    const bool decoded = set_directory(image, jit_ptr->reg(2)) &&
        get_field(image, TIFFTAG_IMAGEWIDTH, &actual_width) &&
        get_field(image, TIFFTAG_IMAGELENGTH, &actual_height) &&
        width == actual_width && height == actual_height &&
        read_image(image, width, height, output, ORIENTATION_TOPLEFT, 1);
    close(image);
    return decoded;
}

std::optional<std::string> Arm64JitCallbacks::gl_guest_string(uint64_t address) const {
    std::string result;
    constexpr size_t max_string_bytes = 1024 * 1024;
    while (result.size() < max_string_bytes && address) {
        const auto* character = host_pointer(address++);
        if (!character)
            break;
        if (!*character)
            return result;
        result.push_back(static_cast<char>(*character));
    }
    return std::nullopt;
}

void Arm64JitCallbacks::handle_gl_call() {
    static void* library = dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
    const auto reg = [&](unsigned index) { return jit_ptr->reg(index); };
#define GL_SYMBOL(symbol) \
    static const auto function = library ? reinterpret_cast<decltype(&symbol)>(dlsym(library, #symbol)) : nullptr
#define GL_VOID(operation, symbol, arguments) \
    case operation: { \
        GL_SYMBOL(symbol); \
        if (function) \
            function arguments; \
        break; \
    }
    const auto buffer_binding = [&](GLenum parameter) {
        GL_SYMBOL(glGetIntegerv);
        GLint binding = 0;
        if (function)
            function(parameter, &binding);
        return binding;
    };
    const auto object_names = [&](auto function) {
        const auto count = static_cast<GLsizei>(reg(0));
        auto* names = count > 0 ? reinterpret_cast<GLuint*>(guest_buffer(
            reg(1), static_cast<size_t>(count) * sizeof(GLuint))) : nullptr;
        if (function && (names || count == 0))
            function(count, names);
    };
    switch (reg(16)) {
    GL_VOID(0, glAlphaFunc, (reg(0), read_float_register<float>(0)))
    GL_VOID(1, glBindTexture, (reg(0), reg(1)))
    GL_VOID(2, glBlendFunc, (reg(0), reg(1)))
    GL_VOID(3, glClear, (reg(0)))
    GL_VOID(4, glClearColor, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
    GL_VOID(5, glColor4f, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
    GL_VOID(6, glCopyTexImage2D, (reg(0), reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7)))
    GL_VOID(7, glDepthFunc, (reg(0)))
    GL_VOID(8, glDisable, (reg(0)))
    GL_VOID(9, glDrawArrays, (reg(0), reg(1), reg(2)))
    GL_VOID(10, glDrawBuffer, (reg(0)))
    GL_VOID(11, glEnable, (reg(0)))
    GL_VOID(12, glEnableClientState, (reg(0)))
    GL_VOID(13, glFlush, ())
    GL_VOID(14, glLoadIdentity, ())
    GL_VOID(15, glMatrixMode, (reg(0)))
    GL_VOID(16, glOrtho, (read_float_register<double>(0), read_float_register<double>(1), read_float_register<double>(2), read_float_register<double>(3), read_float_register<double>(4), read_float_register<double>(5)))
    GL_VOID(17, glPixelStorei, (reg(0), reg(1)))
    GL_VOID(18, glPopMatrix, ())
    GL_VOID(19, glPushMatrix, ())
    GL_VOID(20, glReadBuffer, (reg(0)))
    GL_VOID(21, glRotatef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
    GL_VOID(22, glScalef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
    GL_VOID(23, glShadeModel, (reg(0)))
    GL_VOID(24, glTexEnvf, (reg(0), reg(1), read_float_register<float>(0)))
    GL_VOID(25, glTexParameteri, (reg(0), reg(1), reg(2)))
    GL_VOID(26, glTranslatef, (read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
    GL_VOID(27, glViewport, (reg(0), reg(1), reg(2), reg(3)))
    case 28:
    case 29: {
        const auto count = static_cast<GLsizei>(reg(0));
        auto* names = count > 0 ? reinterpret_cast<GLuint*>(guest_buffer(reg(1), count * sizeof(GLuint))) : nullptr;
        if (!names)
            break;
        if (reg(16) == 28) {
            GL_SYMBOL(glGenTextures);
            if (function)
                function(count, names);
        } else {
            GL_SYMBOL(glDeleteTextures);
            if (function)
                function(count, names);
        }
        break;
    }
    case 30: {
        GL_SYMBOL(glIsTexture);
        jit_ptr->set_reg(0, function ? function(reg(0)) : GL_FALSE);
        break;
    }
    case 31: {
        GL_SYMBOL(glGetError);
        jit_ptr->set_reg(0, function ? function() : GL_INVALID_OPERATION);
        break;
    }
    case 32:
    case 33: {
        auto* pointer = host_pointer(reg(3));
        if (reg(3) && !pointer)
            break;
        if (reg(16) == 32) {
            GL_SYMBOL(glVertexPointer);
            if (function)
                function(reg(0), reg(1), reg(2), pointer);
        } else {
            GL_SYMBOL(glTexCoordPointer);
            if (function)
                function(reg(0), reg(1), reg(2), pointer);
        }
        break;
    }
    case 34: {
        GL_SYMBOL(glTexImage2D);
        const auto width = static_cast<GLsizei>(reg(3));
        const auto height = static_cast<GLsizei>(reg(4));
        const auto format = static_cast<GLenum>(reg(6));
        const auto type = static_cast<GLenum>(reg(7));
        uint64_t pixels = 0;
        const auto* source = guest_buffer(jit_ptr->sp(), sizeof(pixels));
        if (!function || !source || width < 0 || height < 0)
            break;
        std::memcpy(&pixels, source, sizeof(pixels));
        const uint64_t bytes = static_cast<uint64_t>(width) * height * 4;
        const bool rgba32 = (format == GL_BGRA || format == GL_RGBA) &&
            (type == GL_UNSIGNED_INT_8_8_8_8_REV || type == GL_UNSIGNED_BYTE);
        const auto* data = rgba32 ? guest_buffer(pixels, bytes) : nullptr;
        if (!pixels || data)
            function(reg(0), reg(1), reg(2), width, height, reg(5), format, type, data);
        break;
    }
    GL_VOID(35, glDepthMask, (reg(0)))
    case 36: {
        GL_SYMBOL(glDrawElements);
        const auto count = static_cast<GLsizei>(reg(1));
        const auto type = static_cast<GLenum>(reg(2));
        if (function && buffer_binding(GL_ELEMENT_ARRAY_BUFFER_BINDING)) {
            function(reg(0), count, type, reinterpret_cast<const void*>(reg(3)));
            break;
        }
        const unsigned stride = type == GL_UNSIGNED_BYTE ? 1 :
            type == GL_UNSIGNED_SHORT ? 2 : type == GL_UNSIGNED_INT ? 4 : 0;
        const auto* indices = count > 0 && stride ? guest_buffer(reg(3),
            static_cast<uint64_t>(count) * stride) : nullptr;
        if (function && (indices || count == 0))
            function(reg(0), count, type, indices);
        break;
    }
    GL_VOID(37, glFinish, ())
    case 38: {
        GL_SYMBOL(glGetIntegerv);
        const auto parameter = static_cast<GLenum>(reg(0));
        switch (parameter) {
        case GL_MAX_TEXTURE_SIZE:
        case GL_MAX_RECTANGLE_TEXTURE_SIZE:
        case GL_MAX_TEXTURE_UNITS:
        case GL_MAX_TEXTURE_IMAGE_UNITS:
        case GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS:
        case GL_MAX_VERTEX_ATTRIBS:
        case GL_UNPACK_ALIGNMENT:
        case GL_UNPACK_ROW_LENGTH:
        case GL_ACTIVE_TEXTURE:
        case GL_DRAW_BUFFER:
        case GL_READ_BUFFER: {
            GLint value = 0;
            auto* output = guest_buffer(reg(1), sizeof(value));
            if (function && output) {
                function(parameter, &value);
                std::memcpy(output, &value, sizeof(value));
            }
            break;
        }
        }
        break;
    }
    case 39: {
        GL_SYMBOL(glGetString);
        const auto* string = function ? function(reg(0)) : nullptr;
        uint64_t address = 0;
        if (string) {
            std::lock_guard<std::mutex> lock(address_space_.mutex);
            const auto [entry, inserted] = address_space_.gl_strings.emplace(
                reinterpret_cast<const char*>(string));
            address = reinterpret_cast<uint64_t>(entry->c_str());
            if (inserted)
                address_space_.mappings.push_back({address, address + entry->size() + 1});
        }
        jit_ptr->set_reg(0, address);
        break;
    }
    case 40: {
        GL_SYMBOL(glGetTexLevelParameteriv);
        GLint value = 0;
        auto* output = guest_buffer(reg(3), sizeof(value));
        if (function && output) {
            function(reg(0), reg(1), reg(2), &value);
            std::memcpy(output, &value, sizeof(value));
        }
        break;
    }
    GL_VOID(41, glTexParameterf, (reg(0), reg(1), read_float_register<float>(0)))
    case 42: {
        GL_SYMBOL(glTexSubImage2D);
        static const auto query = library
            ? reinterpret_cast<decltype(&glGetIntegerv)>(dlsym(library, "glGetIntegerv")) : nullptr;
        const auto width = static_cast<GLsizei>(reg(4));
        const auto height = static_cast<GLsizei>(reg(5));
        const auto format = static_cast<GLenum>(reg(6));
        const auto type = static_cast<GLenum>(reg(7));
        const auto* stack = guest_buffer(jit_ptr->sp(), sizeof(uint64_t));
        if (!function || !query || !stack || width <= 0 || height <= 0)
            break;
        uint64_t pixels;
        std::memcpy(&pixels, stack, sizeof(pixels));
        if (buffer_binding(GL_PIXEL_UNPACK_BUFFER_BINDING)) {
            function(reg(0), reg(1), reg(2), reg(3), width, height, format, type,
                reinterpret_cast<const void*>(pixels));
            break;
        }
        unsigned pixel_size;
        switch (format) {
        case GL_RED: case GL_LUMINANCE: case GL_ALPHA: pixel_size = 1; break;
        case GL_RG: case GL_LUMINANCE_ALPHA: pixel_size = 2; break;
        case GL_RGB: case GL_BGR: pixel_size = 3; break;
        case GL_RGBA: case GL_BGRA: pixel_size = 4; break;
        default: pixel_size = 0; break;
        }
        if (!pixel_size || (type != GL_UNSIGNED_BYTE &&
            !(type == GL_UNSIGNED_INT_8_8_8_8_REV && pixel_size == 4)))
            break;
        GLint row_length = 0, alignment = 4, skip_rows = 0, skip_pixels = 0;
        query(GL_UNPACK_ROW_LENGTH, &row_length);
        query(GL_UNPACK_ALIGNMENT, &alignment);
        query(GL_UNPACK_SKIP_ROWS, &skip_rows);
        query(GL_UNPACK_SKIP_PIXELS, &skip_pixels);
        if (row_length < 0 || (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8) ||
            skip_rows || skip_pixels)
            break;
        const uint64_t row_bytes = static_cast<uint64_t>(row_length ? row_length : width) * pixel_size;
        const uint64_t stride = (row_bytes + alignment - 1) & ~uint64_t(alignment - 1);
        const auto* data = guest_buffer(pixels, stride * (height - 1) +
            static_cast<uint64_t>(width) * pixel_size);
        if (data)
            function(reg(0), reg(1), reg(2), reg(3), width, height, format, type, data);
        break;
    }
    GL_VOID(43, glActiveTexture, (reg(0)))
    GL_VOID(44, glAttachShader, (reg(0), reg(1)))
    GL_VOID(45, glBindBuffer, (reg(0), reg(1)))
    GL_VOID(46, glCompileShader, (reg(0)))
    GL_VOID(47, glDeleteProgram, (reg(0)))
    GL_VOID(48, glDeleteShader, (reg(0)))
    GL_VOID(49, glEnableVertexAttribArray, (reg(0)))
    GL_VOID(50, glLinkProgram, (reg(0)))
    GL_VOID(51, glUseProgram, (reg(0)))
    GL_VOID(52, glUniform1f, (reg(0), read_float_register<float>(0)))
    GL_VOID(53, glUniform1i, (reg(0), reg(1)))
    GL_VOID(54, glUniform2f, (reg(0), read_float_register<float>(0), read_float_register<float>(1)))
    GL_VOID(55, glUniform3f, (reg(0), read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2)))
    GL_VOID(56, glUniform4f, (reg(0), read_float_register<float>(0), read_float_register<float>(1), read_float_register<float>(2), read_float_register<float>(3)))
    case 57: {
        GL_SYMBOL(glCreateShader);
        jit_ptr->set_reg(0, function ? function(reg(0)) : 0);
        break;
    }
    case 58: {
        GL_SYMBOL(glCreateProgram);
        jit_ptr->set_reg(0, function ? function() : 0);
        break;
    }
    case 59: {
        GL_SYMBOL(glGetAttribLocation);
        auto name = gl_guest_string(reg(1));
        const GLint result = function && name ? function(reg(0), name->c_str()) : -1;
        jit_ptr->set_reg(0, static_cast<uint32_t>(result));
        break;
    }
    case 60: {
        GL_SYMBOL(glGetUniformLocation);
        auto name = gl_guest_string(reg(1));
        const GLint result = function && name ? function(reg(0), name->c_str()) : -1;
        jit_ptr->set_reg(0, static_cast<uint32_t>(result));
        break;
    }
    case 61: {
        GL_SYMBOL(glGetProgramiv);
        GLint value = 0;
        auto* output = guest_buffer(reg(2), sizeof(value));
        if (function && output) {
            function(reg(0), reg(1), &value);
            std::memcpy(output, &value, sizeof(value));
        }
        break;
    }
    case 62: {
        GL_SYMBOL(glGetShaderiv);
        GLint value = 0;
        auto* output = guest_buffer(reg(2), sizeof(value));
        if (function && output) {
            function(reg(0), reg(1), &value);
            std::memcpy(output, &value, sizeof(value));
        }
        break;
    }
    case 63: {
        GL_SYMBOL(glGetFramebufferAttachmentParameteriv);
        GLint value = 0;
        auto* output = guest_buffer(reg(3), sizeof(value));
        if (function && output) {
            function(reg(0), reg(1), reg(2), &value);
            std::memcpy(output, &value, sizeof(value));
        }
        break;
    }
    case 64: {
        GL_SYMBOL(glGetProgramInfoLog);
        const auto size = static_cast<GLsizei>(reg(1));
        auto* length = reinterpret_cast<GLsizei*>(guest_buffer(reg(2), sizeof(GLsizei)));
        auto* log = size > 0 ? reinterpret_cast<GLchar*>(guest_buffer(reg(3), size)) : nullptr;
        if (function && (!reg(2) || length) && (log || size == 0))
            function(reg(0), size, length, log);
        break;
    }
    case 65: {
        GL_SYMBOL(glGetShaderInfoLog);
        const auto size = static_cast<GLsizei>(reg(1));
        auto* length = reinterpret_cast<GLsizei*>(guest_buffer(reg(2), sizeof(GLsizei)));
        auto* log = size > 0 ? reinterpret_cast<GLchar*>(guest_buffer(reg(3), size)) : nullptr;
        if (function && (!reg(2) || length) && (log || size == 0))
            function(reg(0), size, length, log);
        break;
    }
    case 66: {
        GL_SYMBOL(glGenBuffers);
        object_names(function);
        break;
    }
    case 67: {
        GL_SYMBOL(glDeleteBuffers);
        object_names(function);
        break;
    }
    case 68: {
        GL_SYMBOL(glBufferData);
        const auto size = static_cast<GLsizeiptr>(reg(1));
        const auto* data = size > 0 ? guest_buffer(reg(2), size) : nullptr;
        if (function && size >= 0 && (!reg(2) || data))
            function(reg(0), size, data, reg(3));
        break;
    }
    case 69: {
        GL_SYMBOL(glBufferSubData);
        const auto size = static_cast<GLsizeiptr>(reg(2));
        const auto* data = size > 0 ? guest_buffer(reg(3), size) : nullptr;
        if (function && size >= 0 && (size == 0 || data))
            function(reg(0), reg(1), size, data);
        break;
    }
    case 70: {
        GL_SYMBOL(glVertexAttribPointer);
        static const auto query = library
            ? reinterpret_cast<decltype(&glGetIntegerv)>(dlsym(library, "glGetIntegerv")) : nullptr;
        GLint buffer = 0;
        if (query)
            query(GL_ARRAY_BUFFER_BINDING, &buffer);
        const auto* pointer = buffer ? reinterpret_cast<const void*>(reg(5)) : host_pointer(reg(5));
        if (function && (pointer || !reg(5)))
            function(reg(0), reg(1), reg(2), reg(3), reg(4), pointer);
        break;
    }
    case 71: {
        GL_SYMBOL(glUniform4fv);
        const auto count = static_cast<GLsizei>(reg(1));
        const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
            reg(2), static_cast<size_t>(count) * 4 * sizeof(GLfloat))) : nullptr;
        if (function && (values || count == 0))
            function(reg(0), count, values);
        break;
    }
    case 72: {
        GL_SYMBOL(glUniformMatrix2fv);
        const auto count = static_cast<GLsizei>(reg(1));
        const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
            reg(3), static_cast<size_t>(count) * 4 * sizeof(GLfloat))) : nullptr;
        if (function && (values || count == 0))
            function(reg(0), count, reg(2), values);
        break;
    }
    case 73: {
        GL_SYMBOL(glUniformMatrix3fv);
        const auto count = static_cast<GLsizei>(reg(1));
        const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
            reg(3), static_cast<size_t>(count) * 9 * sizeof(GLfloat))) : nullptr;
        if (function && (values || count == 0))
            function(reg(0), count, reg(2), values);
        break;
    }
    case 74: {
        GL_SYMBOL(glUniformMatrix4fv);
        const auto count = static_cast<GLsizei>(reg(1));
        const auto* values = count > 0 ? reinterpret_cast<const GLfloat*>(guest_buffer(
            reg(3), static_cast<size_t>(count) * 16 * sizeof(GLfloat))) : nullptr;
        if (function && (values || count == 0))
            function(reg(0), count, reg(2), values);
        break;
    }
    case 75: {
        GL_SYMBOL(glShaderSource);
        const auto count = static_cast<GLsizei>(reg(1));
        if (!function || count <= 0 || count > 1024)
            break;
        const auto* guest_sources = guest_buffer(reg(2), count * sizeof(uint64_t));
        const auto* guest_lengths = guest_buffer(reg(3), count * sizeof(GLint));
        if (!guest_sources || (reg(3) && !guest_lengths))
            break;
        std::vector<std::string> storage;
        storage.reserve(count);
        std::vector<const GLchar*> strings;
        strings.reserve(count);
        std::vector<GLint> lengths;
        lengths.reserve(count);
        for (GLsizei i = 0; i < count; ++i) {
            uint64_t address;
            GLint length = -1;
            std::memcpy(&address, guest_sources + i * sizeof(address), sizeof(address));
            if (guest_lengths)
                std::memcpy(&length, guest_lengths + i * sizeof(length), sizeof(length));
            if (length > 0) {
                const auto* source = guest_buffer(address, length);
                if (!source)
                    break;
                storage.emplace_back(reinterpret_cast<const char*>(source), length);
            } else if (length == 0) {
                storage.emplace_back();
            } else {
                auto source = gl_guest_string(address);
                if (!source)
                    break;
                storage.push_back(std::move(*source));
            }
            strings.push_back(storage.back().c_str());
            lengths.push_back(length);
        }
        if (strings.size() == static_cast<size_t>(count))
            function(reg(0), count, strings.data(), lengths.data());
        break;
    }
    GL_VOID(76, glBindFramebuffer, (reg(0), reg(1)))
    GL_VOID(77, glBindRenderbuffer, (reg(0), reg(1)))
    GL_VOID(78, glBindVertexArray, (reg(0)))
    GL_VOID(79, glBlendEquation, (reg(0)))
    case 80: {
        GL_SYMBOL(glBlitFramebuffer);
        uint32_t stack[2];
        const auto* args = guest_buffer(jit_ptr->sp(), sizeof(stack));
        if (function && args) {
            std::memcpy(stack, args, sizeof(stack));
            function(reg(0), reg(1), reg(2), reg(3), reg(4), reg(5), reg(6), reg(7),
                     stack[0], stack[1]);
        }
        break;
    }
    GL_VOID(81, glClearStencil, (reg(0)))
    case 82: {
        GL_SYMBOL(glDeleteFramebuffers);
        object_names(function);
        break;
    }
    case 83: {
        GL_SYMBOL(glDeleteRenderbuffers);
        object_names(function);
        break;
    }
    GL_VOID(84, glDrawArraysInstanced, (reg(0), reg(1), reg(2), reg(3)))
    GL_VOID(85, glFramebufferRenderbuffer, (reg(0), reg(1), reg(2), reg(3)))
    case 86: {
        GL_SYMBOL(glGenFramebuffers);
        object_names(function);
        break;
    }
    case 87: {
        GL_SYMBOL(glGenRenderbuffers);
        object_names(function);
        break;
    }
    case 88: {
        GL_SYMBOL(glGenVertexArrays);
        object_names(function);
        break;
    }
    GL_VOID(89, glRenderbufferStorage, (reg(0), reg(1), reg(2), reg(3)))
    GL_VOID(90, glScissor, (reg(0), reg(1), reg(2), reg(3)))
    GL_VOID(91, glStencilFunc, (reg(0), reg(1), reg(2)))
    GL_VOID(92, glStencilOp, (reg(0), reg(1), reg(2)))
    GL_VOID(93, glTexBuffer, (reg(0), reg(1), reg(2)))
    GL_VOID(94, glTexStorage2D, (reg(0), reg(1), reg(2), reg(3), reg(4)))
    GL_VOID(95, glUniform1ui, (reg(0), reg(1)))
    case 96: {
        GL_SYMBOL(glDeleteVertexArrays);
        object_names(function);
        break;
    }
    GL_VOID(97, glFramebufferTexture2D, (reg(0), reg(1), reg(2), reg(3), reg(4)))
    case 98: {
        GL_SYMBOL(glCheckFramebufferStatus);
        jit_ptr->set_reg(0, function ? function(reg(0)) : 0);
        break;
    }
    GL_VOID(99, glDisableClientState, (reg(0)))
    case 100: {
        GL_SYMBOL(glIsEnabled);
        jit_ptr->set_reg(0, function ? function(reg(0)) : GL_FALSE);
        break;
    }
    case 101: {
        GL_SYMBOL(glGetFloatv);
        const auto parameter = static_cast<GLenum>(reg(0));
        if (parameter == GL_MODELVIEW_MATRIX) {
            auto* matrix = guest_buffer(reg(1), 16 * sizeof(GLfloat));
            if (function && matrix)
                function(parameter, reinterpret_cast<GLfloat*>(matrix));
        }
        break;
    }
    case 102: {
        GL_SYMBOL(glReadPixels);
        const auto width = static_cast<GLsizei>(reg(2));
        const auto height = static_cast<GLsizei>(reg(3));
        const auto format = static_cast<GLenum>(reg(4));
        const auto type = static_cast<GLenum>(reg(5));
        if (!function)
            break;
        if (buffer_binding(GL_PIXEL_PACK_BUFFER_BINDING)) {
            function(reg(0), reg(1), width, height, format, type,
                     reinterpret_cast<void*>(reg(6)));
            break;
        }
        const unsigned alignment = buffer_binding(GL_PACK_ALIGNMENT);
        if (width <= 0 || height <= 0 || type != GL_UNSIGNED_BYTE ||
            (format != GL_RGBA && format != GL_BGRA) ||
            (alignment != 1 && alignment != 2 && alignment != 4 && alignment != 8) ||
            buffer_binding(GL_PACK_ROW_LENGTH) || buffer_binding(GL_PACK_SKIP_ROWS) ||
            buffer_binding(GL_PACK_SKIP_PIXELS))
            break;
        const uint64_t row_bytes = static_cast<uint64_t>(width) * 4;
        const uint64_t stride = (row_bytes + alignment - 1) & ~uint64_t(alignment - 1);
        auto* pixels = guest_buffer(reg(6), stride * (height - 1) + row_bytes);
        if (pixels)
            function(reg(0), reg(1), width, height, format, type, pixels);
        break;
    }
    }
#undef GL_VOID
#undef GL_SYMBOL
}

#endif
