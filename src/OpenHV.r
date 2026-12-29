#include "Types.r"
#include "Processes.r"
#include "Menus.r"
#include "Dialogs.r"
#include "Finder.r"

resource 'MENU' (128) {
    128, textMenuProc;
    allEnabled, enabled;
    apple;
    {
        "About OpenHV Classic...", noIcon, noKey, noMark, plain;
        "-", noIcon, noKey, noMark, plain;
    }
};

resource 'MENU' (129) {
    129, textMenuProc;
    allEnabled, enabled;
    "File";
    {
        "Quit", noIcon, "Q", noMark, plain;
    }
};

resource 'MENU' (130) {
    130, textMenuProc;
    allEnabled, enabled;
    "Orders";
    {
        "Select All", noIcon, "1", noMark, plain;
        "Next Unit", noIcon, noKey, noMark, plain;
        "Move to Crossroads", noIcon, "G", noMark, plain;
        "Center on Base", noIcon, "H", noMark, plain;
        "Enemy Outpost", noIcon, "E", noMark, plain;
    }
};

resource 'MBAR' (128) {
    { 128, 129, 130 }
};

resource 'ALRT' (128) {
    {40, 30, 170, 430},
    128,
    {
        OK, visible, silent;
        OK, visible, silent;
        OK, visible, silent;
        OK, visible, silent
    },
    alertPositionMainScreen
};

resource 'DITL' (128) {
    {
        {96, 300, 116, 380},
        Button { enabled, "OK" };
        {16, 68, 84, 384},
        StaticText { disabled, "OpenHV Classic 1.0. GPLv3 port of OpenHV for System 7. Yuruki Industries versus Synapol Corporation." };
    }
};

resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
    cannotBackground,
    doesActivateOnFGSwitch,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    notHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    2048 * 1024,
    1024 * 1024
};

resource 'vers' (1) {
    0x01, 0x00, release, 0x00, verUS,
    "1.0",
    "1.0, OpenHV Classic"
};

resource 'vers' (2) {
    0x01, 0x00, release, 0x00, verUS,
    "1.0",
    "OpenHV Classic 1.0"
};

type 'OHVC' as 'STR ';

resource 'OHVC' (0) {
    "OpenHV Classic"
};

resource 'FREF' (128) {
    'APPL',
    0,
    ""
};

resource 'BNDL' (128) {
    'OHVC',
    0,
    {
        'ICN#', { 0, 128 },
        'FREF', { 0, 128 }
    }
};

data 'ICN#' (128) {
    $"00000000 00000000 001FFFF8 00300018 00300018 003FFFF8 00300018 00300018"
    $"00300018 001FFFF8 00000000 0003FFC0 0003FFC0 000FFFF0 003FFFFC 00FFFFFF"
    $"01FFFFFF 00FFFFFF 003FFFFC 000FFFF0 0003FFC0 0003FFC0 00000000 00000000"
    $"00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000"
    $"00000000 00000000 001FFFF8 003FFFF8 003FFFF8 003FFFF8 003FFFF8 003FFFF8"
    $"003FFFF8 001FFFF8 00000000 0003FFC0 0003FFC0 000FFFF0 003FFFFC 00FFFFFF"
    $"01FFFFFF 00FFFFFF 003FFFFC 000FFFF0 0003FFC0 0003FFC0 00000000 00000000"
    $"00000000 00000000 00000000 00000000 00000000 00000000 00000000 00000000"
};
