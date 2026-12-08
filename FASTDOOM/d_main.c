//
// Copyright (C) 1993-1996 Id Software, Inc.
// Copyright (C) 2016-2017 Alexey Khokholov (Nuke.YKT)
//
// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// DESCRIPTION:
//  DOOM main program (D_DoomMain) and game loop (D_DoomLoop),
//  plus functions to determine game mode (shareware, registered),
//  parse command line parameters, configure game parameters (turbo),
//  and call the startup functions.
//

#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>
#include <conio.h>
#include <ctype.h>
#include "i_debug.h"
#include <dos.h>
#include <io.h>
#include "version.h"
#include "doomdef.h"
#include "doomstat.h"

#include "dstrings.h"
#include "sounds.h"

#include "z_zone.h"
#include "w_wad.h"
#include "s_sound.h"
#include "v_video.h"

#include "f_finale.h"
#include "f_wipe.h"

#include "i_random.h"
#include "m_misc.h"
#include "m_menu.h"

#include "i_system.h"
#include "i_sound.h"
#include "i_ibm.h"

#if defined(MODE_MDA)
#include "i_mda.h"
#endif

#if defined(MODE_VT100)
#include "i_vt100.h"
#include "i_term.h"
#endif

#include "g_game.h"

#include "hu_stuff.h"
#include "wi_stuff.h"
#include "st_stuff.h"
#include "am_map.h"

#include "p_setup.h"
#include "r_local.h"
#include "r_main.h"

#include "d_main.h"

#include "sizeopt.h"

#include "options.h"
#include "i_file.h"

boolean preload = false; /* preload all WAD lumps into RAM (-preload) */

#if defined(MODE_13H)
#include "i_vga13h.h"
#endif

#if defined(MODE_HERC)
#include "i_vga13h.h"
#endif

#if defined(MODE_VBE2) || defined(MODE_VBE2_DIRECT)
#include "i_vesa.h"
#endif

//
// D-DoomLoop()
// Not a globally visible function,
//  just included for source reference,
//  called by D_DoomMain, never exits.
// Manages timing and IO,
//  calls all ?_Responder, ?_Ticker, and ?_Drawer,
//  calls I_GetTime, and I_StartTic
//
void D_DoomLoop(void);
void D_DoomLoopBenchmark(void);

char *wadfiles[MAXWADFILES];

boolean respawnparm; // checkparm of -respawn
boolean fastparm;    // checkparm of -fast

unsigned int limitram; // checkparm of -limitram
unsigned int freeram;  // checkparm of -freeram

int skyRender;
int invisibleRender;
int visplaneRender;
int wallRender;
int spriteRender;
int pspriteRender;
int selectedCPU;
int showFPS;
int automapRT;
int debugCardPort;
boolean debugCardReverse;
boolean nearSprites;
boolean monoSound;
boolean noMelt;
boolean uncappedFPS;
boolean highResTimer;

boolean reverseStereo;

boolean forceHighDetail;
boolean forceLowDetail;
boolean forcePotatoDetail;
int forceScreenSize;

boolean xtCompat;

#if defined(TEXT_MODE)
boolean CGAcard;
#endif

#if defined(MODE_CGA)
boolean CGApalette1;
#endif

#if defined(MODE_CGA512)
unsigned char CGAmodel;
#endif

#if defined(MODE_CGA16) || defined(MODE_CGA_AFH)
boolean snowfix;
#endif

#if defined(MODE_VBE2) || defined(MODE_VBE2_DIRECT)
int forceVesaBitsPerPixel = 0;
int forceVesaNonLinear = 0;
boolean vesaScaleOutput = 0;
unsigned short vesaScaleOutputWidth;
unsigned short vesaScaleOutputHeight;
#endif

#ifdef SUPPORTS_HERCULES_AUTOMAP
boolean HERCmap;
#endif

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(MODE_13H) || defined(MODE_VBE2) || defined(MODE_VBE2_DIRECT)
boolean VGADACfix = false;
#endif

#if defined(TEXT_MODE)
boolean videoPageFix;
#endif

boolean ignoreSoundChecks;

boolean export;
boolean disableDemo;

boolean busSpeed;
boolean waitVsync;

boolean singletics = false; // debug flag to cancel adaptiveness
boolean benchmark = false;
boolean benchmark_finished = false;
boolean benchmark_commandline = false;
unsigned int benchmark_realtics = 0;
unsigned int benchmark_gametics = 0;
unsigned int benchmark_resultfps = 0;
unsigned int benchmark_starttic = 0;
unsigned int benchmark_type = 0;
unsigned int benchmark_number = 0;
boolean benchmark_advanced = 0;
char benchmark_file[20];
int benchmark_total = 0;
char **benchmark_files;
unsigned int benchmark_files_num = 0;
unsigned int benchmark_total_tics = 0;

extern int sfxVolume;
extern int musicVolume;

unsigned char complevel = 0;

skill_t startskill;
int startepisode;
int startmap;
byte autostart;

byte advancedemo;

boolean modifiedgame;

gamemode_t gamemode = indetermined;
gamemission_t gamemission = none;

char currentlevelname[40];
char nextlevelname[40];

char basedefault[13] = "fdoom.cfg"; // default file
char sbkfile[13] = "SYNTHGS.SBK";
char *iwadfile;
char iwadname[13];
char savegamename[14];

void D_ProcessEvents(void);
void G_BuildTiccmd(ticcmd_t *cmd);
void D_DoAdvanceDemo(void);

//
// EVENT HANDLING
//
// Events are asynchronous inputs generally generated by the game user.
// Events can be discarded if no responder claims them
//
event_t events[MAXEVENTS];
int eventhead;
int eventtail;

//
// D_PostEvent
// Called by the I/O functions when input is detected
//
void D_PostEvent(event_t *ev)
{
    events[eventhead] = *ev;
    eventhead = (++eventhead) & (MAXEVENTS - 1);
}

event_t *current_ev;

//
// D_ProcessEvents
// Send all the events of the given timestamp down the responder chain
//
void D_ProcessEvents(void)
{
    for (; eventtail != eventhead; eventtail = (++eventtail) & (MAXEVENTS - 1))
    {
        current_ev = &events[eventtail];
        if (M_Responder())
            continue; // menu ate the event
        G_Responder();
    }
}

//
// D_Display
//  draw current display, possibly wiping it from the previous
//

// wipegamestate can be set to -1 to force a wipe on the next draw
gamestate_t wipegamestate = GS_DEMOSCREEN;
extern byte setsizeneeded;
extern int showMessages;


// Returns whether a frame was drawn. This is used to determine whether to
// generate a gametic in interpolation mode because we can't deliver
// a frame in time before we need to generate the next gametic
void D_Display(void)
{
    static byte viewactivestate = 0;
    static byte menuactivestate = 0;
    static byte fullscreen = 0;
    static gamestate_t oldgamestate = -1;
    static int borderdrawcount;
    int tics;
    int wipestart;
    int y;
    boolean done;
    boolean wipe;
    boolean redrawsbar;


    // change the view size if needed
    if (setsizeneeded)
    {
        R_ExecuteSetViewSize();
        oldgamestate = -1; // force background redraw
        borderdrawcount = 3;
    }

    // save the current screen if about to wipe
    if (gamestate != wipegamestate && !noMelt)
    {
        wipe = true;
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        wipe_StartScreen();
#endif
    }
    else
        wipe = false;

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    if (gamestate == GS_LEVEL && gametic)
        HU_Erase();
#endif

    // do buffered drawing
    switch (gamestate)
    {
    case GS_LEVEL:
        if (!gametic)
            break;
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        if (automapactive)
        {
            // [crispy] update automap while playing
            if (automapRT)
#ifdef SUPPORTS_HERCULES_AUTOMAP
                if (transparentmap || HERCmap)
#else
                if (transparentmap)
#endif
                    R_RenderPlayerView();
                else
                    R_UpdateAutomap();
                
            AM_Drawer();
#if defined(USE_BACKBUFFER)
            updatestate |= I_FULLVIEW;
#endif
        }
#endif

#if defined(MODE_T8025) || defined(MODE_T8050) || defined(MODE_T8043) || defined(MODE_T4025) || defined(MODE_T4050) || defined(MODE_MDA) || defined(MODE_VT100) || defined(MODE_COLOR_MDA)
        ST_doPaletteStuff();
#endif
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        if (!automapactive || (automapactive && !fullscreen))
        {
            redrawsbar = wipe || (viewheight != SCREENHEIGHT && fullscreen); // just put away the help screen
            ST_Drawer(screenblocks, redrawsbar);
        }
#endif

        fullscreen = viewheight == SCREENHEIGHT;
        break;

    case GS_INTERMISSION:
        WI_Drawer();
#if defined(USE_BACKBUFFER)
        updatestate |= I_FULLSCRN;
#endif
        break;

    case GS_FINALE:
        F_Drawer();
#if defined(USE_BACKBUFFER)
        updatestate |= I_FULLSCRN;
#endif
        break;

    case GS_DEMOSCREEN:
        D_PageDrawer();
#if defined(USE_BACKBUFFER)
        updatestate |= I_FULLSCRN;
#endif
        break;
    }

    // draw buffered stuff to screen
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(MODE_VBE2_DIRECT)
    I_UpdateNoBlit();
#endif

    // draw the view directly

    if (gamestate == GS_LEVEL && gametic)
    {
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        if (!automapactive)
#endif
            R_RenderPlayerView();

        HU_Drawer();
#if defined(USE_BACKBUFFER)
        updatestate |= I_FULLVIEW;
#endif
    }

    // clean up border stuff
    if (gamestate != oldgamestate && gamestate != GS_LEVEL)
    {
        I_SetPalette(0);
    }

    // see if the border needs to be initially drawn
    if (gamestate == GS_LEVEL && oldgamestate != GS_LEVEL)
    {
        viewactivestate = 0; // view was not active
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        R_FillBackScreen(); // draw the pattern into the back screen
#endif
    }

    // see if the border needs to be updated to the screen
    if (gamestate == GS_LEVEL
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)

#ifdef SUPPORTS_HERCULES_AUTOMAP
        && (!automapactive || (automapactive && HERCmap))
#else
        && !automapactive
#endif

#endif
        && scaledviewwidth != SCREENWIDTH)
    {
        if (menuactive || menuactivestate || !viewactivestate)
            borderdrawcount = 3;
        if (borderdrawcount)
        {
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
            R_DrawViewBorder(); // erase old menu stuff
#endif
#if defined(USE_BACKBUFFER)
            updatestate |= I_FULLSCRN;
#endif
            borderdrawcount--;
        }
    }

    menuactivestate = menuactive;
    viewactivestate = viewactive;
    oldgamestate = wipegamestate = gamestate;

    // draw pause pic
    if (paused)
    {
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        if (automapactive)
            y = 4;
        else
#endif
            y = viewwindowy + 4;

#if defined(MODE_T4025) || defined(MODE_T4050)
        V_WriteTextDirect(viewwidth / 2 - 2, viewheight / 2, "PAUSE");
#endif

#if defined(MODE_T8025) || defined(MODE_MDA) || defined(MODE_VT100) || defined(MODE_COLOR_MDA)
        V_WriteTextDirect(viewwidth / 2 - 2, viewheight / 4, "PAUSE");
#endif

#if defined(MODE_T8050) || defined(MODE_T8043)
        V_WriteTextDirect(viewwidth / 2 - 2, viewheight / 2, "PAUSE");
#endif

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
        V_DrawPatchDirect(viewwindowx + (scaledviewwidth - 68) / 2, y, W_CacheLumpName("M_PAUSE", PU_CACHE));
#endif
    }

    // menus go directly to the screen
    M_Drawer(); // menu is drawn even on top of everything

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    if (screenblocks == 11 && gamestate == GS_LEVEL)
    {
        ST_DrawerMini();
    }
#endif

#if defined(MODE_T8025) || defined(MODE_T8050) || defined(MODE_T8043) || defined(MODE_T4025) || defined(MODE_T4050) || defined(MODE_MDA) || defined(MODE_VT100) || defined(MODE_COLOR_MDA)
    if (screenblocks <= 11 && gamestate == GS_LEVEL)
    {
#if defined(MODE_T4025) || defined(MODE_T4050)
        ST_DrawerText4025();
#endif
#if defined(MODE_T8025) || defined(MODE_MDA) || defined(MODE_VT100) || defined(MODE_COLOR_MDA)
        ST_DrawerText8025();
#endif
#if defined(MODE_T8043)
        ST_DrawerText8043();
#endif
#if defined(MODE_T8050)
        ST_DrawerText8050();
#endif
    }
#endif

    NetUpdate(); // send out any new accumulation

    // normal update
    if (!wipe)
    {
#if !defined(MODE_HERC) && !defined(MODE_MDA) && !defined(MODE_VT100) && !defined(MODE_INCOLOR) && !defined(MODE_COLOR_MDA)
        if (waitVsync)
            I_WaitSingleVBL();
#endif

#if defined(MODE_13H) || defined(MODE_VBE2)
        finishfunc();
#else
        I_FinishUpdate(); // page flip or blit buffer
#endif

        if (showFPS)
            I_CalculateFPS();

        return;
    }

// wipe update
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    wipe_EndScreen();
#endif

    wipestart = ticcount - 1;

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    do
    {
        do
        {
            tics = ticcount - wipestart;
        } while (!tics);
        wipestart = ticcount;
        done = wipe_ScreenWipe(tics);
#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(MODE_VBE2_DIRECT)
        I_UpdateNoBlit();
#endif
        M_Drawer(); // menu is drawn even on top of wipes
#if defined(USE_BACKBUFFER)
        updatestate = I_FULLSCRN;
#endif

#if !defined(MODE_HERC) && !defined(MODE_MDA) && !defined(MODE_VT100) && !defined(MODE_INCOLOR) && !defined(MODE_COLOR_MDA)
        if (waitVsync)
            I_WaitSingleVBL();
#endif

#if defined(MODE_13H) || defined(MODE_VBE2)
        finishfunc();
#else
        I_FinishUpdate(); // page flip or blit buffer
#endif

        if (showFPS)
            I_CalculateFPS();
    } while (!done);
#endif
}

//
//  D_DoomLoop
//
extern byte demorecording;

unsigned int frametime_position = 0;
unsigned int *frametime;

void D_DoomLoop(void)
{
    if (demorecording)
        G_BeginRecording();

    I_InitGraphics();

    while (1)
    {
        // process one or more tics
        if (singletics)
        {
            if (highResTimer) {
               // This allows us to benchmark the impact of the interpolation
               // logic on the render code
               D_SetupInterpolation();
               interpolation_weight = 0x10000;
            }
            I_StartTic();
            D_ProcessEvents();
            G_BuildTiccmd(&localcmds[maketic & (BACKUPTICS - 1)]);
            if (advancedemo)
                D_DoAdvanceDemo();
            M_Ticker();
            G_Ticker();
            gametic++;
            maketic++;

            if (benchmark_finished)
            {
                M_FinishBenchmark();
            }
        }
        else
        {
            TryRunTics(); // will run at least one tic
        }

        S_UpdateSounds(); // move positional sounds

        switch (snd_MusicDevice) // check music track (looping)
        {
        case snd_CD:
            S_CheckCD();
            break;
        case snd_WAV:
            S_CheckWAV();
            break;
        }
        // Update display, next frame, with current state.
        // If we are in uncapped mode, TryRunTics handles all
        // frame updates since they may be interpolated. However,
        // with singletics we don't invoke TryRunTics and so we
        // need to update the display here.
        if (!highResTimer || singletics) {
          D_Display();
        }
    }
}

void D_DoomLoopBenchmark(void)
{
    unsigned int start_time, end_time;

    I_InitGraphics();
    I_SetHrTimerEnabled(1); // Enable the 560Hz timer for doing frametime
                            // recording
                            // TODO rdtsc for later CPUs?
    while (1)
    {
        start_time = ticcount;

        if (highResTimer)
        {
            D_SetupInterpolation();
            interpolation_weight = 0x10000;
        }
        // process one or more tics
        I_StartTic();
        D_ProcessEvents();
        G_BuildTiccmd(&localcmds[maketic & (BACKUPTICS - 1)]);
        if (advancedemo)
            D_DoAdvanceDemo();
        M_Ticker();
        G_Ticker();
        gametic++;
        maketic++;

        if (benchmark_finished)
        {
            M_FinishBenchmark();
        }

        S_UpdateSounds(); // move positional sounds

        switch (snd_MusicDevice) // check music track (looping)
        {
        case snd_CD:
            S_CheckCD();
            break;
        case snd_WAV:
            S_CheckWAV();
            break;
        }

        // Update display, next frame, with current state.
        D_Display();

        end_time = ticcount_hr - start_time;
        // Scale the endtime due to the 560Hz timer
        // (1000 / 560) == (25 / 14)
        end_time = (end_time * 25) / 14;

        frametime[frametime_position] = end_time;
        frametime_position++;
    }
}

//
//  DEMO LOOP
//
int demosequence;
int pagetic;
char *pagename;

//
// D_PageTicker
// Handles timing for warped projection
//
void D_PageTicker(void)
{
    if (--pagetic < 0)
        D_AdvanceDemo();
}

//
// D_PageDrawer
//
void D_PageDrawer(void)
{
    V_DrawPatchModeCentered(0, 0, W_CacheLumpName(pagename, PU_CACHE));
}

//
// D_AdvanceDemo
// Called after each demo or intro demosequence finishes
//
void D_AdvanceDemo(void)
{
    if (!benchmark)
        advancedemo = 1;
}

//
// This cycles through the demo sequences.
// FIXME - version dependend demo numbers?
//
void D_DoAdvanceDemo(void)
{
    if (benchmark)
        return;

    players.playerstate = PST_LIVE; // not reborn
    advancedemo = 0;
    usergame = 0; // no save / end game here
    paused = 0;
    gameaction = ga_nothing;

    if (gamemode == retail)
    {
        demosequence = (demosequence + 1) % 7;
    }
    else
    {
        demosequence = (demosequence + 1) % 6;
    }

    switch (demosequence)
    {
    case 0:
        if (gamemode == commercial)
            pagetic = 35 * 11;
        else
            pagetic = 170;
        gamestate = GS_DEMOSCREEN;

        pagename = "TITLEPIC";

        if (gamemode == commercial)
            S_ChangeMusic(mus_dm2ttl, false);
        else
            S_ChangeMusic(mus_intro, false);
        break;
    case 1:
        G_DeferedPlayDemo("demo1");
        break;
    case 2:
        pagetic = 200;
        gamestate = GS_DEMOSCREEN;
        pagename = "CREDIT";
        break;
    case 3:
        G_DeferedPlayDemo("demo2");
        break;
    case 4:
        gamestate = GS_DEMOSCREEN;
        if (gamemode == commercial)
        {
            pagetic = 35 * 11;

            pagename = "TITLEPIC";

            S_ChangeMusic(mus_dm2ttl, false);
        }
        else
        {
            pagetic = 200;

            if (gamemode == retail)
            {
                pagename = "CREDIT";
            }
            else
            {
                pagename = "HELP2";
            }
        }
        break;
    case 5:
        G_DeferedPlayDemo("demo3");
        break;
    case 6:
        G_DeferedPlayDemo("demo4");
        break;
    }
}

//
// D_StartTitle
//
void D_StartTitle(void)
{
    gameaction = ga_nothing;
    demosequence = -1;
    D_AdvanceDemo();
}

//
// D_SetCursorPosition
//
void D_SetCursorPosition(int column, int row)
{
    union REGS regs;

    regs.h.dh = row;
    regs.h.dl = column;
    regs.h.ah = 2;
    regs.h.bh = 0;
    int386(0x10, &regs, &regs);
}

//      print title for every printed line
char title[80];

//
// D_DrawTitle
//
void D_DrawTitle(int fc)
{
    union REGS regs;
    byte color;
    int column = 0;
    int row;
    int i;

    int length;
    int initial;
    int title_counter = 0;

    // Calculate text color
    color = (7 << 4) | fc;

    length = strlen(title);

    initial = (80 - length) / 2;

    for (i = 0; i < 80; i++)
    {
        // Set character
        regs.h.ah = 9;

        if (i < initial || i > initial + length)
        {
            regs.h.al = ' ';
        }
        else
        {
            regs.h.al = title[title_counter];
            title_counter++;
        }

        regs.w.cx = 1;
        regs.h.bl = color;
        regs.h.bh = 0;
        int386(0x10, &regs, &regs);

        // Check cursor position
        if (++column > 79)
            column = 0;

        // Set position
        D_SetCursorPosition(column, 0);
    }

}

void D_CheckFileSize(char *filename, long checksize1, long checksize2)
{
    FILE *file = fopen(filename, "rb");
    long size = -1;
    int selection;

    if (file != NULL)
    {
        fseek(file, 0, SEEK_END);
        size = ftell(file);
        fclose(file);
    }
    else
    {
        I_Error(11, filename);
    }

    if (checksize2)
    {
        if (checksize1 == size || checksize2 == size)
            return;
        printf(I_LoadTextProgram(30), filename);
        printf(I_LoadTextProgram(32), checksize1, checksize2, size);
    }
    else
    {
        if (checksize1 == size)
            return;
        printf(I_LoadTextProgram(30), filename);
        printf(I_LoadTextProgram(31), checksize1, size);
    }
    printf(I_LoadTextProgram(33));
    printf(I_LoadTextProgram(34));
    fflush(stdout);
    selection = getch();
    printf("%c\n", selection);
    fflush(stdout);

    if (selection == 110 || selection == 27)
    {
        I_Error(0);
    }
}

//
// D_AddFile
//
void D_AddFile(char *file)
{
    int numwadfiles;
    char *newfile;

    for (numwadfiles = 0; wadfiles[numwadfiles]; numwadfiles++)
        ;

    newfile = Z_MallocUnowned(strlen(file) + 1, PU_STATIC);
    strcpy(newfile, file);

    wadfiles[numwadfiles] = newfile;
}

#define DOOM1WADSIZE 4196020
#define DOOMWADSIZE 11159840
#define ULTIMATEDOOMWADSIZE 12408292
#define DOOM2WADSIZE 14604584
#define PLUTONIAWADSIZE1 17420824
#define PLUTONIAWADSIZE2 18240172
#define TNTWADSIZE1 18195736
#define TNTWADSIZE2 18654796

typedef struct
{
    char *name;
    unsigned char complevel;
    gamemode_t gamemode;
    gamemission_t gamemission;
    char *savegamename;
    long size1, size2;
} iwadinfo_t;

#define NUMIWADS 8

static const iwadinfo_t iwads[NUMIWADS] =
{
    { "doom1.wad",    COMPLEVEL_DOOM,          shareware,  doom,      SAVEGAMENAME_DOOM1,     DOOM1WADSIZE,        0 },
    { "doom.wad",     COMPLEVEL_DOOM,          registered, doom,      SAVEGAMENAME_DOOM,      DOOMWADSIZE,         0 },
    { "doomu.wad",    COMPLEVEL_ULTIMATE_DOOM, retail,     doom,      SAVEGAMENAME_DOOMU,     ULTIMATEDOOMWADSIZE,   0 },
    { "doom2.wad",    COMPLEVEL_DOOM,          commercial, doom2,     SAVEGAMENAME_DOOM2,     DOOM2WADSIZE,        0 },
    { "plutonia.wad", COMPLEVEL_FINAL_DOOM,    commercial, pack_plut, SAVEGAMENAME_PLUT,      PLUTONIAWADSIZE1,    PLUTONIAWADSIZE2 },
    { "tnt.wad",      COMPLEVEL_FINAL_DOOM,    commercial, pack_tnt,  SAVEGAMENAME_TNT,       TNTWADSIZE1,         TNTWADSIZE2 },
    { "freedm1.wad",  COMPLEVEL_ULTIMATE_DOOM, retail,     doom,      SAVEGAMENAME_FREEDOOM1,  0,                  0 },
    { "freedm2.wad",  COMPLEVEL_DOOM,          commercial, doom2,     SAVEGAMENAME_FREEDOOM2,  0,                  0 }
};

// Selection menu values start at 49 and match the table order.
void LoadIWAD(int selection)
{
    int i = selection - 49;

    if (i < 0 || i >= NUMIWADS)
        I_Error(1);

    if (iwadfile == NULL)
        iwadfile = iwads[i].name;

    if (access(iwadfile, R_OK))
        I_Error(1);

    complevel = iwads[i].complevel;
    gamemode = iwads[i].gamemode;
    gamemission = iwads[i].gamemission;
    strcpy(iwadname, iwads[i].name);
    strcpy(savegamename, iwads[i].savegamename);

    if (iwads[i].size1)
        D_CheckFileSize(iwadfile, iwads[i].size1, iwads[i].size2);

    D_AddFile(iwadfile);
}

void LoadExternalIWAD(void)
{
    int i;

    if (access(iwadfile, R_OK))
        I_Error(1);

    for (i = 0; i < NUMIWADS; i++)
    {
        if (!strcmp(iwadname, iwads[i].name))
        {
            LoadIWAD(49 + i);
            return;
        }
    }

    // Unknown IWAD
    if (M_CheckParm("-complevel") && M_CheckParm("-gamemode") &&
        M_CheckParm("-gamemission"))
    {
        D_AddFile(iwadfile);
        return;
    }

    I_Error(34, iwadfile);
}

static const char *gamemodenames[] =
{
    "shareware", "registered", "commercial", "retail"
};

static const char *gamemissionnames[] =
{
    "doom", "doom2", "tnt", "plutonia"
};

static int ParseEnumValue(const char *value, const char **names, int count)
{
    int i;
    long number;
    char *end;

    number = strtol(value, &end, 10);
    if (end != value && *end == '\0' && number >= 0 && number < count)
        return (int)number;

    for (i = 0; i < count; i++)
    {
        if (!strcasecmp(value, names[i]))
            return i;
    }

    return -1;
}

//
// IdentifyVersion
// Checks availability of IWAD files by name,
// to determine whether registered/commercial features
// should be executed (notably loading PWAD's).
//
void IdentifyVersion(void)
{
    int i;
    int selection = -1;
    int num_wads = 0;

    if (iwadfile != NULL)
    {
        LoadExternalIWAD();
        return;
    }

    printf(I_LoadTextProgram(9));

    for (i = 0; i < NUMIWADS; i++)
    {
        if (!access(iwads[i].name, R_OK))
        {
            printf(I_LoadTextProgram(1 + i));
            selection = 49 + i;
            num_wads++;
        }
    }

    if (num_wads > 1)
    {
        printf(I_LoadTextProgram(10));
        fflush(stdout);
        selection = getch();
        printf("%c\n", selection);
        fflush(stdout);
    }

    if (selection == 27)
    {
        I_Error(0);
    }

    LoadIWAD(selection);
}

#if defined(MODE_CGA512)
unsigned char SelectIBMCGA(void)
{
    int selection = -1;

    printf("\nWhich IBM CGA model do you have:\n\n");
    printf("     1. Old model\n");
    printf("     2. New model\n");

    fflush(stdout);
    selection = getch();

    switch (selection)
    {
    case 49:
        return CGA_OLD;
    case 50:
        return CGA_NEW;
    default:
        I_Error(5);
    }
}
#endif

char demofile[13];

int D_FileGetFirstInteger(const char *filename)
{
    char buffer[1024];
    int firstInteger = -1;

    FILE *file = fopen(filename, "r");

    if (file == NULL)
        return -1;

    if (fgets(buffer, sizeof(buffer), file) != NULL)
    {
        if (sscanf(buffer, "%u", &firstInteger) != 1)
        {
            firstInteger = -1;
        }
    }

    fclose(file);
    return firstInteger;
}

void D_GetListBenchFiles(void)
{
    struct find_t ffblk;
    char search[20];
    unsigned int count = 0;

    // Get count
    if (_dos_findfirst("BENCH\\*.BNC", _A_ARCH, &ffblk) == 0)
    {
        do
        {
            count++;
        } while (_dos_findnext(&ffblk) == 0);
    }

    // Reserve memory for pointers
    benchmark_files_num = count;
    benchmark_files = Z_MallocUnowned(count * sizeof(char *), PU_STATIC);

    count = 0;

    // Read files
    if (_dos_findfirst("BENCH\\*.BNC", _A_ARCH, &ffblk) == 0)
    {
        do
        {
            if (!(ffblk.attrib & _A_SUBDIR))
            {
                strcpy(search, "BENCH\\");
                strcat(search, ffblk.name);
                benchmark_files[count] = Z_MallocUnowned(20 * sizeof(char), PU_STATIC);
                strcpy(benchmark_files[count], search);
                count++;
            }
        } while (_dos_findnext(&ffblk) == 0);
    }
}

//
// D_DoomMain
//
void D_DoomMain(void)
{
    int p;
    union REGS regs;

    I_GetCPU();

    I_GetProgFilePositionCache();

    printf(I_LoadTextProgram(0), FD_MODE_NAME);

    p = M_CheckParm("-limitram");
    if (p)
    {
        if (p < myargc - 1)
        {
            limitram = atoi(myargv[p + 1]);
        }
    }

    p = M_CheckParm("-freeram");
    if (p)
    {
        if (p < myargc - 1)
        {
            freeram = atoi(myargv[p + 1]);
        }
    }

    Z_Init();

    p = M_CheckParm("-iwad");
    if (p)
    {
        if (p < myargc - 1)
        {
            char *src = myargv[p + 1];
            char *dest;
            char *basename;
            int length;

            iwadfile = Z_Malloc(strlen(src) + 1, PU_STATIC, NULL);
            dest = iwadfile;
            basename = iwadfile;

            while (*src != '\0')
            {
                if (*src == '\\' || *src == '/')
                    basename = dest + 1;
                *dest++ = tolower((unsigned char)*src);
                src++;
            }
            *dest = '\0';

            // Extract the plain file name (already lowercased), used for
            // version detection and the derived level names and tint map
            // cache files.
            length = 0;
            while (*basename != '\0' && length < (int)sizeof(iwadname) - 1)
                iwadname[length++] = *basename++;
            iwadname[length] = '\0';

            if (iwadname[0] == '\0')
                I_Error(1);
        }
        else
        {
            I_Error(1);
        }
    }

    IdentifyVersion();

    G_GetLevelsFileName();

#if defined(MODE_CGA512)
    CGAmodel = SelectIBMCGA();
#endif

    if ((p = M_CheckParm("-complevel")))
    {
        int v;

        if (p >= myargc - 1)
            I_Error(33);

        v = atoi(myargv[p + 1]);
        if (v != COMPLEVEL_DOOM &&
            v != COMPLEVEL_ULTIMATE_DOOM &&
            v != COMPLEVEL_FINAL_DOOM)
            I_Error(33);

        complevel = (unsigned char)v;
    }

    // Overrides for the game mode / mission detected from the IWAD.
    // Useful for custom IWADs that are not in the built-in table.
    // Both accept a number (see gamemode_t / gamemission_t in doomdef.h)
    // or a name: -gamemode registered -gamemission doom2
    if ((p = M_CheckParm("-gamemode")))
    {
        int v;

        if (p >= myargc - 1)
            I_Error(31);

        v = ParseEnumValue(myargv[p + 1], gamemodenames,
                           sizeof(gamemodenames) / sizeof(gamemodenames[0]));
        if (v < 0)
            I_Error(31);

        gamemode = (gamemode_t)v;
    }

    if ((p = M_CheckParm("-gamemission")))
    {
        int v;

        if (p >= myargc - 1)
            I_Error(32);

        v = ParseEnumValue(myargv[p + 1], gamemissionnames,
                           sizeof(gamemissionnames) / sizeof(gamemissionnames[0]));
        if (v < 0)
            I_Error(32);

        gamemission = (gamemission_t)v;
    }

#if defined(MODE_SIGMA) || defined(MODE_PCP) || defined(MODE_CGA16) || defined(MODE_EGA) || defined(MODE_CGA_AFH) || defined(MODE_INCOLOR)
    D_AddFile("mode16.wad");
#endif

#if defined(MODE_CVB)
    D_AddFile("modecvbs.wad");
#endif

#if defined(MODE_T8025) || defined(MODE_T8050) || defined(MODE_T8043) || defined(MODE_T4025) || defined(MODE_T4050) || defined(MODE_COLOR_MDA)
    D_AddFile("modetxt.wad");
#endif

#if defined(MODE_MDA) || defined(MODE_VT100)
    D_AddFile("modemda.wad");
#endif

#if defined(MODE_CGA_BW) || defined(MODE_HERC)
    D_AddFile("modebw.wad");
#endif

#if defined(MODE_CGA)
    D_AddFile("mode4.wad");
#endif

#if defined(MODE_Y_HALF) || defined(MODE_CGA_AFH)
    D_AddFile("fonth.wad");
#endif

    setvbuf(stdout, NULL, _IONBF, 0);
    modifiedgame = false;

    respawnparm = M_CheckParm("-respawn");
    fastparm = M_CheckParm("-fast");

    forceHighDetail = M_CheckParm("-high");
    forceLowDetail = M_CheckParm("-low");
    forcePotatoDetail = M_CheckParm("-potato");

#if defined(TEXT_MODE)
    CGAcard = M_CheckParm("-cga");
#endif

#if defined(MODE_CGA)
    CGApalette1 = M_CheckParm("-palette1");
#endif

#if defined(MODE_CGA16) || defined(MODE_CGA_AFH)
    snowfix = M_CheckParm("-snow");
#endif

#if defined(MODE_VBE2) || defined(MODE_VBE2_DIRECT)
    if (M_CheckParm("-8bpp"))
        forceVesaBitsPerPixel = 8;
    else if (M_CheckParm("-15bpp"))
        forceVesaBitsPerPixel = 15;
    else if (M_CheckParm("-16bpp"))
        forceVesaBitsPerPixel = 16;
    else if (M_CheckParm("-24bpp"))
        forceVesaBitsPerPixel = 24;
    else if (M_CheckParm("-32bpp"))
        forceVesaBitsPerPixel = 32;

    forceVesaNonLinear = M_CheckParm("-noLFB");

    if ((p = M_CheckParm("-scale")))
    {
        vesaScaleOutput = 1;
        vesaScaleOutputWidth = atoi(myargv[p + 1]);
        vesaScaleOutputHeight = atoi(myargv[p + 2]);
    }

#endif

#ifdef SUPPORTS_HERCULES_AUTOMAP
    HERCmap = M_CheckParm("-hercmap");
#endif

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(MODE_13H) || defined(MODE_VBE2) || defined(MODE_VBE2_DIRECT)
    VGADACfix = M_CheckParm("-fixDAC");
#endif

#if defined(TEXT_MODE)
    videoPageFix = M_CheckParm("-pagefix");
#endif

#if defined(MODE_VT100)
    // The serial terminal is always active in this mode.
    // -term [port] [baud] can override port (default COM1) and baud (default 38400).
    term_enabled = true;
    term_port = 0x3F8;
    term_baud = 38400;

    if ((p = M_CheckParm("-term")))
    {
        // Optional: port override (-term 0x2F8)
        if (p < myargc - 1 && myargv[p + 1][0] != '-')
        {
            term_port = (int)strtol(myargv[p + 1], NULL, 16);
            p++;
        }
        // Optional: baud rate override (-term 0x3F8 9600)
        if (p < myargc - 1 && myargv[p + 1][0] != '-')
        {
            term_baud = atoi(myargv[p + 1]);
        }
    }
#endif

    ignoreSoundChecks = M_CheckParm("-forceSound");

    reverseStereo = M_CheckParm("-reverseStereo");

    export = M_CheckParm("-export");

    xtCompat = M_CheckParm("-xt");

    benchmark_advanced = M_CheckParm("-advanced");

    p = M_CheckParm("-benchmark");

    if (p)
    {
        benchmark = true;
        benchmark_commandline = true;
        export = 1;

        sprintf(demofile, "%s", myargv[p + 2]);
        D_AddFile(demofile);

        if (!strcmp(myargv[p + 1], "file"))
        {
            benchmark_total = D_FileGetFirstInteger(myargv[p + 3]);
            benchmark_type = 1;
            sprintf(benchmark_file, "%s", myargv[p + 3]);
        }
        if (!strcmp(myargv[p + 1], "single"))
            benchmark_type = 0;
    }

    disableDemo = M_CheckParm("-disabledemo");

    p = M_CheckParm("-sbk");
    if (p)
    {
        memset(sbkfile, 0, sizeof(sbkfile));
        sprintf(sbkfile, "%s", myargv[p + 1]);
    }

    switch (gamemode)
    {
    case retail:
        sprintf(title, I_LoadTextProgram(12));
        break;
    case shareware:
        sprintf(title, I_LoadTextProgram(13));
        break;
    case registered:
        sprintf(title, I_LoadTextProgram(14));
        break;
    case commercial:
        switch (gamemission)
        {
        case doom2:
            sprintf(title, I_LoadTextProgram(15));
            break;
        case pack_plut:
            sprintf(title, I_LoadTextProgram(16));
            break;
        case pack_tnt:
            sprintf(title, I_LoadTextProgram(17));
            break;
        }
        break;
    }

    regs.w.ax = 3;
    int386(0x10, &regs, &regs);
    if (complevel >= COMPLEVEL_ULTIMATE_DOOM)
        D_DrawTitle(8);
    else
        D_DrawTitle(4);

    printf(I_LoadTextProgram(0), FD_MODE_NAME);
    printf(I_LoadTextProgram(18), I_GetCPUModel());
    if (hasFPU)
        printf(I_LoadTextProgram(196));
    if (hasMMX)
        printf(I_LoadTextProgram(197));
    if (hasSSE)
        printf(I_LoadTextProgram(233));
    if (hasSSE2)
        printf(I_LoadTextProgram(234));
    if (hasFPU || hasMMX || hasSSE || hasSSE2)
        printf("\n");

#if DEBUG_ENABLED == 1
    printf(I_LoadTextProgram(19));
    I_DebugInit();
#endif
    printf(I_LoadTextProgram(20));

    p = M_CheckParm("-file");
    if (p)
    {
        // the parms after p are wadfile/lump names,
        // until end of parms or another - preceded parm
        modifiedgame = true; // homebrew levels
        while (++p != myargc && myargv[p][0] != '-')
            D_AddFile(myargv[p]);
    }

    p = M_CheckParm("-playdemo");

    if (!p)
        p = M_CheckParm("-timedemo");

    if (p && p < myargc - 1)
    {
        sprintf(demofile, "%s.lmp", myargv[p + 1]);
        D_AddFile(demofile);
        printf("Playing demo %s.lmp\n", myargv[p + 1]);
    }

    // get skill / episode / map from parms
    startskill = sk_medium;
    startepisode = 1;
    startmap = 1;
    autostart = 0;

    p = M_CheckParm("-skill");
    if (p && p < myargc - 1)
    {
        startskill = myargv[p + 1][0] - '1';
        autostart = 1;
    }

    p = M_CheckParm("-episode");
    if (p && p < myargc - 1)
    {
        startepisode = myargv[p + 1][0] - '0';
        startmap = 1;
        autostart = 1;
    }

    p = M_CheckParm("-warp");
    if (p && p < myargc - 1)
    {
        if (gamemode == commercial)
            startmap = atoi(myargv[p + 1]);
        else
        {
            startepisode = myargv[p + 1][0] - '0';
            startmap = myargv[p + 2][0] - '0';
        }
        autostart = 1;
    }

    printf(I_LoadTextProgram(21));
    M_LoadDefaults(); // load before initing other systems

    if ((p = M_CheckParm("-size")))
    {
        if (p < myargc - 1)
            forceScreenSize = atoi(myargv[p + 1]);
        if (forceScreenSize < 3)
            forceScreenSize = 3;
        else if (forceScreenSize > 12)
            forceScreenSize = 12;

        screenblocks = forceScreenSize;
    }

    M_CheckParmOptionalValue("-spanRows", &visplaneRender, VISPLANES_NORMAL_ROWS);
    M_CheckParmOptionalValue("-flatSpan", &visplaneRender, VISPLANES_FLAT);
    M_CheckParmOptionalValue("-flatterSpan", &visplaneRender, VISPLANES_FLATTER);
    M_CheckParmOptionalValue("-flatWall", &wallRender, WALL_FLAT);
    M_CheckParmOptionalValue("-flatterWall", &wallRender, WALL_FLATTER);
    M_CheckParmOptionalValue("-flatWallRows", &wallRender, WALL_FLAT_ROWS);
    M_CheckParmOptionalValue("-flatterWallRows", &wallRender, WALL_FLATTER_ROWS);
    M_CheckParmOptionalValue("-quadWall", &wallRender, WALL_NORMAL_QUAD);
    M_CheckParmOptionalValue("-planarWall", &wallRender, WALL_FULL_PLANAR);
    M_CheckParmOptionalValue("-flatSprite", &spriteRender, SPRITE_FLAT);
    M_CheckParmOptionalValue("-flatterSprites", &spriteRender, SPRITE_FLATTER);
    M_CheckParmOptionalValue("-quadSprite", &spriteRender, SPRITE_NORMAL_QUAD);
    M_CheckParmOptionalValue("-planarSprite", &spriteRender, SPRITE_FULL_PLANAR);
    M_CheckParmOptionalValue("-flatPSprite", &pspriteRender, PSPRITE_FLAT);
    M_CheckParmOptionalValue("-flatterPSprites", &pspriteRender, PSPRITE_FLATTER);
    M_CheckParmOptionalValue("-planarPSprite", &pspriteRender, PSPRITE_FULL_PLANAR);
    M_CheckParmOptionalValue("-flatSky", &skyRender, SKY_FLAT);
    M_CheckParmOptionalValue("-flatSkyRows", &skyRender, SKY_FLAT_ROWS);
    M_CheckParmOptionalValue("-quadSky", &skyRender, SKY_FULL_QUAD);
    M_CheckParmOptionalValue("-planarSky", &skyRender, SKY_FULL_PLANAR);
    M_CheckParmOptionalValue("-flatInv", &invisibleRender, INVISIBLE_FLAT);
    M_CheckParmOptionalValue("-flatsaturn", &invisibleRender, INVISIBLE_FLAT_SATURN);
    M_CheckParmOptionalValue("-saturn", &invisibleRender, INVISIBLE_SATURN);
    M_CheckParmOptionalValue("-translucent", &invisibleRender, INVISIBLE_TRANSLUCENT);
    M_CheckParmOptionalValue("-umc486", &selectedCPU, UMC_GREEN_486);
    M_CheckParmOptionalValue("-i486", &selectedCPU, INTEL_486);
    M_CheckParmOptionalValue("-cy386", &selectedCPU, CYRIX_386DLC);
    M_CheckParmOptionalValue("-cy486", &selectedCPU, CYRIX_486);
    M_CheckParmOptionalValue("-386dx", &selectedCPU, INTEL_386DX);
    M_CheckParmOptionalValue("-386sx", &selectedCPU, INTEL_386SX);
    M_CheckParmOptionalValue("-cy5x86", &selectedCPU, CYRIX_5X86);
    M_CheckParmOptionalValue("-cy6x86", &selectedCPU, CYRIX_6X86);
    M_CheckParmOptionalValue("-cy6x86mx", &selectedCPU, CYRIX_6X86MX);
    M_CheckParmOptionalValue("-k5", &selectedCPU, AMD_K5);
    M_CheckParmOptionalValue("-k6", &selectedCPU, AMD_K6);
    M_CheckParmOptionalValue("-pentium", &selectedCPU, INTEL_PENTIUM_P5_P54C);
    M_CheckParmOptionalValue("-pentiumP54CS", &selectedCPU, INTEL_PENTIUM_P54CS);
    M_CheckParmOptionalValue("-pentiumMMX", &selectedCPU, INTEL_PENTIUM_MMX);
    M_CheckParmOptionalValue("-pentiumII", &selectedCPU, INTEL_PENTIUM_II);
    M_CheckParmOptionalValue("-mp6", &selectedCPU, RISE_MP6);
    M_CheckParmOptionalValue("-winchip", &selectedCPU, IDT_WINCHIP);
    M_CheckParmOptionalValue("-fps", &showFPS, SCREEN_FPS);
    M_CheckParmOptionalValue("-debugCard2", &showFPS, DEBUG_CARD_2D_FPS);
    M_CheckParmOptionalValue("-debugCard4", &showFPS, DEBUG_CARD_4D_FPS);
    M_CheckParmOptional("-mono", &monoSound);
    M_CheckParmOptional("-near", &nearSprites);
    M_CheckParmOptional("-nomelt", &noMelt);
    M_CheckParmOptional("-slowbus", &busSpeed);
    M_CheckParmOptional("-vsync", &waitVsync);
    M_CheckParmOptional("-uncapped", &uncappedFPS);
    M_CheckParmDisable("-defSpan", &visplaneRender);
    M_CheckParmDisable("-defWall", &wallRender);
    M_CheckParmDisable("-defSprite", &spriteRender);
    M_CheckParmDisable("-defPSprite", &pspriteRender);
    M_CheckParmDisable("-defSky", &skyRender);
    M_CheckParmDisable("-defInv", &invisibleRender);
    M_CheckParmDisable("-far", &nearSprites);
    M_CheckParmDisable("-stereo", &monoSound);
    M_CheckParmDisable("-melt", &noMelt);
    M_CheckParmDisable("-fastbus", &busSpeed);
    M_CheckParmDisable("-novsync", &waitVsync);
    M_CheckParmDisable("-capped", &uncappedFPS);
    M_CheckParmDisable("-nofps", &showFPS);
    M_CheckParmOptional("-preload", &preload);

#if defined(MODE_T8025) || defined(MODE_T8050) || defined(MODE_T8043) || defined(MODE_T4025) || defined(MODE_T4050) || defined(MODE_MDA) || defined(MODE_VT100) || defined(MODE_COLOR_MDA)
    noMelt = 1;
#endif

    /* the option of the full planar of the walls of them and of the sprites and of the
       player sprites and of the full quad and of the full planar of the sky of the modes
       planar of VGA only being, of the file of the config of it or of the command line of
       it of the modes of the other of them of setting of it being, of the renderers of the
       normal of them of the mode of it of taking, of the columns kept of none of the
       renderers of the columns of the other of them of being */
#if !(defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF))
    if (wallRender == WALL_FULL_PLANAR)
        wallRender = WALL_NORMAL;
    if (spriteRender == SPRITE_FULL_PLANAR)
        spriteRender = SPRITE_NORMAL;
    if (pspriteRender == PSPRITE_FULL_PLANAR)
        pspriteRender = PSPRITE_NORMAL;
    if (skyRender == SKY_FULL_QUAD || skyRender == SKY_FULL_PLANAR)
        skyRender = SKY_FULL;
#endif

    // Get benchmark files
    D_GetListBenchFiles();

    printf(I_LoadTextProgram(22));
    W_InitMultipleFiles(wadfiles);

    // Preload WAD lumps if requested
    if (preload) {
        W_PreloadAllLumps();
    }

    printf(I_LoadTextProgram(23));
    M_Init();

    printf(I_LoadTextProgram(24));
    R_Init();

    printf(I_LoadTextProgram(25));
    P_Init();

    printf(I_LoadTextProgram(26));
    I_Init();

    printf(I_LoadTextProgram(27));
    S_Init(sfxVolume * 8, musicVolume * 17);

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    printf(I_LoadTextProgram(28));
    HU_Init();
#endif

#if defined(MODE_X) || defined(MODE_Y) || defined(MODE_Y_HALF) || defined(USE_BACKBUFFER) || defined(MODE_VBE2_DIRECT)
    printf(I_LoadTextProgram(29));
    ST_Init();
#endif

    // start the apropriate game based on parms
    p = M_CheckParm("-record");

    if (p && p < myargc - 1)
    {
        G_RecordDemo(myargv[p + 1]);
        autostart = 1;
    }

    p = M_CheckParm("-playdemo");
    if (p && p < myargc - 1)
    {
        singledemo = 1; // quit after one demo
        G_DeferedPlayDemo(myargv[p + 1]);
        D_DoomLoop(); // never returns
    }

    p = M_CheckParm("-timedemo");
    if (p && p < myargc - 1)
    {
        G_TimeDemo(myargv[p + 1]);
        D_DoomLoop(); // never returns
    }

    p = M_CheckParm("-benchmark");
    if (p)
    {
        D_StartTitle();
        M_BenchmarkRunDemo();

        if (benchmark_advanced)
            D_DoomLoopBenchmark();
        else
            D_DoomLoop();
    }

    p = M_CheckParm("-loadgame");
    if (p && p < myargc - 1)
    {
        sprintf(demofile, savegamename, atoi(myargv[p + 1]));
        G_LoadGame(demofile);
    }

    if (gameaction != ga_loadgame)
    {
        if (autostart)
            G_InitNew(startskill, startepisode, startmap);
        else
            D_StartTitle(); // start up intro loop
    }

    D_DoomLoop(); // never returns
}


void D_SetupInterpolation(void)
{
    int i;
    //I_Printf("D_SetupInterpolation: Setting up interpolation.\n");
    for (i = 0; i < numsectors; i++)
    {
      mobj_t *thing;
      sector_t *sector = &sectors[i];
      sector->prevfloorheight = sector->floorheight;
      sector->prevceilingheight = sector->ceilingheight;
      // For each thing in the sector
      for (thing = sector->thinglist; thing; thing = thing->snext)
      {
        thing->prevx = thing->x;
        thing->prevy = thing->y;
        thing->prevz = thing->z;
        // With interpolation, this is only used for player view. There is
        // no smooth animation for rotation of sprites.
        thing->prevangle = thing->angle;
      }
    }
    players.prevviewz = players.viewz;
}
