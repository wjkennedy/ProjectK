static Atom netstate, netfull, nethidden, netclose, netarea, change_state, netcheck, supported;
static Window checkwin;
static Atom netdesk, netcurrent, netcount;
static void workarea(void) {
    unsigned long area[16];
    for (int i = 0; i < 4; i++) {
        area[4 * i] = screens[0].x;
        area[4 * i + 1] = screens[0].y + worktop();
        area[4 * i + 2] = W;
        area[4 * i + 3] = bottom() - worktop();
    }
    prop(root, netarea, XA_CARDINAL, area, 16);
}
static void init_ewmh(void) {
    netstate = XInternAtom(d, "_NET_WM_STATE", False);
    netfull = XInternAtom(d, "_NET_WM_STATE_FULLSCREEN", False);
    nethidden = XInternAtom(d, "_NET_WM_STATE_HIDDEN", False);
    netclose = XInternAtom(d, "_NET_CLOSE_WINDOW", False);
    netarea = XInternAtom(d, "_NET_WORKAREA", False);
    netcheck = XInternAtom(d, "_NET_SUPPORTING_WM_CHECK", False);
    supported = XInternAtom(d, "_NET_SUPPORTED", False);
    change_state = XInternAtom(d, "WM_CHANGE_STATE", False);
    netcurrent = XInternAtom(d, "_NET_CURRENT_DESKTOP", False);
    netcount = XInternAtom(d, "_NET_NUMBER_OF_DESKTOPS", False);
    netdesk = XInternAtom(d, "_NET_WM_DESKTOP", False);
    unsigned long total = 4;
    prop(root, netcount, XA_CARDINAL, &total, 1);
    prop(root, netcurrent, XA_CARDINAL, &desk, 1);
    Atom props[] = {netdesk,   netcurrent, netcount, netcheck,  netlist,  netname,
                    netactive, netstate,   netfull,  nethidden, netclose, netarea};
    checkwin = XCreateSimpleWindow(d, root, -1, -1, 1, 1, 0, 0, 0);
    prop(root, supported, XA_ATOM, props, sizeof props / sizeof *props);
    prop(root, netcheck, XA_WINDOW, &checkwin, 1);
    prop(checkwin, netcheck, XA_WINDOW, &checkwin, 1);
    XChangeProperty(d, checkwin, netname, XInternAtom(d, "UTF8_STRING", False), 8, PropModeReplace,
                    (unsigned char *)"Project K", 9);
}
static void sync_state(Client *c) {
    unsigned long wm[] = {c->hidden ? IconicState : NormalState, None};
    prop(c->win, state, state, wm, 2);
    Atom states[2];
    int n = 0;
    if (c->full)
        states[n++] = netfull;
    if (c->hidden)
        states[n++] = nethidden;
    prop(c->win, netstate, XA_ATOM, states, n);
}
static Client *visible(void) {
    Client *best = NULL;
    for (Client *c = clients; c; c = c->next)
        if (c->desk == desk && !c->hidden && (!best || best->order < c->order))
            best = c;
    return best;
}
static void switch_to(unsigned long n) {
    desk = n;
    for (Client *c = clients; c; c = c->next) {
        if (c->desk == desk && !c->hidden)
            XMapWindow(d, c->frame);
        else
            XUnmapWindow(d, c->frame);
    }
    prop(root, netcurrent, XA_CARDINAL, &desk, 1);
}
static void workspace(unsigned long n, Client *move) {
    if (n >= 4)
        return;
    if (move) {
        move->desk = n;
        prop(move->win, netdesk, XA_CARDINAL, &n, 1);
    }
    switch_to(n);
    focus(move ? move : visible());
}
static int clamp(int value, int lo, int hi) { return value > hi ? hi : value < lo ? lo : value; }
static int edge(Client *c) { return c->full ? 0 : c->dialog ? 6 : c->floating ? 4 : 0; }
static int topedge(Client *c) { return c->floating && !c->full && !c->dialog ? 20 : edge(c); }
static int bottomedge(Client *c) { return edge(c); }
static void draw_closebox(Window box) {
    XSetWindowBackground(d, box, gray[15]);
    XClearWindow(d, box);
    XSetForeground(d, gc, gray[0]);
    XDrawRectangle(d, box, gc, 1, 1, 10, 10);
    XDrawLine(d, box, gc, 3, 3, 9, 9);
    XDrawLine(d, box, gc, 9, 3, 3, 9);
}
static void frame_art(Client *c) {
    if (c->full || (!c->floating && !c->dialog))
        return;
    int w = c->w + 2 * edge(c), h = c->h + bottomedge(c) + topedge(c);
    canvas = XCreatePixmap(d, root, w, h, DefaultDepth(d, DefaultScreen(d)));
    rect(0, 0, w, h, 0);
    rect(2, 2, w - 4, h - 4, 9);
    if (c->dialog) {
        for (int x = 7; x < w - 7; x += 8) {
            int n = ((x / 8) + squiggle_phase) & 1;
            rect(x, n ? 0 : 1, 4, 2, 0);
            rect(x, h - (n ? 2 : 3), 4, 2, 0);
        }
        for (int y = 7; y < h - 7; y += 8) {
            int n = ((y / 8) + squiggle_phase) & 1;
            rect(n ? 0 : 1, y, 2, 4, 0);
            rect(w - (n ? 2 : 3), y, 2, 4, 0);
        }
    }
    if (!c->dialog) {
        int bg = c == active ? 0 : 15;
        rect(2, 2, w - 4, 17, bg);
        label(6, 4, w - 55, c->title, 1, 15 - bg);
        rect(w - 49, 6, 10, 9, 15 - bg);
        rect(w - 47, 9, 6, 4, bg);
        rect(w - 33, 12, 9, 2, 15 - bg);
        for (int i = 0; i < 9; i++) {
            rect(w - 16 + i, 6 + i, 2, 1, 15 - bg);
            rect(w - 16 + i, 14 - i, 2, 1, 15 - bg);
        }
    }
    XSetWindowBackgroundPixmap(d, c->frame, canvas);
    XClearWindow(d, c->frame);
    XFreePixmap(d, canvas);
}
static void configure(Client *c) {
    int b = edge(c), t = topedge(c);
    XMoveResizeWindow(d, c->frame, c->x - b, c->y - t, c->w + 2 * b, c->h + bottomedge(c) + t);
    XMoveResizeWindow(d, c->win, b, t, c->w, c->h);
    if (c->closebox)
        XMoveWindow(d, c->closebox, b + c->w - 16, t + c->h - 15);
    frame_art(c);
    XEvent e = {0};
    e.xconfigure = (XConfigureEvent){.type = ConfigureNotify,
                                     .event = c->win,
                                     .window = c->win,
                                     .x = c->x,
                                     .y = c->y,
                                     .width = c->w,
                                     .height = c->h};
    XSendEvent(d, c->win, False, StructureNotifyMask, &e);
}
static void layout(Client *c, int w, int h) {
    int b = edge(c), t = topedge(c);
    if (c->monitor >= nscreens)
        c->monitor = 0;
    Monitor m = screens[c->monitor];
    int top = m.y + (c->monitor ? 0 : worktop()), end = m.y + (c->monitor ? m.h : bottom());
    if (c->full) {
        c->x = m.x;
        c->y = m.y;
        c->w = m.w;
        c->h = m.h;
    } else if (c->floating || c->dialog) {
        int maxw = m.w - 2 * b, maxh = end - top - b - t;
        c->w = clamp(w, c->dialog ? 1 : 96, maxw);
        c->h = clamp(h, c->dialog ? 1 : 40, maxh);
        if (!c->placed) {
            c->x = m.x + (m.w - c->w) / 2;
            c->y = top + t + (maxh - c->h) / 2;
            if (c->floating && !c->dialog) {
                // Cascade within the work area so identical windows expose separate title bars.
                int i = 0;
                for (Client *other = clients; other; other = other->next)
                    if (other != c && other->desk == desk && other->floating && !other->hidden)
                        i++;
                int dx = clamp((maxw - c->w) / 6, 0, 40), dy = clamp((maxh - c->h) / 6, 0, 32);
                int step = i % 5;
                if (step > 2)
                    step -= 5;
                c->x += step * dx;
                c->y += step * dy;
            }
            c->placed = 1;
        }
        c->x = clamp(c->x, m.x + b, m.x + m.w - b - c->w);
        c->y = clamp(c->y, top + t, end - b - c->h);
        c->fw = c->w;
        c->fh = c->h;
        c->fx = c->x;
        c->fy = c->y;
    } else {
        c->x = m.x;
        c->y = top;
        c->w = m.w;
        c->h = end - top;
    }
    configure(c);
}
static void present_from_bottom(Client *c) {
    if (reference || (!c->floating && !c->dialog) || c->full)
        return;
    int final_y = c->y - topedge(c);
    int start_y = bottom();
    for (int step = 1; step <= 6; step++) {
        int y = start_y + (final_y - start_y) * step / 6;
        XMoveWindow(d, c->frame, c->x - edge(c), y);
        XFlush(d);
        usleep(12000);
    }
}
static void relayout(Client *c) {
    c->x = c->fx;
    c->y = c->fy;
    layout(c, c->fw ? c->fw : W * 2 / 3, c->fh ? c->fh : (bottom() - worktop()) * 2 / 3);
}
static void toggle_float(Client *c) {
    if (!c || c->dialog)
        return;
    c->full = 0;
    c->floating = !c->floating;
    sync_state(c);
    relayout(c);
    repaint();
}
static void fullscreen(Client *c, int on) {
    if (!c)
        return;
    c->full = on;
    sync_state(c);
    relayout(c);
    focus(c);
}
static void minimize(Client *c) {
    if (!c || c->hidden)
        return;
    c->hidden = 1;
    XUnmapWindow(d, c->frame);
    sync_state(c);
    if (active == c)
        focus(visible());
    else
        repaint();
}
static void apply_settings(void) {
    save_settings();
    set_pointer();
    for (Client *c = clients; c; c = c->next)
        relayout(c);
    repaint();
    workarea();
}
static Window dragging;
enum { LEFT_EDGE = 1, RIGHT_EDGE = 2, TOP_EDGE = 4, BOTTOM_EDGE = 8 };
static int resizing, sx, sy, ox, oy, ow, oh;
static Client *frame_client(Window w) {
    for (Client *c = clients; c; c = c->next)
        if (c->frame == w)
            return c;
    return NULL;
}
static Client *closebox_client(Window w) {
    for (Client *c = clients; c; c = c->next)
        if (c->closebox == w)
            return c;
    return NULL;
}
// XQuartz may assign both Option keys to Mod1 as ISO_Group_Shift.
// XKB can then change groups without setting Mod1 in the button event.
static unsigned char option_keys[32];
static int check_option;
static void update_option_keys(void) {
    memset(option_keys, 0, sizeof option_keys);
    check_option = 0;
    XModifierKeymap *map = XGetModifierMapping(d);
    if (!map)
        return;
    for (int i = 0; i < map->max_keypermod; ++i) {
        KeyCode code = map->modifiermap[Mod1MapIndex * map->max_keypermod + i];
        if (code && XkbKeycodeToKeysym(d, code, 0, 0) == XK_ISO_Group_Shift) {
            option_keys[code / 8] |= 1u << (code % 8);
            check_option = 1;
        }
    }
    XFreeModifiermap(map);
}
static int option_down(void) {
    if (!check_option)
        return 0;
    char keys[32];
    XQueryKeymap(d, keys);
    for (int i = 0; i < 32; ++i)
        if (keys[i] & option_keys[i])
            return 1;
    return 0;
}
static void frame_press(XButtonEvent e) {
    Client *c = frame_client(e.window);
    if (!c)
        return;
    if (active != c)
        focus(c);
    else if (panel && panel != KEYS)
        dismiss();
    // Keep the grab synchronous until we know whether the inner WM owns this drag.
    int alt = (e.button == Button1 || e.button == Button3) &&
              ((e.state & Mod1Mask) || option_down());
    if (e.subwindow && (!alt || c->full || c->xephyr)) {
        XAllowEvents(d, ReplayPointer, e.time);
        return;
    }
    XAllowEvents(d, AsyncPointer, e.time);
    if (!alt && c->floating && !c->dialog && e.y < 20) {
        if (e.x >= c->w - 12) {
            close_active();
            return;
        }
        if (e.x >= c->w - 30) {
            minimize(c);
            return;
        }
        if (e.x >= c->w - 46) {
            toggle_float(c);
            return;
        }
    }
    if (!alt && (c->floating || c->dialog) && e.y >= topedge(c) + c->h &&
        e.x >= c->w + 2 * edge(c) - 22) {
        close_active();
        return;
    }
    if (c->full)
        return;
    if (!c->floating && !c->dialog) {
        if (!alt)
            return;
        toggle_float(c);
    }
    resizing = 0;
    if (e.button == Button3)
        resizing = RIGHT_EDGE | BOTTOM_EDGE;
    else if (!alt && !c->dialog) {
        if (e.x < edge(c))
            resizing |= LEFT_EDGE;
        if (e.x >= edge(c) + c->w)
            resizing |= RIGHT_EDGE;
        if (e.y < 3)
            resizing |= TOP_EDGE;
        if (e.y >= topedge(c) + c->h)
            resizing |= BOTTOM_EDGE;
    }
    dragging = c->win;
    sx = e.x_root;
    sy = e.y_root;
    ox = c->x;
    oy = c->y;
    ow = c->w;
    oh = c->h;
}
static void motion(XMotionEvent e) {
    Client *c = find(dragging);
    if (!c)
        return;
    int dx = e.x_root - sx, dy = e.y_root - sy;
    Monitor m = screens[c->monitor];
    int top = m.y + (c->monitor ? 0 : worktop()), end = m.y + (c->monitor ? m.h : bottom());
    if (!resizing) {
        c->monitor = screen_at(e.x_root, e.y_root, c->monitor);
        c->x = ox + dx;
        c->y = oy + dy;
    }
    int w = ow, h = oh;
    if (resizing & LEFT_EDGE) {
        c->x = clamp(ox + dx, m.x + edge(c), ox + ow - 96);
        w = ow + ox - c->x;
    }
    if (resizing & TOP_EDGE) {
        c->y = clamp(oy + dy, top + topedge(c), oy + oh - 40);
        h = oh + oy - c->y;
    }
    if (resizing & RIGHT_EDGE)
        w = clamp(ow + dx, 96, m.x + m.w - ox - edge(c));
    if (resizing & BOTTOM_EDGE)
        h = clamp(oh + dy, 40, end - oy - edge(c));
    layout(c, w, h);
}
