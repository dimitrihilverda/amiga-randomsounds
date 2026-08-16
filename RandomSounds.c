/*
 * RandomSounds 1.1
 * ----------------
 * Plays a randomly chosen sound file from a folder after a random delay, walks
 * through every file once (shuffle bag) before starting over, and runs hidden -
 * no window, no Shell output.
 *
 * One binary, three tiers, decided at run time:
 *
 *   Kickstart 1.3 (V34)  - random playback of IFF 8SVX, tooltypes and CLI
 *                          options, but no hotkeys and no Exchange (there is no
 *                          commodities.library). Stop it with Break.
 *   Kickstart 2.0 (V37)  - adds the commodity: global hotkeys and Exchange.
 *                          Starting a second copy leaves the running one alone.
 *   Kickstart 3.0 (V39)  - adds datatypes, so WAV/AIFF/... play too if you have
 *                          the matching sound datatype installed.
 *
 * Nothing above V34 is called unless the machine turned out to have it, so the
 * same executable loads and runs everywhere. It is built with kick1-compatible
 * hunks for that reason - see build.sh.
 *
 * Public domain / do what you like with it.
 */

#include <exec/types.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/nodes.h>
#include <exec/ports.h>

#include <dos/dos.h>
#include <dos/dosasl.h>
#include <dos/dosextens.h>

#include <devices/audio.h>
#include <devices/timer.h>

#include <libraries/commodities.h>

#include <workbench/startup.h>
#include <workbench/workbench.h>

#include <intuition/classusr.h>
#include <datatypes/datatypes.h>
#include <datatypes/datatypesclass.h>
#include <datatypes/soundclass.h>

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/commodities.h>
#ifndef NO_DATATYPES
#include <proto/datatypes.h>
#endif

/* BeginIO() is an amiga.lib stub; everything else here is called by hand. */
#include <clib/alib_protos.h>

#include <string.h>

/* ------------------------------------------------------------------ */
/* Tunables                                                            */
/* ------------------------------------------------------------------ */

#define PROGNAME      "RandomSounds"
#define PROGTITLE     "RandomSounds 1.1"
#define PROGDESCR     "Plays random sounds from a folder at random intervals"

#define EVT_QUIT      1L
#define EVT_NEXT      2L

#define MAXPATH       512
#define MAXPAT        256
#define MAXCLIARGS    32
#define MAXCHUNK      131068UL      /* audio.device DMA limit, kept even */
#define CLOCK_PAL     3546895UL
#define CLOCK_NTSC    3579545UL
#define MINPERIOD     124
#define MAXPERIOD     65535

/* ------------------------------------------------------------------ */
/* Library bases                                                       */
/* ------------------------------------------------------------------ */

extern struct ExecBase   *SysBase;
extern struct DosLibrary *DOSBase;

struct Library *IconBase      = NULL;
struct Library *CxBase        = NULL;     /* NULL below Kickstart 2.0 */
#ifndef NO_DATATYPES
struct Library *DataTypesBase = NULL;     /* NULL below Kickstart 3.0 */
#endif

static UWORD gExecVer = 0;
static UWORD gDosVer  = 0;

/* ------------------------------------------------------------------ */
/* Globals                                                             */
/* ------------------------------------------------------------------ */

static struct MsgPort     *gCxPort     = NULL;
static CxObj              *gBroker     = NULL;
static ULONG               gCxSig      = 0;

static struct MsgPort     *gTimerPort  = NULL;
static struct timerequest *gTimerReq   = NULL;
static BOOL                gTimerOpen  = FALSE;
static ULONG               gTimerSig   = 0;

static struct MsgPort     *gAudPort    = NULL;
static struct IOAudio     *gAudOpenReq = NULL;   /* OpenDevice/CloseDevice only */
static BOOL                gAudOpen    = FALSE;
static struct IOAudio     *gW[4]       = { NULL, NULL, NULL, NULL };
static UBYTE               gChan[2]    = { 0, 0 };
static int                 gNumChans   = 0;      /* 1 (mono) or 2 (L+R) */

static BOOL  gQuit     = FALSE;
static BOOL  gTrigger  = FALSE;   /* "play one right now" (NEXTKEY)   */
static BOOL  gAbortSnd = FALSE;   /* stop the sound currently playing */
static BOOL  gDisabled = FALSE;   /* disabled from Exchange           */

static ULONG gRng      = 0;

/* options ---------------------------------------------------------- */

static char   gDir[MAXPATH]  = "Sounds";
static char   gPatTok[600];             /* tokenised AmigaDOS pattern (V37+) */
static char   gPatSimple[MAXPAT];       /* '*'/'?' pattern for older systems */
static BOOL   gDosPat        = FALSE;
static ULONG  gMinDelay      = 60;
static ULONG  gMaxDelay      = 300;
static UWORD  gVolume        = 64;
static BYTE   gPrecedence    = 0;
static BOOL   gPlayAtStart   = FALSE;
static STRPTR gLogFile       = NULL;
static BOOL   gLogOn         = FALSE;

/* ------------------------------------------------------------------ */
/* Memory, ports and I/O requests, done by hand so 1.3 is happy        */
/* ------------------------------------------------------------------ */

/* AllocVec() is V36+, so keep our own size header. Two longwords, which also
 * keeps AllocMem's 8-byte alignment (Chip sample buffers need even, FileInfoBlock
 * needs longword). */
static APTR MemAlloc(ULONG size, ULONG flags)
{
    ULONG *p;
    ULONG  total = size + 8;

    p = (ULONG *)AllocMem(total, flags);
    if (!p) return NULL;
    p[0] = total;
    return (APTR)(p + 2);
}

static void MemFree(APTR m)
{
    ULONG *p;

    if (!m) return;
    p = ((ULONG *)m) - 2;
    FreeMem((APTR)p, p[0]);
}

static struct MsgPort *MakePort(void)
{
    struct MsgPort *p;
    BYTE            sig;

    sig = AllocSignal(-1);
    if (sig < 0) return NULL;

    p = (struct MsgPort *)MemAlloc(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
    if (!p) { FreeSignal(sig); return NULL; }

    p->mp_Node.ln_Type = NT_MSGPORT;
    p->mp_Flags        = PA_SIGNAL;
    p->mp_SigBit       = sig;
    p->mp_SigTask      = (struct Task *)FindTask(NULL);

    /* NewList() by hand - it lives in amiga.lib on some SDKs. */
    p->mp_MsgList.lh_Head     = (struct Node *)&p->mp_MsgList.lh_Tail;
    p->mp_MsgList.lh_Tail     = NULL;
    p->mp_MsgList.lh_TailPred = (struct Node *)&p->mp_MsgList.lh_Head;
    p->mp_MsgList.lh_Type     = NT_MESSAGE;

    return p;
}

static void KillPort(struct MsgPort *p)
{
    if (!p) return;
    FreeSignal((LONG)p->mp_SigBit);
    MemFree(p);
}

static APTR MakeIOReq(struct MsgPort *port, ULONG size)
{
    struct IORequest *io;

    if (!port) return NULL;
    io = (struct IORequest *)MemAlloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!io) return NULL;

    io->io_Message.mn_Node.ln_Type = NT_MESSAGE;
    io->io_Message.mn_Length       = (UWORD)size;
    io->io_Message.mn_ReplyPort    = port;
    return (APTR)io;
}

#define KillIOReq(io) MemFree(io)

/* ------------------------------------------------------------------ */
/* Tiny string helpers                                                 */
/* ------------------------------------------------------------------ */

static char UpCh(char c)
{
    if (c >= 'a' && c <= 'z') return (char)(c - 'a' + 'A');
    return c;
}

static BOOL StrniEq(const char *a, const char *b, ULONG n)
{
    while (n--) {
        if (UpCh(*a) != UpCh(*b)) return FALSE;
        if (!*a) return TRUE;
        a++; b++;
    }
    return TRUE;
}

static void StrCopy(char *dst, const char *src, ULONG max)
{
    ULONG i = 0;

    if (!max) return;
    while (src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
}

/* AddPart() is V36+. */
static void JoinPath(char *dst, const char *dir, const char *name, ULONG max)
{
    ULONG l;

    StrCopy(dst, dir, max);
    l = strlen(dst);
    if (l && dst[l - 1] != ':' && dst[l - 1] != '/' && l < max - 1) {
        dst[l++] = '/';
        dst[l]   = '\0';
    }
    StrCopy(dst + l, name, max - l);
}

/* '*' and '?' matcher for systems without MatchPatternNoCase(). */
static BOOL WildMatch(const char *pat, const char *str)
{
    const char *star = NULL, *retry = NULL;

    while (*str) {
        if (*pat == '?') { pat++; str++; continue; }
        if (*pat == '*') { star = pat++; retry = str; continue; }
        if (*pat && UpCh(*pat) == UpCh(*str)) { pat++; str++; continue; }
        if (star) { pat = star + 1; str = ++retry; continue; }
        return FALSE;
    }
    while (*pat == '*') pat++;
    return (BOOL)(*pat == '\0');
}

/* Turn an AmigaDOS-ish pattern into one WildMatch understands: "#?" -> "*". */
static void SimplifyPattern(const char *src, char *dst, ULONG max)
{
    ULONG i = 0;

    while (*src && i < max - 1) {
        if (src[0] == '#' && src[1] == '?') { dst[i++] = '*'; src += 2; continue; }
        dst[i++] = *src++;
    }
    dst[i] = '\0';
}

/* ------------------------------------------------------------------ */
/* Logging (Write() only - FPuts/VFPrintf are V36+)                    */
/* ------------------------------------------------------------------ */

static char  gLB[300];
static UWORD gLBn = 0;

static void LBs(const char *s)
{
    if (!gLogOn) return;
    while (s && *s && gLBn < sizeof(gLB) - 2) gLB[gLBn++] = *s++;
}

static void LBn(LONG v)
{
    char  t[12];
    int   i = 0;
    ULONG u;

    if (!gLogOn) return;
    if (v < 0) { LBs("-"); u = (ULONG)(-v); } else u = (ULONG)v;
    if (!u) t[i++] = '0';
    while (u) { t[i++] = (char)('0' + (u % 10)); u /= 10; }
    while (i > 0) { i--; if (gLBn < sizeof(gLB) - 2) gLB[gLBn++] = t[i]; }
}

static void LBend(void)
{
    BPTR fh;

    if (!gLogOn) { gLBn = 0; return; }
    gLB[gLBn++] = '\n';

    fh = Open((STRPTR)gLogFile, MODE_READWRITE);
    if (fh) {
        Seek(fh, 0, OFFSET_END);
        Write(fh, gLB, (LONG)gLBn);
        Close(fh);
    }
    gLBn = 0;
}

static void Log2(const char *a, const char *b)
{
    if (!gLogOn) return;
    LBs(a); LBs(b); LBend();
}

/* ------------------------------------------------------------------ */
/* Options: CLI "NAME=VALUE" arguments or Workbench tooltypes          */
/* ------------------------------------------------------------------ */

static STRPTR             gCli[MAXCLIARGS];
static int                gCliN     = 0;
static struct DiskObject *gDiskObj  = NULL;
static STRPTR            *gToolTypes = NULL;

static void ArgsInit(int argc, char **argv)
{
    if (argc > 0) {
        int i;
        for (i = 1; i < argc && gCliN < MAXCLIARGS; i++) gCli[gCliN++] = (STRPTR)argv[i];
        return;
    }

    /* Started from Workbench: argv is the WBStartup message. */
    if (argv && IconBase) {
        struct WBStartup *wbs = (struct WBStartup *)argv;

        if (wbs->sm_ArgList && wbs->sm_NumArgs > 0) {
            BPTR old = CurrentDir(wbs->sm_ArgList[0].wa_Lock);
            gDiskObj = GetDiskObject((STRPTR)wbs->sm_ArgList[0].wa_Name);
            CurrentDir(old);
            if (gDiskObj) gToolTypes = (STRPTR *)gDiskObj->do_ToolTypes;
        }
    }
}

static void ArgsDone(void)
{
    if (gDiskObj) { FreeDiskObject(gDiskObj); gDiskObj = NULL; }
    gToolTypes = NULL;
}

static STRPTR ArgStr(const char *name, const char *def)
{
    ULONG l = strlen(name);
    int   i;

    if (gToolTypes) {
        UBYTE *v = FindToolType((const STRPTR *)gToolTypes, (STRPTR)name);
        if (v) return (STRPTR)v;
    }
    for (i = 0; i < gCliN; i++) {
        if (StrniEq((char *)gCli[i], name, l) && gCli[i][l] == '=')
            return (STRPTR)(gCli[i] + l + 1);
    }
    return (STRPTR)def;
}

static LONG ArgNum(const char *name, LONG def)
{
    STRPTR s = ArgStr(name, NULL);
    LONG   v = 0;
    BOOL   neg = FALSE, any = FALSE;

    if (!s) return def;
    while (*s == ' ') s++;
    if (*s == '-') { neg = TRUE; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; any = TRUE; }
    if (!any) return def;
    return neg ? -v : v;
}

static BOOL ArgBool(const char *name, BOOL def)
{
    STRPTR s = ArgStr(name, NULL);

    if (!s) return def;
    return (BOOL)(*s == 'y' || *s == 'Y' || *s == 't' || *s == 'T' || *s == '1');
}

/* ------------------------------------------------------------------ */
/* Random numbers                                                      */
/* ------------------------------------------------------------------ */

static ULONG NextRand(void)
{
    gRng ^= gRng << 13;
    gRng ^= gRng >> 17;
    gRng ^= gRng << 5;
    return gRng;
}

static ULONG RandRange(ULONG n)     /* 0 .. n-1 */
{
    if (n <= 1) return 0;
    return NextRand() % n;
}

static void SeedRand(void)
{
    struct DateStamp ds;

    DateStamp(&ds);
    gRng  = (ULONG)ds.ds_Days * 86400UL
          + (ULONG)ds.ds_Minute * 60UL
          + (ULONG)ds.ds_Tick;
    gRng ^= (ULONG)FindTask(NULL);
    gRng ^= (ULONG)(APTR)&ds;
    gRng ^= 0x9E3779B9UL;
    if (!gRng) gRng = 0x9E3779B9UL;

    NextRand(); NextRand(); NextRand();
}

static ULONG AudioClock(void)
{
    /* 60 Hz vblank => NTSC machine, otherwise assume PAL. */
    return (SysBase->VBlankFrequency >= 59) ? CLOCK_NTSC : CLOCK_PAL;
}

static UWORD PeriodForRate(ULONG rate)
{
    ULONG per;

    if (rate < 1000) rate = 8000;
    per = AudioClock() / rate;
    if (per < MINPERIOD) per = MINPERIOD;
    if (per > MAXPERIOD) per = MAXPERIOD;
    return (UWORD)per;
}

/* ------------------------------------------------------------------ */
/* Commodity messages (only ever reached when CxBase != NULL)          */
/* ------------------------------------------------------------------ */

static void HandleCx(void)
{
    CxMsg *msg;
    ULONG  id, type;

    if (!gCxPort) return;

    while ((msg = (CxMsg *)GetMsg(gCxPort)) != NULL) {
        id   = CxMsgID(msg);
        type = CxMsgType(msg);
        ReplyMsg((struct Message *)msg);

        switch (type) {
        case CXM_IEVENT:
            if (id == EVT_QUIT) {
                gQuit = TRUE;
            } else if (id == EVT_NEXT) {
                gTrigger  = TRUE;   /* cut the waiting short ...       */
                gAbortSnd = TRUE;   /* ... and cut any sound short too */
            }
            break;

        case CXM_COMMAND:
            switch (id) {
            case CXCMD_DISABLE:
                gDisabled = TRUE;
                ActivateCxObj(gBroker, 0L);
                break;
            case CXCMD_ENABLE:
                gDisabled = FALSE;
                ActivateCxObj(gBroker, 1L);
                break;
            case CXCMD_KILL:
                gQuit = TRUE;
                break;
            case CXCMD_UNIQUE:
                /* Somebody launched a second copy. The usual commodity habit is
                 * to take that as "stop", but this program is silent for minutes
                 * at a time, so a puzzled second double-click would leave nothing
                 * running at all. Carry on; the new copy exits by itself. */
                Log2("a second copy was launched; carrying on", NULL);
                break;
            default:
                break;
            }
            break;

        default:
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Audio                                                               */
/* ------------------------------------------------------------------ */

static void CloseAudio(void)
{
    int i;

    for (i = 0; i < 4; i++)
        if (gW[i]) { KillIOReq(gW[i]); gW[i] = NULL; }

    if (gAudOpen) { CloseDevice((struct IORequest *)gAudOpenReq); gAudOpen = FALSE; }
    if (gAudOpenReq) { KillIOReq(gAudOpenReq); gAudOpenReq = NULL; }
    if (gAudPort) { KillPort(gAudPort); gAudPort = NULL; }
    gNumChans = 0;
}

static BOOL OpenAudio(void)
{
    /* Best first: a left+right pair so the sample comes out of both speakers,
     * otherwise any single channel. OpenDevice never waits for channels to free
     * up (see its autodoc), so a busy machine simply makes this fail. */
    static UBYTE combos[] = { 0x03, 0x0C, 0x05, 0x0A, 0x01, 0x02, 0x04, 0x08 };
    ULONG mask;
    int   i, n;

    gAudPort = MakePort();
    if (!gAudPort) return FALSE;

    gAudOpenReq = (struct IOAudio *)MakeIOReq(gAudPort, sizeof(struct IOAudio));
    if (!gAudOpenReq) { CloseAudio(); return FALSE; }

    gAudOpenReq->ioa_Request.io_Message.mn_Node.ln_Pri = gPrecedence;
    gAudOpenReq->ioa_Data   = combos;
    gAudOpenReq->ioa_Length = sizeof(combos);

    if (OpenDevice((STRPTR)AUDIONAME, 0, (struct IORequest *)gAudOpenReq, 0)) {
        CloseAudio();
        return FALSE;
    }
    gAudOpen = TRUE;

    /* OpenDevice put the bitmap of allocated channels in io_Unit. */
    mask = (ULONG)gAudOpenReq->ioa_Request.io_Unit;
    gNumChans = 0;
    for (i = 0; i < 4 && gNumChans < 2; i++)
        if (mask & (1UL << i)) gChan[gNumChans++] = (UBYTE)(1 << i);
    if (!gNumChans) { CloseAudio(); return FALSE; }

    /* One request per channel per buffer half: a CMD_WRITE whose io_Unit has
     * several bits set only writes the lowest-numbered channel. */
    n = gNumChans * 2;
    for (i = 0; i < n; i++) {
        gW[i] = (struct IOAudio *)MakeIOReq(gAudPort, sizeof(struct IOAudio));
        if (!gW[i]) { CloseAudio(); return FALSE; }
        gW[i]->ioa_Request.io_Device = gAudOpenReq->ioa_Request.io_Device;
        gW[i]->ioa_Request.io_Unit   = (struct Unit *)(ULONG)gChan[i % gNumChans];
        gW[i]->ioa_AllocKey          = gAudOpenReq->ioa_AllocKey;
    }
    return TRUE;
}

/*
 * Play an 8 bit signed sample living in Chip RAM. Splits it into DMA sized
 * chunks and keeps the next chunk queued so playback is gapless, while staying
 * responsive to the hotkeys.
 *
 * Every write sets ADIOF_PERVOL: period and volume are ignored without it, and
 * the CMD_WRITE autodoc warns that a write starting straight after another may
 * not even pick up the new data pointer unless the flag is set.
 */
static void PlayBuffer(BYTE *data, ULONG len, UWORD period)
{
    BOOL  busy[4];
    ULONG off = 0;
    ULONG mask;
    LONG  err = 0;
    int   i, slot, c, nch;

    len &= ~1UL;                            /* audio DMA works in words */
    if (!data || len < 2) return;

    if (!OpenAudio()) {
        Log2("      audio channels unavailable, skipped", NULL);
        return;
    }
    nch = gNumChans;

    for (i = 0; i < 4; i++) busy[i] = FALSE;
    mask = (1UL << gAudPort->mp_SigBit) | gCxSig | SIGBREAKF_CTRL_C;

    for (;;) {
        struct Message *m;
        ULONG           sigs;
        BOOL            any;

        /* refill whichever half is free, keeping chunk order intact */
        for (slot = 0; slot < 2; slot++) {
            BOOL free = TRUE;
            for (c = 0; c < nch; c++)
                if (busy[slot * nch + c]) free = FALSE;

            if (free && off < len && !gAbortSnd && !gQuit) {
                ULONG n = len - off;
                if (n > MAXCHUNK) n = MAXCHUNK;

                for (c = 0; c < nch; c++) {
                    struct IOAudio *r = gW[slot * nch + c];

                    r->ioa_Request.io_Command                 = CMD_WRITE;
                    r->ioa_Request.io_Flags                   = ADIOF_PERVOL;
                    r->ioa_Request.io_Message.mn_Node.ln_Type = NT_MESSAGE;
                    r->ioa_Request.io_Message.mn_Node.ln_Pri  = 0;
                    r->ioa_Data   = (UBYTE *)(data + off);
                    r->ioa_Length = n;
                    r->ioa_Period = period;
                    r->ioa_Volume = gVolume;
                    r->ioa_Cycles = 1;
                    BeginIO((struct IORequest *)r);
                    busy[slot * nch + c] = TRUE;
                }
                off += n;
            }
        }

        any = FALSE;
        for (i = 0; i < nch * 2; i++) if (busy[i]) any = TRUE;
        if (!any) break;

        sigs = Wait(mask);

        if (sigs & SIGBREAKF_CTRL_C) gQuit = TRUE;
        if (sigs & gCxSig)           HandleCx();

        if (gQuit || gAbortSnd) {
            for (i = 0; i < nch * 2; i++) {
                if (busy[i]) {
                    AbortIO((struct IORequest *)gW[i]);
                    WaitIO((struct IORequest *)gW[i]);
                    busy[i] = FALSE;
                }
            }
            break;
        }

        while ((m = GetMsg(gAudPort)) != NULL) {
            for (i = 0; i < nch * 2; i++)
                if ((struct Message *)gW[i] == m) {
                    busy[i] = FALSE;
                    if (!err) err = (LONG)gW[i]->ioa_Request.io_Error;
                }
        }
    }

    CloseAudio();

    if (gLogOn) {
        LBs("      "); LBn((LONG)len); LBs(" bytes, period "); LBn((LONG)period);
        LBs(", "); LBn((LONG)nch); LBs(" channel(s)");
        if (err) { LBs(", io_Error "); LBn(err); }
        LBend();
    }
}

/* ------------------------------------------------------------------ */
/* IFF 8SVX loader - the only format that needs no OS help             */
/* ------------------------------------------------------------------ */

static ULONG BE32(const UBYTE *p)
{
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) |
           ((ULONG)p[2] <<  8) |  (ULONG)p[3];
}

static UWORD BE16(const UBYTE *p)
{
    return (UWORD)(((UWORD)p[0] << 8) | (UWORD)p[1]);
}

static BOOL Play8SVX(const char *path)
{
    UBYTE  hdr[12], ck[8], vhdr[20];
    BPTR   fh;
    BYTE  *body     = NULL;
    ULONG  bodyLen  = 0;
    ULONG  rate     = 8000;
    ULONG  oneShot  = 0, repeat = 0;
    UBYTE  octaves  = 1, compress = 0;
    BOOL   haveVhdr = FALSE;

    fh = Open((STRPTR)path, MODE_OLDFILE);
    if (!fh) { Log2("      cannot open ", path); return FALSE; }

    if (Read(fh, hdr, 12) != 12 ||
        memcmp(hdr, "FORM", 4) != 0 || memcmp(hdr + 8, "8SVX", 4) != 0) {
        Close(fh);
        Log2("      not an IFF 8SVX file", NULL);
        return FALSE;
    }

    while (Read(fh, ck, 8) == 8) {
        ULONG size = BE32(ck + 4);
        ULONG skip = (size + 1UL) & ~1UL;

        if (memcmp(ck, "VHDR", 4) == 0 && size >= 20) {
            if (Read(fh, vhdr, 20) != 20) break;
            oneShot  = BE32(vhdr + 0);
            repeat   = BE32(vhdr + 4);
            rate     = (ULONG)BE16(vhdr + 12);
            octaves  = vhdr[14];
            compress = vhdr[15];
            haveVhdr = TRUE;
            if (skip > 20) Seek(fh, (LONG)(skip - 20), OFFSET_CURRENT);
        } else if (memcmp(ck, "BODY", 4) == 0 && size >= 2) {
            body = (BYTE *)MemAlloc(size, MEMF_CHIP);
            if (!body) { Log2("      out of Chip RAM", NULL); break; }
            if ((ULONG)Read(fh, body, (LONG)size) != size) {
                MemFree(body);
                body = NULL;
                break;
            }
            bodyLen = size;
            break;                       /* everything we need is loaded */
        } else {
            if (Seek(fh, (LONG)skip, OFFSET_CURRENT) < 0) break;
        }
    }

    Close(fh);
    if (!body) return FALSE;

    if (compress != 0) {                 /* Fibonacci-delta etc. */
        Log2("      compressed 8SVX not supported", NULL);
        MemFree(body);
        return FALSE;
    }

    /* Multi-octave samples: play the first (lowest) octave only. */
    if (haveVhdr && octaves > 1) {
        ULONG first = oneShot + repeat;
        if (first >= 2 && first <= bodyLen) bodyLen = first;
    }

    Log2("      via built-in 8SVX loader", NULL);
    PlayBuffer(body, bodyLen, PeriodForRate(rate));
    MemFree(body);
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* Play one file: datatypes when we have them, 8SVX otherwise          */
/* ------------------------------------------------------------------ */

static void PlayFile(const char *path)
{
#ifndef NO_DATATYPES
    if (DataTypesBase) {
        Object *o = NewDTObject((APTR)path,
                                DTA_SourceType, DTST_FILE,
                                DTA_GroupID,    GID_SOUND,
                                TAG_END);
        if (!o && gLogOn) {
            LBs("      datatypes: NewDTObject failed, IoErr "); LBn((LONG)IoErr()); LBend();
        }
        if (o) {
            BYTE  *sample = NULL;
            ULONG  slen   = 0;
            ULONG  period = 0;
            ULONG  got;

            got = GetDTAttrs(o,
                             SDTA_Sample,       (ULONG)&sample,
                             SDTA_SampleLength, (ULONG)&slen,
                             SDTA_Period,       (ULONG)&period,
                             TAG_END);

            if (gLogOn && !(sample && slen >= 2)) {
                LBs("      datatypes: got "); LBn((LONG)got);
                LBs(" attrs, sample "); LBn((LONG)(ULONG)sample);
                LBs(", len "); LBn((LONG)slen);
                LBs(", period "); LBn((LONG)period);
                LBend();
            }

            if (sample && slen >= 2) {
                if (period < MINPERIOD || period > MAXPERIOD)
                    period = PeriodForRate(8000);
                Log2("      via datatypes", NULL);
                PlayBuffer(sample, slen, (UWORD)period);
                DisposeDTObject(o);
                return;
            }
            DisposeDTObject(o);
        }
    }
#endif
    Play8SVX(path);
}

/* ------------------------------------------------------------------ */
/* Directory scanning and shuffling                                    */
/* ------------------------------------------------------------------ */

struct SndNode {
    struct SndNode *next;
    char            name[4];        /* over-allocated */
};

static struct SndNode *gListHead = NULL;
static STRPTR         *gFiles    = NULL;
static ULONG           gCount    = 0;
static ULONG           gIndex    = 0;
static char            gLast[MAXPATH] = "";

static void FreeList(void)
{
    struct SndNode *n, *next;

    for (n = gListHead; n; n = next) { next = n->next; MemFree(n); }
    gListHead = NULL;

    if (gFiles) { MemFree(gFiles); gFiles = NULL; }
    gCount = 0;
    gIndex = 0;
}

static BOOL NameMatches(const char *name)
{
    if (gDosPat) return (BOOL)MatchPatternNoCase((STRPTR)gPatTok, (STRPTR)name);
    return WildMatch(gPatSimple, name);
}

static void ScanDir(void)
{
    BPTR                  lock;
    struct FileInfoBlock *fib;
    struct SndNode       *n;
    struct SndNode      **tail = &gListHead;
    ULONG                 cnt  = 0;

    FreeList();

    lock = Lock((STRPTR)gDir, ACCESS_READ);
    if (!lock) { Log2("cannot lock directory: ", gDir); return; }

    /* AllocDosObject() is V36+; AllocMem gives us the longword alignment a
     * FileInfoBlock needs anyway. */
    fib = (struct FileInfoBlock *)MemAlloc(sizeof(struct FileInfoBlock),
                                           MEMF_PUBLIC | MEMF_CLEAR);
    if (!fib) { UnLock(lock); return; }

    if (Examine(lock, fib)) {
        while (ExNext(lock, fib)) {
            ULONG l;

            if (fib->fib_DirEntryType > 0) continue;            /* directory */
            if (!NameMatches((char *)fib->fib_FileName)) continue;

            l = strlen((char *)fib->fib_FileName);
            n = (struct SndNode *)MemAlloc(sizeof(struct SndNode) + l,
                                           MEMF_PUBLIC | MEMF_CLEAR);
            if (!n) break;

            memcpy(n->name, fib->fib_FileName, l + 1);
            n->next = NULL;
            *tail   = n;
            tail    = &n->next;
            cnt++;
        }
    }

    MemFree(fib);
    UnLock(lock);

    if (gLogOn) { LBs("scan: "); LBn((LONG)cnt); LBs(" matching file(s)"); LBend(); }
    if (!cnt) return;

    gFiles = (STRPTR *)MemAlloc(cnt * sizeof(STRPTR), MEMF_PUBLIC | MEMF_CLEAR);
    if (!gFiles) { FreeList(); return; }

    cnt = 0;
    for (n = gListHead; n; n = n->next) gFiles[cnt++] = (STRPTR)n->name;
    gCount = cnt;
    gIndex = 0;
}

static void ShuffleList(void)
{
    ULONG i, j;

    if (gCount < 2) return;

    for (i = gCount - 1; i > 0; i--) {          /* Fisher-Yates */
        STRPTR t;
        j = RandRange(i + 1);
        t = gFiles[i]; gFiles[i] = gFiles[j]; gFiles[j] = t;
    }

    /* Don't replay the last file of the previous round straight away. */
    if (gLast[0] && strcmp((char *)gFiles[0], gLast) == 0) {
        STRPTR t;
        j = 1 + RandRange(gCount - 1);
        t = gFiles[0]; gFiles[0] = gFiles[j]; gFiles[j] = t;
    }
}

/* ------------------------------------------------------------------ */
/* Waiting                                                             */
/* ------------------------------------------------------------------ */

static BOOL WaitDelay(ULONG secs)       /* FALSE => shut down */
{
    ULONG mask;
    BOOL  done = FALSE;

    if (gTrigger) { gTrigger = FALSE; return TRUE; }
    if (!secs) secs = 1;

    gTimerReq->tr_node.io_Command = TR_ADDREQUEST;
    gTimerReq->tr_time.tv_secs    = secs;
    gTimerReq->tr_time.tv_micro   = 0;
    SendIO((struct IORequest *)gTimerReq);

    mask = gTimerSig | gCxSig | SIGBREAKF_CTRL_C;

    while (!done) {
        ULONG sigs = Wait(mask);

        if (sigs & SIGBREAKF_CTRL_C) gQuit = TRUE;
        if (sigs & gCxSig)           HandleCx();

        if (sigs & gTimerSig) {
            while (GetMsg(gTimerPort)) ;
            done = TRUE;
        }

        if (!done && (gQuit || gTrigger)) {
            AbortIO((struct IORequest *)gTimerReq);
            WaitIO((struct IORequest *)gTimerReq);
            while (GetMsg(gTimerPort)) ;
            done = TRUE;
        }
    }

    gTrigger = FALSE;
    return (BOOL)(!gQuit);
}

/* ------------------------------------------------------------------ */
/* Setup / teardown                                                    */
/* ------------------------------------------------------------------ */

static BOOL SetupTimer(void)
{
    gTimerPort = MakePort();
    if (!gTimerPort) return FALSE;

    gTimerReq = (struct timerequest *)MakeIOReq(gTimerPort, sizeof(struct timerequest));
    if (!gTimerReq) return FALSE;

    if (OpenDevice((STRPTR)TIMERNAME, UNIT_VBLANK, (struct IORequest *)gTimerReq, 0))
        return FALSE;

    gTimerOpen = TRUE;
    gTimerSig  = 1UL << gTimerPort->mp_SigBit;
    return TRUE;
}

static void CleanupTimer(void)
{
    if (gTimerOpen) { CloseDevice((struct IORequest *)gTimerReq); gTimerOpen = FALSE; }
    if (gTimerReq)  { KillIOReq(gTimerReq); gTimerReq = NULL; }
    if (gTimerPort) { KillPort(gTimerPort); gTimerPort = NULL; }
}

/* Returns FALSE only on a hard failure; "no commodities on this machine" is
 * reported as success with gCxPort left NULL. */
static BOOL SetupBroker(const char *quitKey, const char *nextKey, LONG pri)
{
    struct NewBroker nb;
    CxObj           *filter;

    if (!CxBase) {
        Log2("commodities.library not available - no hotkeys on this system", NULL);
        return TRUE;
    }

    gCxPort = MakePort();
    if (!gCxPort) { Log2("could not create the commodity message port", NULL); return FALSE; }
    gCxSig = 1UL << gCxPort->mp_SigBit;

    memset(&nb, 0, sizeof(nb));
    nb.nb_Version = NB_VERSION;
    nb.nb_Name    = (BYTE *)PROGNAME;
    nb.nb_Title   = (BYTE *)PROGTITLE;
    nb.nb_Descr   = (BYTE *)PROGDESCR;
    nb.nb_Unique  = NBU_UNIQUE | NBU_NOTIFY;
    nb.nb_Flags   = 0;                       /* no GUI to show/hide */
    nb.nb_Pri     = (BYTE)pri;
    nb.nb_Port    = gCxPort;

    gBroker = CxBroker(&nb, NULL);
    if (!gBroker) {
        /* NBU_UNIQUE: a copy is already running, so this one bows out and
         * leaves it playing. Say so plainly - a bare "could not create broker"
         * reads like a fault when nothing is actually wrong. */
        Log2("already running; leaving that copy alone and exiting", NULL);
        return FALSE;
    }

    if (quitKey && *quitKey) {
        filter = CxFilter((STRPTR)quitKey);
        if (filter) {
            AttachCxObj(filter, CxSender(gCxPort, EVT_QUIT));
            AttachCxObj(filter, CxTranslate(NULL));   /* swallow the key */
            AttachCxObj(gBroker, filter);
            if (CxObjError(filter)) Log2("bad QUITKEY: ", quitKey);
        }
    }

    if (nextKey && *nextKey) {
        filter = CxFilter((STRPTR)nextKey);
        if (filter) {
            AttachCxObj(filter, CxSender(gCxPort, EVT_NEXT));
            AttachCxObj(filter, CxTranslate(NULL));
            AttachCxObj(gBroker, filter);
            if (CxObjError(filter)) Log2("bad NEXTKEY: ", nextKey);
        }
    }

    if (CxObjError(gBroker)) {
        Log2("the commodity broker reported an error", NULL);
        return FALSE;
    }

    ActivateCxObj(gBroker, 1L);
    return TRUE;
}

static void CleanupBroker(void)
{
    if (gBroker) { DeleteCxObjAll(gBroker); gBroker = NULL; }

    if (gCxPort) {
        struct Message *m;
        while ((m = GetMsg(gCxPort)) != NULL) ReplyMsg(m);
        KillPort(gCxPort);
        gCxPort = NULL;
    }
    gCxSig = 0;
}

/* ------------------------------------------------------------------ */
/* main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    STRPTR s;
    LONG   v, cxpri;
    BOOL   immediate;

    gExecVer = ((struct Library *)SysBase)->lib_Version;
    gDosVer  = ((struct Library *)DOSBase)->lib_Version;

    /* icon.library is only needed to read Workbench tooltypes. On a bare 1.3
     * CLI boot it may not be around at all, which is fine. */
    IconBase = OpenLibrary((STRPTR)"icon.library", 33);

    CxBase = OpenLibrary((STRPTR)"commodities.library", 37);   /* V37+ only */
#ifndef NO_DATATYPES
    DataTypesBase = OpenLibrary((STRPTR)"datatypes.library", 39);  /* V39+ only */
#endif

    ArgsInit(argc, argv);

    gLogFile = ArgStr("LOG", "");
    gLogOn   = (BOOL)(gLogFile && *gLogFile);

    /* PROGDIR: only exists from V36 on. */
    s = ArgStr("SOUNDDIR", (gDosVer >= 36) ? "PROGDIR:Sounds" : "Sounds");
    StrCopy(gDir, (char *)s, MAXPATH);

    v = ArgNum("MINDELAY", 60);
    gMinDelay = (v < 1) ? 1UL : (ULONG)v;
    v = ArgNum("MAXDELAY", 300);
    gMaxDelay = (v < 1) ? 1UL : (ULONG)v;
    if (gMaxDelay < gMinDelay) gMaxDelay = gMinDelay;

    v = ArgNum("VOLUME", 64);
    if (v < 0)  v = 0;
    if (v > 64) v = 64;
    gVolume = (UWORD)v;

    v = ArgNum("PRECEDENCE", 0);
    if (v < -128) v = -128;
    if (v >  127) v =  127;
    gPrecedence = (BYTE)v;

    cxpri        = ArgNum("CX_PRIORITY", 0);
    gPlayAtStart = ArgBool("PLAYATSTART", FALSE);

    s = ArgStr("PATTERN", "#?");
    if (gDosVer >= 37 && s && *s && strlen((char *)s) < 250) {
        if (ParsePatternNoCase(s, (STRPTR)gPatTok, sizeof(gPatTok)) >= 0) gDosPat = TRUE;
    }
    if (!gDosPat) SimplifyPattern((char *)s, gPatSimple, MAXPAT);

    if (gLogOn) {
        LBs("started, exec V"); LBn((LONG)gExecVer);
        LBs(", dos V"); LBn((LONG)gDosVer);
        LBs(CxBase ? ", commodities yes" : ", commodities no");
#ifndef NO_DATATYPES
        LBs(DataTypesBase ? ", datatypes yes" : ", datatypes no");
#endif
        LBend();
        Log2("watching ", gDir);
    }

    if (!SetupBroker((const char *)ArgStr("QUITKEY", "ctrl alt s"),
                     (const char *)ArgStr("NEXTKEY", "ctrl alt n"),
                     cxpri)) {
        goto cleanup;               /* SetupBroker already logged the reason */
    }

    if (!SetupTimer()) {
        Log2("could not open timer.device", NULL);
        goto cleanup;
    }

    SeedRand();
    immediate = gPlayAtStart;

    while (!gQuit) {
        char  path[MAXPATH];
        ULONG secs;

        if (gIndex >= gCount) {             /* bag empty -> refill & reshuffle */
            ScanDir();
            ShuffleList();
        }

        if (immediate) {
            immediate = FALSE;
        } else {
            secs = gMinDelay + RandRange(gMaxDelay - gMinDelay + 1);
            if (!WaitDelay(secs)) break;
        }

        if (gQuit)     break;
        if (gDisabled) continue;
        if (!gCount || gIndex >= gCount) continue;

        StrCopy(gLast, (char *)gFiles[gIndex], MAXPATH);
        JoinPath(path, gDir, (const char *)gFiles[gIndex], MAXPATH);
        gIndex++;

        gAbortSnd = FALSE;
        Log2("playing ", path);
        PlayFile(path);
        gAbortSnd = FALSE;
    }

    Log2("stopped", NULL);

cleanup:
    CleanupTimer();
    CleanupBroker();
    CloseAudio();
    FreeList();
    ArgsDone();

#ifndef NO_DATATYPES
    if (DataTypesBase) CloseLibrary(DataTypesBase);
#endif
    if (CxBase) CloseLibrary(CxBase);
    if (IconBase) CloseLibrary(IconBase);

    return RETURN_OK;
}
