/* OpenHV Classic — GPLv3. System 7 Color QuickDraw shell. */
#include <Quickdraw.h>
#include <Windows.h>
#include <Menus.h>
#include <Events.h>
#include <Fonts.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Memory.h>
#include <Devices.h>
#include <ToolUtils.h>
#include <Resources.h>

#include <string.h>

#include "hv_world.h"
#include "hv_render.h"

enum {
    kMenuApple = 128,
    kMenuFile = 129,
    kMenuOrders = 130,
    kAppleAbout = 1,
    kFileQuit = 1,
    kOrderAll = 1,
    kOrderNext = 2,
    kOrderGo = 3,
    kOrderBase = 4,
    kOrderEnemy = 5
};

/* ColorTable is declared with a one-entry array. This matches its prefix
   and holds the full 256-entry hardware CLUT. */
typedef struct HVCtab {
    LONGINT ctSeed;
    uint16_t ctFlags;
    INTEGER ctSize;
    ColorSpec spec[256];
} HVCtab;

/* noGrowDocProc draws its title bar above the content rect. */
enum { kTitleBarHeight = 20 };

static HVWorld g_world;
static WindowPtr g_win;
static GWorldPtr g_gw;
static Rect g_drag;
static int g_fps;
static int g_frames;
static unsigned long g_next_sim;
static unsigned long g_fps_stamp;
static unsigned long g_last_wne;
static unsigned long g_draw_acc, g_copy_acc, g_wait_acc;
static unsigned long g_copy_n, g_pix_acc, g_hv_n;
static int g_depth_src, g_depth_dst, g_seed_match;
static int g_locked;
static PixMapHandle g_pm;
static Ptr g_base;
static int g_pitch;

static int present(void);
static void catch_up(void);
static void note_fps(void);

/* The Macintosh Display Card 8-24 boots in 1-bit. Ask for 8-bit colour
   before any window exists. Deeper modes are left alone, and a card
   that cannot switch is not a fatal error: the 8-bit GWorld still blits. */
static void prefer_8bit(void)
{
    GDHandle gd;
    short depth;

    gd = GetMainDevice();
    if (!gd || !(*gd)->gdPMap) return;
    depth = (*(*gd)->gdPMap)->pixelSize;
    /* Match the 8-bit GWorld. A deeper screen makes CopyBits colour-match
       every frame, which is most of the cost on an 8-bit game. */
    if (depth == 8) return;
    if (HasDepth(gd, 8, 1, 1))
        SetDepth(gd, 8, 1, 1);
    DrawMenuBar();
}

static short hi_word(long value)
{
    return (short)(((unsigned long)value) >> 16);
}

static short lo_word(long value)
{
    return (short)(value & 0xffffL);
}

static void toolbox_init(void)
{
    int i;
    MaxApplZone();
    for (i = 0; i < 8; i++) MoreMasters();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(everyEvent, 0);
}

static void menus_init(void)
{
    Handle bar = GetNewMBar(128);
    MenuHandle apple;
    if (!bar) return;
    SetMenuBar(bar);
    DisposeHandle(bar);
    apple = GetMenuHandle(kMenuApple);
    if (apple) AppendResMenu(apple, 'DRVR');
    DrawMenuBar();
}

static CTabHandle make_clut(void)
{
    const uint8_t *rgb = hv_palette_rgb();
    HVCtab **tab;
    int i;
    tab = (HVCtab **)NewHandleClear((Size)sizeof(HVCtab));
    if (!tab) return 0;
    HLock((Handle)tab);
    (*tab)->ctSeed = GetCTSeed();
    (*tab)->ctFlags = 0;
    (*tab)->ctSize = 255;
    for (i = 0; i < 256; i++) {
        (*tab)->spec[i].value = (INTEGER)i;
        (*tab)->spec[i].rgb.red = (uint16_t)(rgb[i * 3] * 257);
        (*tab)->spec[i].rgb.green = (uint16_t)(rgb[i * 3 + 1] * 257);
        (*tab)->spec[i].rgb.blue = (uint16_t)(rgb[i * 3 + 2] * 257);
    }
    return (CTabHandle)tab;
}

static void install_palette(CTabHandle ctab)
{
    PaletteHandle pal;
    HVCtab **tab = (HVCtab **)ctab;
    if (!g_win || !ctab) return;
    pal = NewPalette(256, ctab, pmExplicit, 0);
    if (pal) {
        NSetPalette(g_win, pal, pmAllUpdates);
        ActivatePalette(g_win);
    }
    SetEntries(0, 255, (*tab)->spec);
}

static int open_screen(void)
{
    Rect bounds;
    Rect screen;
    Rect gwr;
    CTabHandle ctab;
    QDErr err;
    Str255 title;
    GDHandle gd;
    short top, left, menu_h, proc;
    int screen_w, screen_h, vis_h;

    prefer_8bit();

    gd = GetMainDevice();
    if (gd)
        screen = (*gd)->gdRect;
    else
        screen = qd.screenBits.bounds;
    menu_h = GetMBarHeight();
    if (menu_h <= 0) menu_h = 20;
    screen_w = screen.right - screen.left;
    screen_h = screen.bottom - screen.top;
    vis_h = screen_h - menu_h;
    if (vis_h < 1) vis_h = 1;
    /* Lay the frame out for the rows under the menu bar. On a 640x480
       desktop that is 460. The window content is exactly that tall, so
       the tabs are not clipped and CopyBits does not scale. */
    hv_ui_init(screen_w, vis_h);

    proc = plainDBox;
    top = (short)(screen.top + menu_h);
    if (!hv_ui.short_screen &&
        (short)(top + kTitleBarHeight + hv_ui.frame_h) <= screen.bottom) {
        proc = noGrowDocProc;
        top = (short)(top + kTitleBarHeight);
    }
    left = screen.left;
    if (screen_w >= hv_ui.frame_w)
        left = (short)(screen.left + (screen_w - hv_ui.frame_w) / 2);
    bounds.top = top;
    bounds.left = left;
    bounds.bottom = (short)(top + hv_ui.frame_h);
    bounds.right = (short)(left + hv_ui.frame_w);
    if (bounds.bottom > screen.bottom) bounds.bottom = screen.bottom;
    if (bounds.right > screen.right) bounds.right = screen.right;
    if (bounds.left < screen.left) bounds.left = screen.left;
    if (bounds.bottom <= bounds.top || bounds.right <= bounds.left) return 0;

    title[0] = 14;
    memcpy(title + 1, "OpenHV Classic", 14);
    g_win = NewCWindow(0, &bounds, title, true, proc, (WindowPtr)-1, true, 0);
    if (!g_win) return 0;

    g_drag = screen;
    g_drag.top = (short)(screen.top + menu_h);
    InsetRect(&g_drag, 4, 4);

    ctab = make_clut();
    if (!ctab) return 0;
    gwr.top = 0;
    gwr.left = 0;
    gwr.bottom = (short)hv_ui.frame_h;
    gwr.right = (short)hv_ui.frame_w;
    err = NewGWorld(&g_gw, 8, &gwr, ctab, 0, 0);
    if (err != noErr || !g_gw) {
        SetPort((GrafPtr)g_win);
        TextFont(kFontIDGeneva);
        TextSize(12);
        MoveTo(16, 40);
        DrawString("\pOpenHV Classic could not allocate the 8-bit offscreen buffer.");
        while (!Button()) {
        }
        return 0;
    }
    install_palette(ctab);
    return 1;
}

/* CopyBits colour-matches when the seeds differ, even at the same
   depth. The destination is the window pixmap, not the device, so the
   seed has to come from there. Depths are remembered for the status
   counters: "8=8" means both are 8-bit and the seed was copied. */
static void sync_seed(PixMapHandle src)
{
    PixMapHandle dst;
    CTabHandle st, dt;
    g_depth_src = 0;
    g_depth_dst = 0;
    g_seed_match = 0;
    if (!src || !*src || !g_win) return;
    g_depth_src = (*src)->pixelSize;
    dst = ((CGrafPtr)g_win)->portPixMap;
    if (!dst || !*dst) return;
    g_depth_dst = (*dst)->pixelSize;
    st = (*src)->pmTable;
    dt = (*dst)->pmTable;
    if (!st || !dt || !*st || !*dt) return;
    (*st)->ctSeed = (*dt)->ctSeed;
    g_seed_match = (*st)->ctSeed == (*dt)->ctSeed;
}

/* Lock once. Unlocking a 300 KB GWorld every frame lets the Memory
   Manager move it, which is a full copy on a 16-bit bus. */
static int screen_base(void)
{
    if (g_locked && g_base && g_pitch >= hv_ui.frame_w) return 1;
    if (!g_gw) return 0;
    g_pm = GetGWorldPixMap(g_gw);
    if (!g_pm || !LockPixels(g_pm)) return 0;
    g_base = GetPixBaseAddr(g_pm);
    g_pitch = (int)((*g_pm)->rowBytes & 0x3FFF);
    g_locked = g_base != 0;
    return g_locked && g_pitch >= hv_ui.frame_w;
}

static int present(void)
{
    CGrafPtr savePort;
    GDHandle saveDev;
    unsigned long t0, t1;
    int n, i, copied;
    int rx[32], ry[32], rw[32], rh[32];

    if (!g_gw || !g_win) return 0;
    if (!screen_base()) return 0;
    g_hv_n++;
    t0 = TickCount();
    n = hv_frame((uint8_t *)g_base, g_pitch, &g_world, g_fps, rx, ry, rw, rh, 32);
    t1 = TickCount();
    g_draw_acc += t1 - t0;
    sync_seed(g_pm);
    if (n <= 0) return 0;
    /* Same depth and the same ctSeed: CopyBits copies indexes, it does
       not walk the palette. One call per tight rectangle. A single
       union of the status strip and both minimap clusters would be
       most of the window. */
    t0 = TickCount();
    GetGWorld(&savePort, &saveDev);
    SetGWorld((CGrafPtr)g_win, GetMainDevice());
    copied = 0;
    for (i = 0; i < n; i++) {
        Rect src, dst;
        if (rw[i] <= 0 || rh[i] <= 0) continue;
        src.top = (short)ry[i];
        src.left = (short)rx[i];
        src.bottom = (short)(ry[i] + rh[i]);
        src.right = (short)(rx[i] + rw[i]);
        dst.top = (short)(g_win->portRect.top + ry[i]);
        dst.left = (short)(g_win->portRect.left + rx[i]);
        dst.bottom = (short)(dst.top + rh[i]);
        dst.right = (short)(dst.left + rw[i]);
        CopyBits((BitMap *)*g_pm, &((GrafPtr)g_win)->portBits, &src, &dst, srcCopy, 0);
        g_copy_n++;
        g_pix_acc += (unsigned long)rw[i] * (unsigned long)rh[i];
        copied++;
    }
    SetGWorld(savePort, saveDev);
    t1 = TickCount();
    g_copy_acc += t1 - t0;
    if (copied) g_frames++;
    return copied;
}

static void catch_up(void)
{
    unsigned long now = TickCount();
    int steps = 0;
    /* 30 Hz sim from TickCount. Catch up the debt instead of dropping
       it. A multi-second stall (a modal dialog, or the old pathfinding
       hitch) keeps at most about three seconds so the loop cannot wedge. */
    while ((long)(now - g_next_sim) >= 0 && steps < 90) {
        hv_world_tick(&g_world);
        g_next_sim += 2;
        steps++;
    }
    if (steps == 90 && (long)(now - g_next_sim) > 600)
        g_next_sim = now - 180;
}

static void note_fps(void)
{
    unsigned long now = TickCount();
    unsigned long elapsed = now - g_fps_stamp;
    if (elapsed >= 60 && elapsed > 0) {
        HVDiag d;
        g_fps = (int)((g_frames * 60L) / (long)elapsed);
        d.frames = (int)((g_hv_n * 60L) / (long)elapsed);
        d.copies = (int)((g_copy_n * 60L) / (long)elapsed);
        d.pixels = (int)((g_pix_acc * 60L) / (long)elapsed);
        d.draw_ticks = (int)((g_draw_acc * 60L) / (long)elapsed);
        d.copy_ticks = (int)((g_copy_acc * 60L) / (long)elapsed);
        d.wait_ticks = (int)((g_wait_acc * 60L) / (long)elapsed);
        d.depth_src = g_depth_src;
        d.depth_dst = g_depth_dst;
        d.seed_match = g_seed_match;
        hv_frame_set_diag(&d);
        g_frames = 0;
        g_hv_n = 0;
        g_copy_n = 0;
        g_pix_acc = 0;
        g_draw_acc = 0;
        g_copy_acc = 0;
        g_wait_acc = 0;
        g_fps_stamp = now;
    }
}

static void handle_menu(short menu, short item)
{
    if (item == 0) return;
    switch (menu) {
    case kMenuApple:
        if (item == kAppleAbout) {
            NoteAlert(128, 0);
            hv_frame_reset();
            present();
        } else if (item > 2) {
            Str255 name;
            GetMenuItemText(GetMenuHandle(kMenuApple), item, name);
            OpenDeskAcc(name);
        }
        break;
    case kMenuFile:
        if (item == kFileQuit) hv_world_key(&g_world, HV_KEY_QUIT);
        break;
    case kMenuOrders:
        if (item == kOrderAll) hv_world_key(&g_world, HV_KEY_ALL);
        else if (item == kOrderNext) hv_world_key(&g_world, HV_KEY_NEXT);
        else if (item == kOrderGo) hv_world_key(&g_world, HV_KEY_GO);
        else if (item == kOrderBase) hv_world_key(&g_world, HV_KEY_BASE);
        else if (item == kOrderEnemy) hv_world_key(&g_world, HV_KEY_ENEMY);
        break;
    default:
        break;
    }
}

static void handle_key(EventRecord *ev)
{
    unsigned char ch = (unsigned char)(ev->message & charCodeMask);
    unsigned short code = (unsigned short)((ev->message & keyCodeMask) >> 8);
    int key = 0;

    if (ev->modifiers & cmdKey) {
        long picked = MenuKey((char)ch);
        handle_menu(hi_word(picked), lo_word(picked));
        HiliteMenu(0);
        return;
    }
    switch (code) {
    case 0x7B: key = HV_KEY_LEFT; break;
    case 0x7C: key = HV_KEY_RIGHT; break;
    case 0x7E: key = HV_KEY_UP; break;
    case 0x7D: key = HV_KEY_DOWN; break;
    default: break;
    }
    if (!key) {
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 32);
        switch (ch) {
        case 'A': key = HV_KEY_LEFT; break;
        case 'D': key = HV_KEY_RIGHT; break;
        case 'W': key = HV_KEY_UP; break;
        case 'S': key = HV_KEY_DOWN; break;
        case '1': key = HV_KEY_ALL; break;
        case '\t': key = HV_KEY_NEXT; break;
        case 'G': key = HV_KEY_GO; break;
        case 'H': key = HV_KEY_BASE; break;
        case 'E': key = HV_KEY_ENEMY; break;
        case 'Q': key = HV_KEY_QUIT; break;
        case 'Z': key = HV_KEY_QUEUE_GEN; break;
        case 'F': key = HV_KEY_QUEUE_FACT; break;
        case 'T': key = HV_KEY_QUEUE_TURRET; break;
        case 'V': key = HV_KEY_QUEUE_VEH; break;
        case 'I': key = HV_KEY_QUEUE_INF; break;
        case 'P': key = HV_KEY_PLACE; break;
        default: break;
        }
    }
    if (key) hv_world_key(&g_world, key);
}

static void track_content(const EventRecord *ev)
{
    Point pt;
    int shift = (ev->modifiers & shiftKey) ? 1 : 0;
    SetPort((GrafPtr)g_win);
    pt = ev->where;
    GlobalToLocal(&pt);
    hv_world_mouse_down(&g_world, pt.h, pt.v, shift);
    while (StillDown()) {
        catch_up();
        GetMouse(&pt);
        hv_world_mouse_move(&g_world, pt.h, pt.v);
        present();
        note_fps();
    }
    GetMouse(&pt);
    hv_world_mouse_up(&g_world, pt.h, pt.v, shift);
}

static void handle_mouse(EventRecord *ev)
{
    WindowPtr which = 0;
    short part = FindWindow(ev->where, &which);
    switch (part) {
    case inMenuBar: {
        long picked = MenuSelect(ev->where);
        handle_menu(hi_word(picked), lo_word(picked));
        HiliteMenu(0);
        break;
    }
    case inSysWindow:
        SystemClick(ev, which);
        break;
    case inDrag:
        DragWindow(which, ev->where, &g_drag);
        break;
    case inGoAway:
        if (TrackGoAway(which, ev->where)) g_world.quit = 1;
        break;
    case inContent:
        if (which != FrontWindow()) {
            SelectWindow(which);
            break;
        }
        track_content(ev);
        break;
    default:
        break;
    }
}

static void handle_event(EventRecord *ev)
{
    switch (ev->what) {
    case mouseDown:
        handle_mouse(ev);
        break;
    case keyDown:
    case autoKey:
        handle_key(ev);
        break;
    case updateEvt:
        BeginUpdate((WindowPtr)ev->message);
        hv_frame_reset();
        present();
        EndUpdate((WindowPtr)ev->message);
        break;
    case activateEvt:
        if ((ev->modifiers & activeFlag) && g_win) ActivatePalette(g_win);
        break;
    case osEvt:
        if (((ev->message >> 24) & 0xff) == 1 && (ev->message & 1) && g_win)
            ActivatePalette(g_win);
        break;
    default:
        break;
    }
}

int main(void)
{
    EventRecord ev;

    toolbox_init();
    menus_init();
    if (!open_screen()) return 1;
    hv_frame_reset();
    hv_world_init(&g_world);
    g_fps_stamp = TickCount();
    g_last_wne = g_fps_stamp;
    g_next_sim = g_fps_stamp + 2;
    present();
    while (!g_world.quit) {
        unsigned long now = TickCount();
        long sleep = (long)(g_next_sim - now);
        int due = sleep <= 0;
        int pending;
        /* Sleep only until the next sim tick, and skip the event
           manager when a frame is already due. WaitNextEvent(0) is
           still a trap, so yield at about 8 Hz while catching up. */
        pending = EventAvail(everyEvent, &ev);
        if (pending || !due || (now - g_last_wne) >= 8) {
            unsigned long t0 = TickCount();
            if (sleep < 0 || pending) sleep = 0;
            if (sleep > 2) sleep = 2;
            WaitNextEvent(everyEvent, &ev, (unsigned long)sleep, 0);
            g_wait_acc += TickCount() - t0;
            g_last_wne = TickCount();
            if (ev.what != nullEvent) handle_event(&ev);
        }
        if (g_world.quit) break;
        catch_up();
        present();
        note_fps();
    }
    if (g_locked && g_pm) UnlockPixels(g_pm);
    if (g_gw) DisposeGWorld(g_gw);
    hv_frame_reset();
    return 0;
}
