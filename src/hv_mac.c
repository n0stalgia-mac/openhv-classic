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

static void present(void);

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
    if (depth >= 8) return;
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

    prefer_8bit();

    gd = GetMainDevice();
    if (gd)
        screen = (*gd)->gdRect;
    else
        screen = qd.screenBits.bounds;
    menu_h = GetMBarHeight();
    if (menu_h <= 0) menu_h = 20;

    /* Keep the 640x480 content under the menu bar. A title bar on a
       640x480 display would push the map off the bottom, so drop it and
       use a plain window. Clip only the rows that still cannot fit.
       CopyBits uses equal rects, so nothing is scaled. */
    proc = noGrowDocProc;
    top = (short)(screen.top + menu_h + kTitleBarHeight);
    if ((short)(top + HV_SCREEN_H) > screen.bottom) {
        proc = plainDBox;
        top = (short)(screen.top + menu_h);
    }
    left = screen.left;
    if ((short)(screen.right - screen.left) >= HV_SCREEN_W)
        left = (short)(screen.left + (screen.right - screen.left - HV_SCREEN_W) / 2);
    bounds.top = top;
    bounds.left = left;
    bounds.bottom = (short)(top + HV_SCREEN_H);
    bounds.right = (short)(left + HV_SCREEN_W);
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
    gwr.bottom = HV_SCREEN_H;
    gwr.right = HV_SCREEN_W;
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

static void sync_seed(PixMapHandle pm)
{
    GDHandle gd;
    CTabHandle dev;
    if (!pm || !(*pm)->pmTable) return;
    gd = GetMainDevice();
    if (!gd || !(*gd)->gdPMap) return;
    dev = (*(*gd)->gdPMap)->pmTable;
    if (!dev) return;
    (*(*pm)->pmTable)->ctSeed = (*dev)->ctSeed;
}

static void present(void)
{
    PixMapHandle pm;
    CGrafPtr savePort;
    GDHandle saveDev;
    Ptr base;
    Rect src;
    int pitch;

    if (!g_gw || !g_win) return;
    pm = GetGWorldPixMap(g_gw);
    if (!LockPixels(pm)) return;
    base = GetPixBaseAddr(pm);
    pitch = (int)((*pm)->rowBytes & 0x3FFF);
    if (base && pitch >= HV_SCREEN_W)
        hv_render(&g_world, (uint8_t *)base, pitch, g_fps);
    sync_seed(pm);
    GetGWorld(&savePort, &saveDev);
    SetGWorld((CGrafPtr)g_win, GetMainDevice());
    /* Match the window. A shorter port (menu bar on a 640x480 screen)
       shows the top of the frame 1:1 instead of scaling it. */
    src.top = 0;
    src.left = 0;
    src.bottom = (short)(g_win->portRect.bottom - g_win->portRect.top);
    src.right = (short)(g_win->portRect.right - g_win->portRect.left);
    CopyBits((BitMap *)*pm, &((GrafPtr)g_win)->portBits, &src, &g_win->portRect,
             srcCopy, 0);
    SetGWorld(savePort, saveDev);
    UnlockPixels(pm);
}

static void handle_menu(short menu, short item)
{
    if (item == 0) return;
    switch (menu) {
    case kMenuApple:
        if (item == kAppleAbout) {
            NoteAlert(128, 0);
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
        GetMouse(&pt);
        hv_world_mouse_move(&g_world, pt.h, pt.v);
        present();
    }
    GetMouse(&pt);
    hv_world_mouse_up(&g_world, pt.h, pt.v, shift);
    present();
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
        present();
        break;
    case updateEvt:
        BeginUpdate((WindowPtr)ev->message);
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
    unsigned long next_sim;
    unsigned long fps_stamp;
    int frames = 0;

    toolbox_init();
    menus_init();
    if (!open_screen()) return 1;
    hv_world_init(&g_world);
    present();
    next_sim = TickCount() + 2;
    fps_stamp = TickCount();
    while (!g_world.quit) {
        unsigned long now;
        WaitNextEvent(everyEvent, &ev, 1, 0);
        if (ev.what != nullEvent) handle_event(&ev);
        if (g_world.quit) break;
        now = TickCount();
        if ((long)(now - next_sim) >= 0) {
            int steps = 0;
            while ((long)(now - next_sim) >= 0 && steps < 4) {
                hv_world_tick(&g_world);
                next_sim += 2;
                steps++;
            }
            if ((long)(now - next_sim) > 8) next_sim = now + 2;
            frames++;
            if ((long)(now - fps_stamp) >= 60) {
                g_fps = frames;
                frames = 0;
                fps_stamp = now;
            }
            present();
        }
    }
    if (g_gw) DisposeGWorld(g_gw);
    return 0;
}
